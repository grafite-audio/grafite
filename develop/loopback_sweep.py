#!/usr/bin/env python3
"""Run native GRAFITE loopback benchmarks and retain file-only reports.

SPDX-License-Identifier: LGPL-3.0-or-later
Copyright (c) 2026 GRAFITE contributors.
"""

import argparse
from datetime import datetime, timezone
import platform
from pathlib import Path
import shlex
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
FIELDS = (
    "Capture/playback client rate:", "Capture/playback channels:",
    "Capture/playback max block frames:",
    "Capture native render capacity frames:", "Input PCM:",
    "Output PCM:", "FIFO startup frames:", "FIFO capacity frames:",
    "FIFO target (ms at input rate):",
    "Requested PCM period/buffer frames:",
    "Capture/playback period frames:", "Capture/playback buffer frames:",
    "Monitoring samples (after 5 s):", "FIFO mean (frames):",
    "FIFO stddev (frames):", "FIFO min/max (frames):",
    "FIFO trend (frames/s):", "FIFO trend (ppm at input rate):",
    "FIFO residual trend (ppm at input rate):",
    "Drift mean (ppm):", "Drift stddev (ppm):", "Drift min/max (ppm):",
    "Final drift correction (ppm):", "Capture callbacks:",
    "Captured frames:", "Delivered frames:", "Capture render errors:",
    "Final captured frames:", "Final capture render errors:",
    "Last capture render status:", "Maximum capture callback gap (ms):",
    "Maximum output callback gap (ms):", "Invalid output callbacks:",
    "Capture XRUN events:", "Capture recovery events:",
    "Capture PCM error:", "Capture cleanup error:", "Capture cancelled:",
    "Playback XRUN events:", "Playback PCM error:",
    "Playback cleanup error:", "Playback drained:",
    "Requested playback frames:", "Processed frames:", "Written frames:",
    "DSP timeline frames:", "Input frames dropped:",
    "Input overflow callbacks:", "Playback underflow events:",
    "Playback underflow frames:", "Playback recovery events:",
    "FIFO dropped frames:", "FIFO overflow callbacks:",
    "FIFO underflow events:", "FIFO underflow frames:",
    "FIFO recovery events:", "FIFO remaining frames:",
    "Remaining FIFO frames:", "Input RMS:", "Input Peak:",
    "Input nonfinite samples:", "Pre-DSP RMS:", "Pre-DSP Peak:",
    "Pre-DSP nonfinite samples:", "Output level samples:",
    "Output RMS:", "Output Peak:", "Output nonfinite samples:",
    "Running FIFO snapshot (frames):", "Running drift snapshot (ppm):",
    "FIFO after output stop (frames):",
    "Running playback underflow events:", "Shutdown playback underflow events:",
    "Running playback underflow frames:", "Shutdown playback underflow frames:",
    "Running playback recovery events:", "Shutdown playback recovery events:",
    "Running input frames dropped:", "Shutdown input frames dropped:",
    "Running input overflow callbacks:", "Shutdown input overflow callbacks:",
    "Shutdown capture render errors:", "Shutdown invalid output callbacks:",
    "Domain processed frames:", "Engine processed frames:",
    "Final output requested frames:",
)


def positive(value):
    """Parse a positive integer for CLI arguments."""
    number = int(value)
    if number <= 0:
        raise argparse.ArgumentTypeError("must be positive")
    return number


def arguments(argv=None):
    """Configure the sweep; target and capacity are input frames."""
    parser = argparse.ArgumentParser(description=__doc__)
    default_backend = "coreaudio" if platform.system() == "Darwin" else "alsa"
    parser.add_argument("--backend", choices=("coreaudio", "alsa"),
                        default=default_backend)
    parser.add_argument("--build-dir", type=Path)
    parser.add_argument("--output-dir", type=Path,
                        default=ROOT / "develop" / "output" / "loopback")
    parser.add_argument("--targets", type=positive, nargs="+",
                        default=[1200, 960, 720, 480])
    parser.add_argument("--duration", type=positive, default=30)
    parser.add_argument("--window", type=positive, default=10)
    parser.add_argument("--block-size", type=positive, default=512)
    parser.add_argument("--fifo-capacity", type=positive, default=48000)
    parser.add_argument("--input-rate", type=positive)
    parser.add_argument("--output-rate", type=positive)
    parser.add_argument("--pcm-period", type=positive)
    parser.add_argument("--pcm-buffer", type=positive)
    parser.add_argument("--input")
    parser.add_argument("--output")
    parser.add_argument("--gain", type=float, default=0.1)
    parser.add_argument("--repeat", type=positive, default=1)
    parser.add_argument("--fixed", action="store_true")
    parser.add_argument("--continue-on-failure", action="store_true")
    args = parser.parse_args(argv)
    if not 0 <= args.gain <= 1:
        parser.error("--gain must be in [0, 1]")
    limit = 3600 if args.backend == "coreaudio" else 600
    if not 5 < args.duration <= limit or not 1 <= args.window <= limit:
        parser.error("duration must exceed 5 s; duration/window limit "
                     "is {} s".format(limit))
    if args.backend == "coreaudio" and any(
        item is not None for item in
        (args.pcm_period, args.pcm_buffer, args.input, args.output)
    ):
        parser.error("PCM/device options are ALSA-only")
    if args.build_dir is None:
        args.build_dir = ROOT / (
            "build" if args.backend == "coreaudio" else "build-gcc10"
        )
    return args


def command(args, executable, target):
    """Construct an argument vector without shell evaluation."""
    cmd = [
        str(executable), "--multigraph", "--monitor",
        "--duration", str(args.duration), "--window", str(args.window),
        "--gain", str(args.gain), "--block-size", str(args.block_size),
        "--fifo-target", str(target),
        "--fifo-capacity", str(args.fifo_capacity),
    ]
    if not args.fixed:
        cmd.append("--drift")
    for option in ("input_rate", "output_rate", "pcm_period",
                   "pcm_buffer", "input", "output"):
        value = getattr(args, option)
        if value is not None:
            cmd.extend(("--" + option.replace("_", "-"), str(value)))
    return cmd


def git_info(*args):
    """Read Git metadata without changing the working tree."""
    try:
        return subprocess.check_output(
            ["git", "-C", str(ROOT), *args],
            stderr=subprocess.DEVNULL, text=True
        ).strip()
    except (OSError, subprocess.CalledProcessError):
        return "unavailable"


def run_loopback(cmd, log, timeout):
    """Execute only the native benchmark, with its output sent to a log."""
    return subprocess.run(
        cmd, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT,
        timeout=timeout, check=False
    )


def run(args):
    """Return a report path and an overall nonzero status on failure."""
    executable = (
        args.build_dir.resolve() /
        ("grafite_" + args.backend + "_engine_loopback")
    )
    args.output_dir.mkdir(parents=True, exist_ok=True)
    directory = Path(tempfile.mkdtemp(
        prefix=datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ-"),
        dir=str(args.output_dir.resolve())
    ))
    summary = directory / "summary.txt"
    failed = False
    completed = 0
    planned = len(args.targets) * args.repeat
    with summary.open("w", encoding="utf-8", buffering=1) as report:
        report.write("GRAFITE native loopback sweep\n")
        report.write("UTC: {}\n".format(
            datetime.now(timezone.utc).isoformat()
        ))
        report.write("Commit: {}\n".format(git_info("rev-parse", "HEAD")))
        report.write("Git status:\n{}\n".format(
            git_info("status", "--short") or "(clean)"
        ))
        report.write("Host: {}\n".format(platform.platform()))
        report.write("Backend: {}\nExecutable: {}\n".format(
            args.backend, executable
        ))
        report.write("Build revision is not independently verified.\n")
        report.write("Planned runs: {}\n".format(planned))
        for target in args.targets:
            for repetition in range(1, args.repeat + 1):
                cmd = command(args, executable, target)
                log = directory / "run_{:03d}_fifo_{}_r{}.log".format(
                    completed + 1, target, repetition
                )
                report.write("\n=== FIFO {} frames / repeat {} ===\n".format(
                    target, repetition
                ))
                report.write("Command: {}\nLog: {}\n".format(
                    shlex.join(cmd), log.name
                ))
                interrupted = False
                with log.open("w", encoding="utf-8") as raw:
                    try:
                        result = run_loopback(cmd, raw, args.duration + 60)
                        code = result.returncode
                    except subprocess.TimeoutExpired:
                        raw.write("\nBenchmark timed out.\n")
                        code = 124
                    except OSError as error:
                        raw.write("\nCannot run executable: {}\n".format(error))
                        code = 127
                    except KeyboardInterrupt:
                        raw.write("\nBenchmark interrupted by user.\n")
                        code = 130
                        interrupted = True
                lines = log.read_text(
                    encoding="utf-8", errors="replace"
                ).splitlines()
                selected = [line for line in lines if line.startswith(FIELDS)]
                report.write("\n".join(selected) + "\n")
                # A missing summary is not a successful hardware test.
                has_timeline = any(line.startswith(
                    "Final output requested frames:" if args.backend ==
                    "coreaudio" else "DSP timeline frames:"
                ) for line in selected)
                if code == 0 and not has_timeline:
                    report.write("Missing final timeline diagnostics.\n")
                    code = 1
                completed += 1
                report.write("Exit code: {}\nResult: {}\n".format(
                    code, "PASSED" if code == 0 else "FAILED"
                ))
                if code != 0:
                    failed = True
                    report.write("Last log lines:\n" +
                                 "\n".join(lines[-5:]) + "\n")
                    if interrupted or not args.continue_on_failure:
                        report.write("Stopped after failure.\n")
                        break
            if interrupted or (failed and not args.continue_on_failure):
                break
        report.write("\nCompleted: {}/{}\nOverall: {}\n".format(
            completed, planned, "FAILED" if failed else "PASSED"
        ))
    return summary, int(failed)


def main():
    """Only print the report location; benchmark output goes to files."""
    report, status = run(arguments())
    print(report)
    return status


if __name__ == "__main__":
    raise SystemExit(main())
