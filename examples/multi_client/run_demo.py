"""Coordinate independent controllers and verify the actual daemon capture.

The coordinator has no SDK imports and sends no daemon control requests.
Its private stdin/stdout protocol is test orchestration, not a GRAFITE API.
"""

import argparse
from contextlib import ExitStack
import json
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time

RATE = 48000
BLOCK = 512
WINDOW = 12000  # 20 whole periods of the 80 Hz sine.
CAPACITY = 30 * RATE


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


class Process:
    """Bounded polling of private process logs; no stdout pipe deadlock."""

    def __init__(self, stack, command, env, name):
        self.name = name
        self.log = stack.enter_context(tempfile.TemporaryFile())
        self.proc = subprocess.Popen(command, env=env, stdin=subprocess.PIPE,
                                     stdout=self.log, stderr=subprocess.STDOUT)
        stack.callback(self.cleanup)
        self.offset = 0
        self.last_request = None
        self.last_duration_s = None

    def tail(self):
        size = os.fstat(self.log.fileno()).st_size
        return os.pread(self.log.fileno(), min(size, 16384),
                        max(0, size - 16384)).decode("utf-8", "replace")

    def cleanup(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
        self.proc.stdin.close()

    def line(self, deadline):
        while time.monotonic() < deadline:
            data = os.pread(self.log.fileno(), 8192, self.offset)
            if b"\n" in data:
                line, _ = data.split(b"\n", 1)
                self.offset += len(line) + 1
                return line.decode("utf-8").split()
            require(len(data) < 8192, self.name + " response too long")
            require(self.proc.poll() is None, self.name + " exited: " + self.tail())
            time.sleep(0.01)
        raise RuntimeError(self.name + " response deadline: " + self.tail())

    def request(self, command, deadline):
        require(self.proc.poll() is None, self.name + " exited")
        self.last_request = command
        before = time.monotonic()
        try:
            self.proc.stdin.write((command + "\n").encode("ascii"))
            self.proc.stdin.flush()
            return self.line(min(deadline, time.monotonic() + 6))
        finally:
            self.last_duration_s = time.monotonic() - before

    def wait(self, deadline):
        remaining = max(0, min(5, deadline - time.monotonic()))
        require(self.proc.wait(timeout=remaining) == 0,
                self.name + " failed: " + self.tail())


def ready(process, deadline, daemon_pid, port):
    fields = process.line(min(deadline, time.monotonic() + 10))
    require(len(fields) == 8 and fields[0] == "ready"
            and re.fullmatch(r"[0-9a-f]{32}", fields[1]), fields)
    stream, pid, actual_port, epoch, rate, block = map(int, fields[2:])
    require(stream > 0 and pid == daemon_pid and actual_port == port
            and epoch > 0 and rate == RATE and block == BLOCK, fields)
    return fields[1], stream, epoch


def frame(process, deadline):
    fields = process.request("status", deadline)
    require(len(fields) == 2 and fields[0] == "frame", fields)
    value = int(fields[1])
    require(0 <= value < CAPACITY, "capture frame budget exhausted")
    return value


def wait_frame(process, target, deadline):
    require(target < CAPACITY, "measurement exceeds capture budget")
    limit = min(deadline, time.monotonic() + 15)
    while time.monotonic() < limit:
        if frame(process, limit) >= target:
            return
        time.sleep(0.025)
    raise RuntimeError("processing frame deadline: " + str(target))


def set_gain(process, identity, sequence, value, deadline):
    fields = process.request("set " + str(value), deadline)
    generation, stream, epoch = identity
    require(len(fields) == 6 and fields[0] == "queued"
            and fields[1] == generation, fields)
    received_stream, received_seq, received_epoch, scheduled = map(int, fields[2:])
    require((received_stream, received_seq, received_epoch)
            == (stream, sequence, epoch) and 0 <= scheduled < CAPACITY
            and scheduled % 600 == 150, fields)
    return scheduled


def verify_capture(directory, phases, transitions, log):
    info = json.loads((directory / "capture.json").read_text())
    require(info["format"] == "grafite.diagnostic.capture"
            and info["version"] == 1 and info["encoding"] == "float32-le"
            and info["layout"] == "frame-interleaved"
            and info["first_frame"] == 0 and info["sample_rate"] == RATE
            and info["capacity_frames"] == CAPACITY
            and info["invalid_blocks"] == 0, info)
    require(info["buses"] == [{"id": "reference", "channels": 1},
                              {"id": "processed", "channels": 1}], info)
    count = info["captured_frames"]
    require(phases[-1]["end"] <= count == info["processed_frames"] <= CAPACITY
            and not info["truncated"], info)
    stats_line = re.search(r"^grafited stopped mode=session (.+)$", log, re.M)
    require(stats_line is not None, "missing final daemon diagnostics")
    stats = dict(re.findall(r"(\w+)=([^\s]+)", stats_line.group(1)))
    require(int(stats["frames"]) == count and int(stats["events_delivered"]) == 4
            and stats["healthy"] == "1", stats)
    for name in ("events_late", "events_dropped", "nonfinite", "output_clipped",
                 "output_nonfinite_replaced", "mute_invalid_blocks",
                 "mute_pending", "output_invalid_blocks"):
        require(int(stats[name]) == 0, stats)
    binary = directory / "samples.f32le"
    require(binary.stat().st_size == count * 8, "capture byte length")
    data = binary.read_bytes()

    # Check every captured frame including scheduled transitions, not only
    # averages of stable windows. The fixed source is phase-continuous.
    period = [math.sin(2 * math.pi * i / 600) for i in range(600)]
    ga, gb = 0.25, 1.0
    transition_index = 0
    max_error = 0.0
    for n, (a, b) in enumerate(struct.iter_unpack("<ff", data)):
        if (transition_index < len(transitions)
                and n == transitions[transition_index]["frame"]):
            change = transitions[transition_index]
            ga, gb = change["source_gain"], change["effect_gain"]
            transition_index += 1
        require(math.isfinite(a) and math.isfinite(b)
                and abs(a) <= 1 and abs(b) <= 1, ("invalid samples", n, a, b))
        error = max(abs(a - ga * period[n % 600]), abs(b - gb * a))
        max_error = max(max_error, error)
        require(error <= 1e-6, ("sample error", n, error, ga, gb, a, b))
    require(transition_index == len(transitions), "missing scheduled transition")

    for phase in phases:
        ga, gb = phase["source_gain"], phase["effect_gain"]
        start, end = phase["start"], phase["end"]
        require(end - start == WINDOW, "measurement window length")
        aa = bb = ee = peak_error = 0.0
        for a, b in struct.iter_unpack("<ff", data[start * 8:end * 8]):
            aa += a * a
            bb += b * b
            error = b - gb * a
            ee += error * error
            peak_error = max(peak_error, abs(error))
        rms_a, rms_b = math.sqrt(aa / WINDOW), math.sqrt(bb / WINDOW)
        expected_a = ga / math.sqrt(2)
        require(rms_a > 0.1 and abs(rms_a / expected_a - 1) <= 1e-3, phase)
        ratio = rms_b / rms_a
        if gb:
            require(abs(ratio / gb - 1) <= 1e-4, (phase, ratio))
        else:
            require(rms_b <= 1e-7, (phase, rms_b))
        rms_error = math.sqrt(ee / WINDOW)
        require(rms_error <= 1e-6 and peak_error <= 1e-6, phase)
        phase.update(rms_source=rms_a, rms_effect=rms_b, ratio=ratio,
                     rms_error=rms_error, max_error=peak_error)
    return {"captured_frames": count, "max_sample_error": max_error,
            "daemon_stats": stats, "phases": phases, "transitions": transitions}


def experiment(args, root, output):
    env = dict(os.environ, GRAFITE_RUNTIME_DIR=str(root / "runtime"))
    env.pop("GRAFITED_TOKEN", None)
    # Copy only the SDK and run in Python isolated mode. The controller
    # also works with a normal independently installed package.
    package_root = root / "sdk"
    package_root.mkdir()
    shutil.copytree(args.sdk_root / "grafite_client",
                    package_root / "grafite_client",
                    ignore=shutil.ignore_patterns("__pycache__"))
    launcher = (
        "import pathlib,runpy,sys;"
        "root=pathlib.Path(sys.argv.pop(1)).resolve();"
        "sys.path.insert(0,str(root));"
        "import grafite_client;"
        "(pathlib.Path(grafite_client.__file__).resolve().parent"
        "==root/'grafite_client') or sys.exit('wrong SDK import origin');"
        "runpy.run_path(sys.argv[1],run_name='__main__')"
    )
    capture = output / "capture"
    started = time.monotonic()
    deadline = started + 60
    processes = []
    phases, transitions = [], []
    active_phase = "startup"
    daemon = None
    with ExitStack() as stack:
        try:
            daemon = Process(stack, [str(args.daemon), "--backend=null",
                "--session=" + str(args.session), "--listen=0", "--no-midi",
                "--seconds=70", "--state", "--capture-dir=" + str(capture),
                "--capture-frames=" + str(CAPACITY)], env, "grafited")
            processes.append(daemon)
            port = None
            startup = min(deadline, time.monotonic() + 10)
            while time.monotonic() < startup:
                require(daemon.proc.poll() is None, daemon.tail())
                match = re.search(r"grafited http=127\.0\.0\.1:(\d+)", daemon.tail())
                if match:
                    port = int(match.group(1))
                    break
                time.sleep(0.02)
            require(port is not None, "daemon startup deadline")
            source = Process(stack, [str(args.source)], env, "source")
            processes.append(source)
            effect = Process(stack, [sys.executable, "-I", "-c", launcher,
                str(package_root), str(Path(__file__).with_name("effect_controller.py"))],
                env, "effect")
            processes.append(effect)
            a = ready(source, deadline, daemon.proc.pid, port)
            b = ready(effect, deadline, daemon.proc.pid, port)
            require(a[0] == b[0] and a[1] != b[1] and a[2] == b[2],
                    "clients must share a generation but not a stream")
            require(len({p.proc.pid for p in processes}) == 3, "distinct processes")

            ga, gb = 0.25, 1.0

            def measure(name, start):
                nonlocal active_phase
                active_phase = name
                end = start + WINDOW
                before = time.monotonic()
                wait_frame(effect, end, deadline)
                phases.append(dict(name=name, start=start, end=end,
                                   source_gain=ga, effect_gain=gb,
                                   elapsed_s=time.monotonic() - started,
                                   wait_s=time.monotonic() - before))

            measure("baseline", frame(effect, deadline) + BLOCK)

            def change(name, process, identity, seq, value, new_a, new_b):
                nonlocal ga, gb, active_phase
                active_phase = "schedule " + name
                scheduled = set_gain(process, identity, seq, value, deadline)
                require(scheduled >= phases[-1]["end"], "overlapping phases")
                ga, gb = new_a, new_b
                transitions.append(dict(frame=scheduled, source_gain=ga,
                                        effect_gain=gb, stream=identity[1],
                                        sequence=seq))
                measure(name, scheduled + BLOCK)

            change("attenuate_effect", effect, b, 1, 0.5, 0.25, 0.5)
            change("raise_source", source, a, 1, 0.5, 0.5, 0.5)
            require(source.request("close", deadline) == ["closed"], "source close")
            source.wait(deadline)
            # The source application is gone; its graph and gain persist.
            change("zero_effect", effect, b, 2, 0, 0.5, 0)
            change("restore_effect", effect, b, 3, 0.25, 0.5, 0.25)
            active_phase = "shutdown"
            require(effect.request("shutdown", deadline) == ["shutdown"], "shutdown")
            effect.wait(deadline)
            daemon.wait(deadline)
            active_phase = "capture verification"
            result = verify_capture(capture, phases, transitions, daemon.tail())
            result.update(generation=a[0], clock_epoch=a[2],
                          source_stream=a[1], effect_stream=b[1],
                          daemon_pid=daemon.proc.pid, source_pid=source.proc.pid,
                          effect_pid=effect.proc.pid)
            return result
        except Exception as exc:
            stop_error = None
            try:
                if daemon is not None and daemon.proc.poll() is None:
                    daemon.proc.terminate()
                    daemon.proc.wait(timeout=5)
            except (OSError, subprocess.TimeoutExpired) as stop_exc:
                stop_error = type(stop_exc).__name__
            report = dict(error_type=type(exc).__name__, phase=active_phase,
                          elapsed_s=time.monotonic() - started,
                          stop_error=stop_error, completed_phases=phases,
                          transitions=transitions,
                          processes=[dict(name=p.name, returncode=p.proc.poll(),
                                          last_request=p.last_request,
                                          last_duration_s=p.last_duration_s,
                                          log=p.tail()) for p in processes])
            payload = json.dumps(report, indent=2)
            print("multi-client failure diagnostics:\n" + payload, file=sys.stderr)
            try:
                (output / "failure.json").write_text(payload + "\n")
            except OSError as write_exc:
                print("failure report write:", write_exc, file=sys.stderr)
            raise


def main():
    root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--daemon", required=True, type=Path)
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--session", type=Path,
                        default=root / "examples/session/multi_client.session.json")
    parser.add_argument("--sdk-root", type=Path, default=root / "python")
    parser.add_argument("--output-dir", type=Path,
                        help="new directory to retain capture and numerical report")
    args = parser.parse_args()
    args.daemon = args.daemon.resolve()
    args.source = args.source.resolve()
    args.session = args.session.resolve()
    args.sdk_root = args.sdk_root.resolve()
    with tempfile.TemporaryDirectory(prefix="grafite-demo-") as tmp:
        work = Path(tmp).resolve()
        output = work / "output" if args.output_dir is None else args.output_dir.resolve()
        output.mkdir()  # Never overwrite an earlier experiment.
        report = experiment(args, work, output)
        (output / "metrics.json").write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(report, indent=2))
    print("MULTI-CLIENT NUMERICAL CHECKS PASSED")


if __name__ == "__main__":
    main()
