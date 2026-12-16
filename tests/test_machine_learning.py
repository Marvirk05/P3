import csv
import tempfile
import unittest
from pathlib import Path

import numpy as np

from machine_learning import check, recording_id
from peak_data import read_peaks


class RecordingTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def test_raw_and_board_agree_on_a_known_vibration(self):
        board = self.folder / 'board.csv'
        board.write_text('F,1,1.56,0.00001\nP,1,12.50,0.10000\nT,1,215,700\n')
        for hz in (400, 800):
            with self.subTest(hz=hz):
                raw = self.folder / 'raw.csv'
                time = np.arange(round(2.56 * hz)) / hz
                counts = np.rint((1 + 0.1 * np.sin(2 * np.pi * 12.5 * time)) / 0.0039)
                with raw.open('w', newline='') as handle:
                    writer = csv.writer(handle)
                    writer.writerow(['index', 'time_s', 'z_raw'])
                    for i, value in enumerate(counts):
                        writer.writerow([i, f'{time[i]:.4f}', int(value)])
                actual = read_peaks(raw)[0]
                expected = read_peaks(board)[0]
                self.assertAlmostEqual(actual[0], expected[0], places=2)
                self.assertAlmostEqual(actual[1], expected[1], places=3)

    def test_renamed_training_recording_cannot_be_a_test(self):
        original = self.folder / 'midt.csv'
        original.write_bytes(b'frequency,amplitude\r\n12.50,0.10\r\n')
        copy = self.folder / 'midt_another_name.csv'
        copy.write_bytes(original.read_bytes().replace(b'\r\n', b'\n'))
        baseline = {'models': {'midt': None}, 'training_files': {recording_id(original): original.name}}
        with self.assertRaisesRegex(ValueError, 'used for training'):
            check(baseline, 'midt', copy)


class PiDetectorTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.data = self.root / "data"
        self.results = self.root / "results"

    def recording(self, folder, name, frequency, amplitude):
        path = self.data / folder / (name + ".csv")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(f"Kind,Frequency,Amplitude\nF,10,9.0\nP,{frequency},{amplitude}\n")
        return path

    def test_both_serial_formats_and_pi_csv_exclude_spectrum_rows(self):
        from peak_data import read_peaks
        p = self.recording("live", "midt", 3.125, 0.02)
        for text in (p.read_text(), "F,1,7\nP,3.125,0.02\n", "F,1,1,7\nP,1,3.125,0.02\n"):
            p.write_text(text)
            self.assertEqual(read_peaks(p, "pi"), [(3.125, 0.02)])
        p.write_text("Kind,Frequency,Amplitude\nF,3,7\n")
        with self.assertRaisesRegex(ValueError, "No usable peaks"):
            read_peaks(p, "pi")
        p.write_text("P,3.1,0.1\nRun finished.\nP,3.2,0.2\n")
        with self.assertRaisesRegex(ValueError, "Multiple runs"):
            read_peaks(p, "pi")

    def test_pi_window_raw_replay_and_missing_samples(self):
        path = self.root / "raw.csv"
        samples = np.arange(8192)
        time = samples / 400
        counts = np.rint((1 + 0.1 * np.sin(2 * np.pi * 12.5 * time)) / 0.0039)
        def save(index):
            np.savetxt(path, np.column_stack((index, index / 400, counts)), delimiter=",",
                       header="index,time_s,z_raw", comments="", fmt=["%d", "%.4f", "%d"])
        save(samples)
        (frequency, amplitude), = read_peaks(path, "pi")
        self.assertAlmostEqual(frequency, 12.5, places=2)
        self.assertAlmostEqual(amplitude, 0.1, delta=0.0039 / 2)  # Half a sensor count.
        samples[4096:] += 1
        save(samples)
        with self.assertRaisesRegex(ValueError, "No usable peaks"):
            read_peaks(path, "pi")

    def test_concatenated_pi_csv_releases_are_rejected(self):
        p = self.recording("live", "midt", 3.125, 0.02)
        p.write_text(p.read_text() * 2)
        with self.assertRaisesRegex(ValueError, "Multiple CSV headers"):
            read_peaks(p, "pi")

    def test_fit_calibrate_score_and_evaluate_independent_pi_releases(self):
        from machine_learning import train, evaluate, load_baseline, score_release
        for i in range(25):
            self.recording("with bolt", f"midt_train{i}", 3 + 0.002 * (i % 5), 0.1 + 0.001 * i)
        for i in range(6):
            self.recording("calibration/with bolt", f"midt_cal{i}", 3.004, 0.108 + 0.001 * i)
        baseline = train(self.data, self.results, "pi", false_alarm_hours=24)
        self.assertEqual(baseline["calibration_counts"], {"midt": 6})
        model = load_baseline(self.results)
        self.assertEqual(len(model["training_files"]), 25)
        normal = score_release(model, "midt", [(3.004, 0.110)])
        unusual = score_release(model, "midt", [(3.004, 0.8)])
        self.assertEqual(normal["verdict"], "like baseline")
        self.assertEqual(unusual["verdict"], "unusual")
        # A fresh healthy release can have identical quantized peak data to a calibration release.
        self.recording("test/with bolt", "midt_healthy", 3.004, 0.110)
        self.recording("loose bolt", "midt_faultA", 3.004, 0.8)
        self.recording("no bolt", "midt_faultB", 3.004, 0.8)
        self.recording("test/with bolt", "midt_train0", 3.006, 0.12)  # leaked ID despite altered values
        timeline = self.root / "times.csv"
        timeline.write_text("file,session,timestamp\nloose bolt/midt_faultA.csv,lab,2026-12-03T10:00:00Z\n"
                            "no bolt/midt_faultB.csv,lab,2026-12-03T12:00:00Z\n")
        _, summaries = evaluate(model, self.data, self.results, timeline, fault_prevalence=0.01)
        metrics = summaries[0]
        self.assertEqual([metrics[k] for k in ("TP", "FN", "TN", "FP", "unscored")], [2, 0, 1, 0, 1])
        self.assertEqual(metrics["roc_auc"], 1.0)
        self.assertTrue(list(self.results.glob("*.roc.csv")))
        self.assertEqual(metrics["observed_hours_between_TP"], 2)
        self.assertIsNone(metrics["observed_hours_between_FP"])
        self.assertIsNone(metrics["scenario_hours_between_FP"])

    def test_pi_uses_the_higher_score_from_the_two_strongest_peaks(self):
        from machine_learning import train, score_release
        for i in range(10):
            path = self.recording("with bolt", f"midt_{i}", 3, 0.4 + i / 1000)
            with path.open("a") as out:
                out.write(f"P,18,{0.04 + i / 10000}\n")
        baseline = train(self.data, self.results, "pi")
        model = baseline["models"]["midt"]
        self.assertEqual(model.max_samples_, 20)
        self.assertEqual(baseline["thresholds"]["midt"], 0.51)
        peaks = [{"frequency": 18, "amplitude": 0.25},
                 {"frequency": 3, "amplitude": 0.405}]
        result = score_release(baseline, "midt", peaks)
        self.assertEqual(result["peaks"], 2)
        self.assertEqual(result["most_unusual_hz"], 18)
        self.assertAlmostEqual(result["score"], max(-model.score_samples([[3, 0.405], [18, 0.25]])))
        self.assertEqual(score_release(baseline, "midt", peaks + [(60, 0.01)]), result)
        self.assertEqual(score_release(baseline, "midt", [(3, 0.405), (0, 0)])["peaks"], 1)
        with self.assertRaisesRegex(ValueError, "No usable peaks"):
            score_release(baseline, "midt", [(0, 0), (0, 0)])

    def test_pi_flags_only_scores_above_the_cutoff(self):
        from unittest.mock import Mock
        from machine_learning import PI_THRESHOLD, score_release
        model = Mock()
        baseline = {"profile": "pi", "models": {"midt": model},
                    "thresholds": {"midt": PI_THRESHOLD}}
        for score, expected in [(0.505, "like baseline"), (0.51, "like baseline"),
                                (0.511, "unusual")]:
            model.score_samples.return_value = -np.array([0.48, score])
            result = score_release(baseline, "midt", [(3, 0.4), (18, 0.25)])
            self.assertEqual(result["verdict"], expected)

    def test_secondary_peak_can_flag_a_release_with_unchanged_dominant_frequency(self):
        from sklearn.ensemble import IsolationForest
        from machine_learning import score_release
        rng = np.random.RandomState(42)
        healthy = np.vstack([rng.normal((3, 0.4), (0.05, 0.01), (60, 2)),
                             rng.normal((18, 0.04), (0.1, 0.003), (60, 2))])
        model = IsolationForest(random_state=42).fit(healthy)
        reference = {"profile": "bench", "models": {"midt": model}, "thresholds": {"midt": 0.5}}
        control = score_release(reference, "midt", [(3, 0.4), (18, 0.04)])
        changed = score_release(reference, "midt", [(3, 0.4), (18, 0.25)])
        self.assertEqual(control["verdict"], "like baseline")
        self.assertEqual(changed["verdict"], "unusual")
        self.assertEqual(changed["strongest_hz"], 3)
        self.assertEqual(changed["most_unusual_hz"], 18)

    def test_same_release_at_another_sensor_cannot_calibrate_the_threshold(self):
        from machine_learning import train
        for position in ("rod", "midt"):
            for i in range(4):
                self.recording("with bolt", f"{position}_{i}", 3.1 + i / 100, 0.1)
        self.recording("calibration/with bolt", "rod_c1", 3.1, 0.2)
        self.recording("calibration/with bolt", "midt_0", 3.2, 0.2)
        with self.assertRaisesRegex(ValueError, "Release 0 was used for training"):
            train(self.data, self.results, "pi", false_alarm_hours=3)
        self.assertFalse(list(self.results.glob("outlier-*.joblib")))


class AlarmIntervalTests(unittest.TestCase):
    def test_observed_gaps_and_rare_fault_scenario(self):
        from datetime import datetime, timezone, timedelta
        from alarm_metrics import summarize
        labels = ["with bolt", "no bolt", "with bolt", "no bolt", "with bolt", "with bolt", "with bolt"]
        verdicts = ["unusual", "unusual", "unusual", "like baseline", "unscored", "unusual", "like baseline"]
        rows = [dict(file=str(i), label=label, verdict=verdict)
                for i, (label, verdict) in enumerate(zip(labels, verdicts))]
        start = datetime(2026, 12, 3, tzinfo=timezone.utc)
        times = {r["file"]: ("s1", start + timedelta(hours=i)) for i, r in enumerate(rows)}
        metrics = summarize(rows, times, 60, 0.01)
        self.assertEqual(metrics["observed_FP_gaps"], 1)
        self.assertEqual(metrics["observed_hours_between_FP"], 2)
        self.assertIsNone(metrics["observed_hours_between_TP"])
        self.assertAlmostEqual(metrics["scenario_hours_between_FP"], 1 / (0.99 * 0.75))
        self.assertAlmostEqual(metrics["scenario_hours_between_TP"], 1 / (0.01 * 0.5))
        self.assertEqual(metrics["false_share_of_test_alarms"], 0.75)
        times["2"] = ("s2", start + timedelta(days=100))
        self.assertIsNone(summarize(rows, times, 60, None)["observed_hours_between_FP"])

    def test_missing_healthy_tests_are_unknown(self):
        from alarm_metrics import summarize
        result = summarize([dict(file="x", label="loose bolt", verdict="unusual")], {}, 16, 0.001)
        self.assertIsNone(result["false_positive_rate"])
        self.assertIsNone(result["scenario_hours_between_FP"])
