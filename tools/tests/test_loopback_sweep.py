"""Hardware-independent tests for the benchmark runner."""

import contextlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import loopback_sweep


class SweepTest(unittest.TestCase):
    def test_default_output_dir(self):
        args = loopback_sweep.arguments(["--backend", "coreaudio"])
        self.assertEqual(args.output_dir, loopback_sweep.ROOT / "tools" /
                         "output" / "loopback")

    def test_command(self):
        args = loopback_sweep.arguments([
            "--backend", "alsa", "--output-rate", "44100",
            "--pcm-period", "256", "--fixed"
        ])
        cmd = loopback_sweep.command(args, Path("/tmp/loopback"), 1200)
        self.assertIn("--pcm-period", cmd)
        self.assertIn("--output-rate", cmd)
        self.assertNotIn("--drift", cmd)

    def test_fail_fast_and_file_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            args = loopback_sweep.arguments([
                "--backend", "coreaudio", "--output-dir", tmp,
                "--targets", "1200", "960", "720"
            ])
            codes = iter([0, 1])

            def fake_run(cmd, log, timeout):
                self.assertEqual(timeout, 90)
                code = next(codes)
                log.write(
                    "FIFO mean (frames): 1000\n"
                    "Running playback underflow events: 0\n"
                    "Shutdown playback underflow events: {}\n".format(code)
                    + "Final output requested frames: 1323000\n"
                    "unselected line\n"
                )
                return loopback_sweep.subprocess.CompletedProcess(cmd, code)

            with patch.object(loopback_sweep, "git_info", return_value="abc"):
                with patch.object(loopback_sweep, "run_loopback",
                                  side_effect=fake_run):
                    with contextlib.redirect_stdout(io.StringIO()) as out:
                        summary, code = loopback_sweep.run(args)
            self.assertEqual(out.getvalue(), "")
            self.assertEqual(code, 1)
            text = summary.read_text()
            self.assertIn("Host: ", text)
            self.assertIn("Completed: 2/3", text)
            self.assertIn("Running playback underflow events: 0", text)
            self.assertIn("Shutdown playback underflow events: 1", text)
            self.assertIn("Overall: FAILED", text)
            self.assertEqual(len(list(summary.parent.glob("*.log"))), 2)
            self.assertIn("unselected line",
                          next(summary.parent.glob("*.log")).read_text())

    def test_missing_diagnostics(self):
        with tempfile.TemporaryDirectory() as tmp:
            args = loopback_sweep.arguments([
                "--backend", "coreaudio", "--output-dir", tmp,
                "--targets", "1200"
            ])

            def fake_run(cmd, log, timeout):
                return loopback_sweep.subprocess.CompletedProcess(cmd, 0)

            with patch.object(loopback_sweep, "git_info", return_value="abc"):
                with patch.object(loopback_sweep, "run_loopback",
                                  side_effect=fake_run):
                    summary, code = loopback_sweep.run(args)
            self.assertEqual(code, 1)
            self.assertIn("Missing final timeline diagnostics",
                          summary.read_text())


if __name__ == "__main__":
    unittest.main()
