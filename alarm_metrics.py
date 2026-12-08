"""Report outlier decisions per sensor position. One capture is one decision."""
import csv
from collections import defaultdict
from datetime import datetime, timezone
from statistics import mean


def alarm_counts(rows):
    counts = dict(TP=0, FN=0, FP=0, TN=0, unscored=0)
    for row in rows:
        if row["verdict"] == "unscored":
            counts["unscored"] += 1
            continue
        alarm = row["verdict"] == "unusual"
        if row["label"] == "with bolt":
            counts["FP" if alarm else "TN"] += 1
        else:
            counts["TP" if alarm else "FN"] += 1
    return counts


def fraction(numerator, denominator):
    return numerator / denominator if denominator else None


def load_timeline(path):
    """Optional test metadata: relative file, continuous monitoring session, decision timestamp."""
    times = {}
    with path.open(newline="", encoding="utf-8-sig") as handle:
        reader = csv.DictReader(handle)
        if not {"file", "session", "timestamp"}.issubset(reader.fieldnames or ()):
            raise ValueError("Timeline needs file,session,timestamp columns.")
        for row in reader:
            name = row["file"]
            if not name or not row["session"] or not row["timestamp"] or name in times:
                raise ValueError(f"Missing or duplicate timeline entry at line {reader.line_num}.")
            moment = datetime.fromisoformat(row["timestamp"].replace("Z", "+00:00"))
            times[name] = (row["session"], moment if moment.tzinfo else moment.replace(tzinfo=timezone.utc))
    return times


def observed_spacing(rows, times):
    sessions = defaultdict(list)
    for row in rows:
        if row["file"] in times:
            session, moment = times[row["file"]]
            sessions[session].append((moment, row))
    gaps = {"FP": [], "TP": []}
    for events in sessions.values():
        previous = {}
        last_decision = None
        for moment, row in sorted(events, key=lambda event: event[0]):
            if moment == last_decision:
                raise ValueError("Two releases at one position have the same timestamp in one session.")
            last_decision = moment
            if row["verdict"] == "unscored":
                previous.clear()  # An alarm might have occurred during this gap.
            elif row["verdict"] == "unusual":
                kind = "FP" if row["label"] == "with bolt" else "TP"
                if kind in previous:
                    gaps[kind].append((moment - previous[kind]).total_seconds() / 3600)
                previous[kind] = moment
    return gaps


def summarize(rows, times, cycle_minutes, fault_prevalence):
    counts = alarm_counts(rows)
    fp, tp = counts["FP"], counts["TP"]
    fpr = fraction(fp, fp + counts["TN"])
    tpr = fraction(tp, tp + counts["FN"])
    summary = dict(counts, false_positive_rate=fpr, true_positive_rate=tpr,
                   false_share_of_test_alarms=fraction(fp, fp + tp))
    summary["timestamped_decisions"] = sum(row["file"] in times for row in rows)
    for kind, gaps in observed_spacing(rows, times).items():
        summary[f"observed_{kind}_gaps"] = len(gaps)
        summary[f"observed_hours_between_{kind}"] = mean(gaps) if gaps else None
    if fault_prevalence is not None:
        summary.update(scenario_fault_prevalence=fault_prevalence, scenario_cycle_minutes=cycle_minutes)
        for kind, share, rate in [("FP", 1 - fault_prevalence, fpr), ("TP", fault_prevalence, tpr)]:
            # A zero event count does not establish an infinite interval.
            summary[f"scenario_hours_between_{kind}"] = cycle_minutes / (60 * share * rate) if rate and share else None
    return summary


def roc_results(rows):
    from sklearn.metrics import roc_auc_score, roc_curve

    scored = [row for row in rows if row["verdict"] != "unscored"]
    faulty = [row["label"] != "with bolt" for row in scored]
    if len(set(faulty)) < 2:
        return None, []
    scores = [row["score"] for row in scored]
    fpr, tpr, cutoffs = roc_curve(faulty, scores, drop_intermediate=False)
    points = []
    for false_rate, true_rate, cutoff in zip(fpr, tpr, cutoffs):
        points.append({
            "position": rows[0]["position"], "baseline": rows[0]["baseline"],
            "score_at_least": cutoff, "false_positive_rate": false_rate, "true_positive_rate": true_rate,
        })
    return float(roc_auc_score(faulty, scores)), points


def print_metrics(summary, show_times, show_scenario):
    print(summary["position"], " ".join(f"{key}={summary[key]}" for key in ("TP", "FN", "FP", "TN", "unscored")))
    for label, key in [("Healthy", "false_positive_rate"), ("Faulty", "true_positive_rate")]:
        rate = summary[key]
        print(f"  {label} releases flagged:", "n/a (no scored examples)" if rate is None else f"{rate:.1%}")
    for kind in ("FP", "TP"):
        if show_times:
            gap = summary[f"observed_hours_between_{kind}"]
            count = summary[f"observed_{kind}_gaps"]
            print(f"  Measured mean {kind} gap:", f"{gap:g} h ({count} gaps)" if count else "n/a (no within-session gaps)")
        if show_scenario:
            interval = summary[f"scenario_hours_between_{kind}"]
            print(f"  Scenario hours/{kind}:", "n/a" if interval is None else f"{interval:g}")


def write_csv(path, rows):
    fields = dict.fromkeys(key for row in rows for key in row)
    with path.open("x", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(fields))
        writer.writeheader()
        writer.writerows(rows)
    print(f"Saved {path}")


def write_test_reports(report, rows, timeline, cycle_minutes, fault_prevalence):
    times = load_timeline(timeline) if timeline else {}
    unknown = set(times).difference(row["file"] for row in rows)
    if unknown:
        raise ValueError(f"Timeline refers to files outside the test set: {sorted(unknown)}")

    by_position = defaultdict(list)
    for row in rows:
        if row["file"] in times:
            session, moment = times[row["file"]]
            row.update(session=session, decision_time=moment.isoformat())
        by_position[row["position"]].append(row)

    summaries, curve = [], []
    for position, captures in by_position.items():
        metrics = summarize(captures, times, cycle_minutes, fault_prevalence)
        metrics["roc_auc"], points = roc_results(captures)
        summary = {"position": position, "baseline": captures[0]["baseline"], **metrics}
        summaries.append(summary)
        curve.extend(points)
        print_metrics(summary, bool(timeline), fault_prevalence is not None)

    report.parent.mkdir(parents=True, exist_ok=True)
    write_csv(report, rows)
    write_csv(report.with_suffix(".metrics.csv"), summaries)
    if curve:
        write_csv(report.with_suffix(".roc.csv"), curve)
    return summaries
