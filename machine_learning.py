"""Learn a healthy vibration baseline per position and score independent beam releases."""
import argparse
import hashlib
import math
from datetime import datetime
from pathlib import Path
from tempfile import TemporaryDirectory
from uuid import uuid4

import joblib
from sklearn.ensemble import IsolationForest

from alarm_metrics import write_test_reports
from peak_data import FFT_PROFILES, read_peaks, select_peaks

ROOT = Path(__file__).resolve().parent
DATA = ROOT / "data"
RESULTS = ROOT / "resultater"
POSITIONS = ("rod", "midt", "ende")
PI_THRESHOLD = 0.51  # Shared cutoff for the two-peak beam test.
TEST_FOLDERS = {"with bolt": "test/with bolt", "loose bolt": "loose bolt", "no bolt": "no bolt"}


def score_release(baseline, position, peaks):
    """Score the Pi's two strongest usable peaks and keep the higher anomaly score."""
    if position not in baseline["models"]:
        raise ValueError(f"No tight-bolt baseline for {position}.")
    peaks = select_peaks(peaks, baseline["profile"])
    model = baseline["models"][position]
    scores = -model.score_samples(peaks)  # Larger scores mean more unusual peaks.
    index = scores.argmax()
    score = float(scores[index])
    threshold = baseline["thresholds"][position]
    return {
        "verdict": "unusual" if score > threshold else "like baseline",
        "score": score, "threshold": threshold, "peaks": len(peaks),
        "unusual_peaks": int((scores > threshold).sum()),
        "strongest_hz": peaks[0][0], "strongest_g": peaks[0][1],
        "most_unusual_hz": peaks[index][0], "most_unusual_g": peaks[index][1],
    }


def train(data=DATA, results=RESULTS, profile="bench", false_alarm_hours=None, cycle_minutes=16):
    """Fit one Isolation Forest per position using the healthy recordings."""
    if profile not in FFT_PROFILES:
        raise ValueError(f"Unknown FFT profile {profile!r}.")
    if not math.isfinite(cycle_minutes) or cycle_minutes <= 0:
        raise ValueError("Cycle length must be positive and finite.")
    if false_alarm_hours is not None and (not math.isfinite(false_alarm_hours) or false_alarm_hours <= cycle_minutes / 60):
        raise ValueError("The target false-alarm interval must exceed one cycle.")
    baseline = {"profile": profile, "models": {}, "thresholds": {}, "training_files": {},
                "calibration_files": {}, "reference_releases": set(), "cycle_minutes": cycle_minutes,
                "target_false_alarm_hours": false_alarm_hours, "calibration_counts": {}}
    for position in POSITIONS:
        peaks = []
        files = recordings(data / "with bolt", position)
        if not files:
            continue
        for path in files:
            key = recording_id(path)
            if matches_copy(path, baseline["training_files"].get(key)):
                raise ValueError(f"Duplicate training recording: {path}")
            baseline["training_files"][key] = str(path.relative_to(data))
            release = release_id(path)
            if release:
                baseline["reference_releases"].add(release)
            peaks.extend(read_peaks(path, profile))
        if len(set(peaks)) < 2:
            raise ValueError(f"{position}: need more tight-bolt releases with different peaks.")
        model = IsolationForest(random_state=42, contamination="auto")
        model.fit(peaks)
        baseline["models"][position] = model
        baseline["thresholds"][position] = PI_THRESHOLD if profile == "pi" else -float(model.offset_)
        print(f"{position}: fitted {len(files)} tight-bolt recording(s), {len(peaks)} selected peaks.")
    if not baseline["models"]:
        raise ValueError(f"No position recordings found in {data / 'with bolt'}.")

    if false_alarm_hours is None:
        print("Using the provisional threshold; no false-alarm interval has been calibrated.")
    else:
        calibrate_thresholds(baseline, data)
    results.mkdir(parents=True, exist_ok=True)
    name = unique_name("outlier", "joblib")
    baseline["name"] = name
    with TemporaryDirectory(dir=results) as temp:
        saved = Path(temp) / name
        joblib.dump(baseline, saved)
        saved.replace(results / name)
    print(f"Saved {results / name}")
    return baseline


def calibrate_thresholds(baseline, data):
    target_hours = baseline["target_false_alarm_hours"]
    allowed_fraction = baseline["cycle_minutes"] / (60 * target_hours)
    calibration_ids = set()
    for position in baseline["models"]:
        scores = []
        for path in recordings(data / "calibration" / "with bolt", position):
            scores.append(check(baseline, position, path)["score"])
            baseline["calibration_files"][recording_id(path)] = str(path.relative_to(data))
            release = release_id(path)
            if release:
                calibration_ids.add(release)
        if not scores:
            raise ValueError(f"{position}: the target needs independent healthy calibration releases.")
        scores.sort()
        allowed_flags = math.floor(len(scores) * allowed_fraction)
        cutoff_index = len(scores) - 1 - allowed_flags
        baseline["thresholds"][position] = scores[cutoff_index]
        baseline["calibration_counts"][position] = len(scores)
        print(f"{position}: threshold tuned on {len(scores)} healthy releases (target {target_hours:g} healthy hours/FP).")
    # Other positions may have been recorded during the same calibration release.
    baseline["reference_releases"].update(calibration_ids)


def load_baseline(results=RESULTS, path=None):
    if path is None:
        models = sorted(results.glob("outlier-*.joblib"))
        if not models:
            raise ValueError("Run 'train' first to fit a baseline with the matching FFT profile.")
        path = models[-1]
    baseline = joblib.load(path)
    if not {"models", "profile", "thresholds", "training_files", "name", "cycle_minutes"}.issubset(baseline):
        raise ValueError("Incompatible baseline. Train a new outlier model with this version.")
    return baseline


def check(baseline, position, path):
    path = Path(path)
    key = recording_id(path)
    if (matches_copy(path, baseline["training_files"].get(key)) or
            matches_copy(path, baseline.get("calibration_files", {}).get(key))):
        raise ValueError(f"{path.name} was used for training or calibration.")
    release = release_id(path)
    if release in baseline.get("reference_releases", set()):
        raise ValueError(f"Release {release} was used for training or calibration at a sensor.")
    named_position = path.stem.split("_", 1)[0]
    if named_position in POSITIONS and named_position != position:
        raise ValueError(f"File position {named_position} differs from selected position {position}.")
    return score_release(baseline, position, read_peaks(path, baseline["profile"]))


def evaluate(baseline, data=DATA, results=RESULTS, timeline=None, fault_prevalence=None, cycle_minutes=None):
    cadence = baseline["cycle_minutes"] if cycle_minutes is None else cycle_minutes
    if not math.isfinite(cadence) or cadence <= 0:
        raise ValueError("Cycle length must be positive and finite.")
    if fault_prevalence is not None and not 0 <= fault_prevalence <= 1:
        raise ValueError("Scenario fault prevalence must be between 0 and 1.")
    rows = []
    seen = {}
    conditions = {}
    for position, label, path in labelled_recordings(data):
        release = release_id(path)
        if release and conditions.setdefault(release, label) != label:
            raise ValueError(f"Conflicting ground truth for physical release {release}.")
        row = {"position": position, "file": str(path.relative_to(data)), "label": label, "baseline": baseline["name"]}
        try:
            key = recording_id(path)
            if matches_copy(path, seen.get(key)):
                raise ValueError(f"Copy of {seen[key]}.")
            row.update(check(baseline, position, path))
            seen[key] = row["file"]
        except (OSError, ValueError) as error:
            row.update(verdict="unscored", note=str(error))
        rows.append(row)
    if not rows:
        raise ValueError("No test recordings. See the test folders in the README.")
    report = results / unique_name("test", "csv")
    summaries = write_test_reports(report, rows, timeline, cadence, fault_prevalence)
    if all(row["verdict"] == "unscored" for row in rows):
        raise ValueError("No test input could be scored. See 'note' in the recording report.")
    return rows, summaries


def recordings(folder, position):
    return sorted(p for p in folder.glob("*.csv") if p.stem.split("_", 1)[0] == position)


def labelled_recordings(data):
    for position in POSITIONS:
        for label, folder in TEST_FOLDERS.items():
            for path in recordings(data / folder, position):
                yield position, label, path


def recording_id(path):
    return hashlib.sha256(path.read_bytes().replace(b"\r\n", b"\n")).hexdigest()


def release_id(path):
    """All sensors on the same numbered physical release share the suffix, e.g. midt_042."""
    prefix, _, suffix = path.stem.partition("_")
    return suffix if prefix in POSITIONS else ""


def matches_copy(path, previous):
    """Two separately numbered captures can have the same rounded Hz and g."""
    if previous is None:
        return False
    old = Path(previous)
    if release_id(old) and release_id(path):
        return old.stem == path.stem
    return True


def unique_name(prefix, extension):
    return f"{prefix}-{datetime.now():%Y%m%d-%H%M%S-%f}-{uuid4().hex[:8]}.{extension}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data-dir", type=Path, default=DATA)
    parser.add_argument("--results-dir", type=Path, default=RESULTS)
    commands = parser.add_subparsers(dest="command")
    fit = commands.add_parser("train", help="Fit on recordings with the bolt tightened.")
    fit.add_argument("--profile", choices=FFT_PROFILES, default="bench")
    fit.add_argument("--target-false-alarm-hours", type=float, help="Tune on separate healthy calibration releases.")
    fit.add_argument("--cycle-minutes", type=float, default=16)
    test = commands.add_parser("test", help="Evaluate independent labelled releases.")
    test.add_argument("--timeline", type=Path, help="Optional file,session,timestamp CSV for observed alarm spacing.")
    test.add_argument("--fault-prevalence", type=float, help="Assumed fraction of faulty decisions for projections.")
    test.add_argument("--cycle-minutes", type=float, help="Scenario cadence; defaults to the model's cadence.")
    one = commands.add_parser("check", help="Score one recording with a saved baseline.")
    one.add_argument("position", choices=POSITIONS)
    one.add_argument("file", type=Path)
    for command in (test, one):
        command.add_argument("--baseline", type=Path, help="Use this saved outlier model (default: newest).")
    args = parser.parse_args()
    if args.command == "train":
        train(args.data_dir, args.results_dir, args.profile, args.target_false_alarm_hours, args.cycle_minutes)
        return
    if args.command is None:
        position = input("Position (rod, midt, ende) [midt]: ").strip() or "midt"
        if position not in POSITIONS:
            raise ValueError("Choose rod, midt or ende.")
        default = args.data_dir / "no bolt" / f"{position}.csv"
        filename = input(f"Recording [{default}]: ").strip()
        args.file = Path(filename).expanduser() if filename else default
        args.position, args.baseline = position, None
        if not any(args.results_dir.glob("outlier-*.joblib")):
            train(args.data_dir, args.results_dir)
    baseline = load_baseline(args.results_dir, args.baseline)
    if args.command == "test":
        evaluate(baseline, args.data_dir, args.results_dir, args.timeline, args.fault_prevalence, args.cycle_minutes)
        return
    result = check(baseline, args.position, args.file)
    print(f"{args.position}: {result['verdict']}; score={result['score']:.4f}, threshold={result['threshold']:.4f}; "
          f"most unusual peak={result['most_unusual_hz']} Hz, {result['most_unusual_g']} g")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as error:
        raise SystemExit(f"Error: {error}")
