"""Numerical end-to-end regression of the shipped subtractive instrument.

The test is an independent Python SDK consumer and hosts no DSP code.
Only the controller issues musical commands; the harness explicitly
stops its own daemon to export the bounded diagnostic capture.
"""
import argparse
from array import array
from collections import deque
from dataclasses import asdict
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

RATE = 48000
BLOCK = 512
STATIONARY_WINDOW = RATE // 4
MODULATION_WINDOW = RATE // 2
SETTLE = 12000
CAPACITY = 60 * RATE
EXPERIMENT_TIMEOUT = 150
DAEMON_TIMEOUT = 170
CLOCK_PROGRESS_TIMEOUT = 10

# Application units, with independent expected receiver targets.
# Change the complete patch using the public controller, not the JSON.
PATCH = (
    ("osc1.tune", 0, 1),
    ("osc2.tune", 0, 1),
    ("osc3.tune", -12, 0.5),
    ("osc1.waveform", "triangle", 1),
    ("osc2.waveform", "reverse_saw", 4),
    ("osc3.waveform", "square", 3),
    ("osc1.range", "down_1", 2),
    ("osc2.range", "up_1", 4),
    ("osc3.range", "unison", 3),
    ("osc1.fine", 12, 12),
    ("osc2.fine", -7, -7),
    ("osc3.fine", 0, 0),
    ("master.tune", 0, 0),
    ("keyboard.glide", 0.02, 0.02),
    ("keyboard.priority", "high", 2),
    ("keyboard.glide_mode", "always", 1),
    ("keyboard.retrigger", "note_on", 1),
    ("osc1.level", 0, 0),
    ("osc2.level", 0, 0),
    ("osc3.level", 100, 1),
    ("osc1.enabled", "on", 1),
    ("osc2.enabled", "on", 1),
    ("osc3.enabled", "on", 1),
    ("noise.enabled", "off", 0),
    ("noise.level", 100, 1),
    ("noise.color", "white", 0),
    ("external.enabled", "on", 1),
    ("external.level", 100, 1),
    ("feedback.level", 0, 0),
    ("feedback.enabled", "off", 0),
    ("osc3.frequency_mode", "follow", 0),
    ("osc3.frequency", 640, 640),
    ("osc3.frequency_range", "normal", 0),
    ("modulation.mix", 0, 0),
    ("osc1.modulation_depth", 12, 12),
    ("osc2.modulation_depth", 7, 7),
    ("osc1.modulation_enabled", "off", 0),
    ("osc2.modulation_enabled", "off", 0),
    ("filter.cutoff", 3000, 3000),
    ("filter.resonance", 0, 0),
    ("filter.drive", 1.25, 1.25),
    ("filter.contour", 0, 0),
    ("filter.modulation_depth", 2, 2),
    ("filter.modulation_enabled", "off", 0),
    ("filter.keyboard_tracking", 0, 0),
    ("contour.release_mode", "independent", 0),
    ("filter_env.attack", 0.02, 0.02),
    ("filter_env.decay", 0.15, 0.15),
    ("filter_env.sustain", 50, 0.5),
    ("filter_env.release", 0.1, 0.1),
    ("amp_env.attack", 0.01, 0.01),
    ("amp_env.decay", 0.05, 0.05),
    ("amp_env.sustain", 100, 1),
    ("amp_env.release", 0.15, 0.15),
    ("master.gain", 0.04, 0.04),
)


def require(condition, message):
    if not condition:
        raise RuntimeError(str(message))


def wait_until(predicate, deadline, description):
    limit = min(deadline, time.monotonic() + 10)
    while time.monotonic() < limit:
        value = predicate()
        if value is not None:
            return value
        time.sleep(0.05)
    raise RuntimeError("deadline: " + description)


def observe_clock_anchor(read_status, caps, deadline, *,
                         now=time.monotonic, sleep=time.sleep):
    """Observe a coherent frame without retrying failures or mutations.

    A successful status response can contain no clock anchor when the
    atomic publication overlaps the reader. Like the multi-client
    example, permit at most four validated observations, 2 ms apart.
    Identity, operating state, capacity and the absolute deadline remain
    strict on every observation.
    """
    for attempt in range(4):
        require(now() < deadline, "overall experiment deadline: clock anchor")
        status = read_status()
        mute = status.host_mute
        require(status.generation == caps.generation
                and status.clock_epoch == caps.clock_epoch
                and status.backend == "null" and status.graph_count == 1
                and status.sample_rate == caps.sample_rate
                and status.max_block == caps.max_block
                and not (mute.pending or mute.requested_muted
                         or mute.completed_muted),
                "unexpected runtime state")
        frame = status.clock_anchor_frame
        require(frame is None or 0 <= frame < CAPACITY,
                "clock anchor outside capture budget")
        require(now() < deadline, "overall experiment deadline: clock anchor")
        if frame is not None:
            return frame
        if attempt < 3:
            sleep(min(0.002, max(0, deadline - now())))
    raise RuntimeError("processing clock anchor unavailable")


def wait_for_frame(read_frame, target, deadline, *,
                   now=time.monotonic, sleep=time.sleep):
    """Wait for a monotonic frame target with a bounded no-progress guard.

    Slow but advancing processing is not a stalled clock. The absolute
    deadline never moves. Transport failures propagate without retry.
    Return first/last successful observations for timing diagnostics.
    """
    first = last = None
    last_progress = None
    while now() < deadline:
        frame = read_frame()
        observed_at = now()
        if observed_at >= deadline:
            break
        if first is None:
            first = (observed_at, frame)
            last_progress = observed_at
        elif frame < last[1]:
            raise RuntimeError(f"processing clock regressed: {last[1]} -> {frame}")
        elif frame > last[1]:
            last_progress = observed_at
        elif observed_at - last_progress >= CLOCK_PROGRESS_TIMEOUT:
            raise RuntimeError(f"processing clock no progress: frame {frame}, "
                               f"target {target}")
        last = (observed_at, frame)
        if frame >= target:
            return first, last
        sleep(min(0.05, max(0, deadline - now())))
    raise RuntimeError(f"overall experiment deadline: processing frame {target}")


def read_log(log, tail=32768):
    size = os.fstat(log.fileno()).st_size
    return os.pread(log.fileno(), min(size, tail),
                    max(0, size - tail)).decode("utf-8", "replace")


def near(a, b, relative=0.01):
    return abs(a - b) <= abs(b) * relative


def measurement_window(expected_hz):
    """Retain the longer observation for stochastic or time-varying tests.

    Quarter-second stationary windows contain integer cycle counts at
    220, 440, 640 and 880 Hz; the bent-note measurement still spans
    more than 120 cycles. Silence uses the same stationary window.
    The settling guard and all acceptance thresholds are unchanged.
    """
    if expected_hz in ("noise", "low_frequency", "pitch_modulation",
                       "filter_modulation"):
        return MODULATION_WINDOW
    return STATIONARY_WINDOW


def next_phase_frame(anchor, margin, previous_end=None):
    """Schedule after any pending analysis window, with the original lead.

    Only schedule future mutations, never shorten a guard/window or
    reuse a receipt. A pending phase must still finish before the next
    state observation or before recording the following phase.
    """
    frame = anchor + margin
    return frame if previous_end is None else max(frame, previous_end)


def verify_capture(directory, phases, commands, log):
    info = json.loads((directory / "capture.json").read_text())
    require(info["format"] == "grafite.diagnostic.capture"
            and info["version"] == 1
            and info["encoding"] == "float32-le"
            and info["layout"] == "frame-interleaved"
            and info["sample_rate"] == RATE
            and info["first_frame"] == 0
            and info["capacity_frames"] == CAPACITY
            and info["invalid_blocks"] == 0
            and info["buses"] == [{"id": "main", "channels": 1}], info)
    count = info["captured_frames"]
    require(phases[-1]["end"] <= count == info["processed_frames"] <= CAPACITY
            and not info["truncated"], info)
    stopped = re.search(r"^grafited stopped mode=session (.+)$", log, re.M)
    require(stopped is not None, "missing final daemon diagnostics")
    stats = dict(re.findall(r"(\w+)=([^\s]+)", stopped.group(1)))
    require(int(stats["frames"]) == count and stats["healthy"] == "1"
            and int(stats["events_delivered"]) == len(commands), stats)
    for name in ("events_late", "events_dropped", "nonfinite",
                 "output_clipped", "output_nonfinite_replaced",
                 "mute_invalid_blocks", "mute_pending",
                 "output_invalid_blocks"):
        require(int(stats[name]) == 0, stats)
    binary = directory / "samples.f32le"
    require(binary.stat().st_size == count * 4, "capture byte length")
    samples = array("f")
    require(samples.itemsize == 4, "unsupported native float width")
    with binary.open("rb") as stream:
        samples.fromfile(stream, count)
    if sys.byteorder != "little":
        samples.byteswap()
    peak = 0.0
    for index, sample in enumerate(samples):
        if not math.isfinite(sample) or abs(sample) > 1:
            raise RuntimeError(f"invalid raw output sample {index}: {sample}")
        peak = max(peak, abs(sample))

    by_name = {}
    for phase in phases:
        start, end = phase["start"], phase["end"]
        expected = phase["expected_hz"]
        window = measurement_window(expected)
        require(0 <= start < end <= count and end - start == window, phase)
        x = samples[start:end]
        rms = math.sqrt(math.fsum(v * v for v in x) / window)
        phase["rms"] = rms
        phase["peak"] = max(abs(v) for v in x)
        if expected is None:
            require(phase["peak"] <= 1e-8, ("expected silence", phase))
        elif expected == "low_frequency":
            require(rms > 1e-5, ("expected low frequency", phase))
            crossings = [n - 1 - x[n - 1] / (x[n] - x[n - 1])
                         for n in range(1, len(x)) if x[n - 1] <= 0 < x[n]]
            require(len(crossings) >= 3, ("low frequency crossings", phase))
            measured = RATE * (len(crossings) - 1) / (crossings[-1] - crossings[0])
            require(abs(measured - 10) <= 0.1, ("low frequency", measured))
            phase["measured_hz"] = measured
        elif expected == "filter_modulation":
            require(rms > 1e-5, ("expected filter modulation", phase))
            # Compare RMS of short windows away from the 10 Hz square
            # transitions, rather than estimating the carrier pitch.
            width = RATE // 100
            windows = [math.sqrt(math.fsum(v * v for v in x[i:i + width]) / width)
                       for i in range(0, len(x) - width + 1, width)]
            phase["rms_max_to_min"] = max(windows) / max(min(windows), 1e-12)
            require(phase["rms_max_to_min"] > 5, ("filter modulation contrast", phase))
        elif expected == "pitch_modulation":
            require(rms > 1e-5, ("expected modulated signal", phase))
            crossings = [n - 1 - x[n - 1] / (x[n] - x[n - 1])
                         for n in range(1, len(x)) if x[n - 1] <= 0 < x[n]]
            instantaneous = [RATE / (b - a)
                             for a, b in zip(crossings, crossings[1:])]
            lower = [v for v in instantaneous if abs(v - 220) <= 1]
            upper = [v for v in instantaneous if abs(v - 880) <= 1]
            require(len(lower) >= 10 and len(upper) >= 10,
                    ("missing pitch modulation plateaus", len(lower), len(upper)))
            phase["low_plateau_hz"] = math.fsum(lower) / len(lower)
            phase["high_plateau_hz"] = math.fsum(upper) / len(upper)
        elif expected == "noise":
            require(rms > 1e-5, ("expected noise signal", phase))
        else:
            require(rms > 1e-5, ("expected audible signal", phase))
            crossings = []
            for n in range(1, len(x)):
                a, b = x[n - 1], x[n]
                if a <= 0 < b:
                    crossings.append(n - 1 - a / (b - a))
            require(len(crossings) > 10, ("too few crossings", phase))
            measured = RATE * (len(crossings) - 1) / (
                crossings[-1] - crossings[0])
            require(abs(measured - expected) <= 0.25,
                    ("fundamental frequency", phase, measured))
            phase["measured_hz"] = measured
        by_name[phase["name"]] = phase

    def ratio(a, b):
        return by_name[a]["rms"] / by_name[b]["rms"]

    ratios = {
        "master_double": ratio("master_double", "baseline"),
        "level_half": ratio("level_half", "master_double"),
        "filter_attenuation": ratio("low_cutoff", "retuned"),
        "sustain_retention": ratio("sustained", "bent"),
    }
    require(near(ratios["master_double"], 2), ratios)
    require(near(ratios["level_half"], 0.5), ratios)
    require(0 < ratios["filter_attenuation"] < 0.25, ratios)
    require(near(ratios["sustain_retention"], 1), ratios)
    ratios["tracking_a5_to_a4"] = ratio("tracking_a5", "tracking_a4")
    require(near(ratios["tracking_a5_to_a4"], 1), ratios)
    ratios["filter_mod_wheel_zero"] = ratio("filter_mod_wheel_zero", "tracking_a4")
    require(near(ratios["filter_mod_wheel_zero"], 1), ratios)
    # Same held sine, cutoff, drive and master; only the internal
    # feedback switch or level changes. The final phase restores the
    # active loop and halves master, which is outside the loop.
    ratios["feedback_on_to_off"] = ratio("feedback_on", "feedback_baseline")
    ratios["feedback_zero_to_off"] = ratio("feedback_zero", "feedback_baseline")
    ratios["feedback_master_half"] = ratio("feedback_master_half", "feedback_on")
    # For this particular sine/drive/cutoff, the delayed return is
    # predominantly out of phase. Use a broad attenuation interval,
    # not a fitted reference or a monotonic-gain claim for other patches.
    require(0.55 < ratios["feedback_on_to_off"] < 0.85, ratios)
    require(near(ratios["feedback_zero_to_off"], 1), ratios)
    require(near(ratios["feedback_master_half"], 0.5), ratios)
    ratios["pink_to_white"] = ratio("pink_noise", "white_noise")
    # Filtered noise is not RMS-equalized. Broad bound, not a pure PSD test.
    require(0.1 < ratios["pink_to_white"] < 2, ratios)

    # Coherent 440 Hz windows, same filter and gain: compare third harmonic
    # of the isolated square and sine. No extra measurement phase or timeout.
    def harmonic_ratio(name):
        phase = by_name[name]
        x = samples[phase["start"]:phase["end"]]
        def amplitude(harmonic):
            omega = 2 * math.pi * 440 * harmonic / RATE
            re = math.fsum(v * math.cos(omega * i) for i, v in enumerate(x))
            im = math.fsum(v * math.sin(omega * i) for i, v in enumerate(x))
            return math.hypot(re, im)
        return amplitude(3) / amplitude(1)
    ratios["square_third_harmonic"] = harmonic_ratio("retuned")
    ratios["sine_third_harmonic"] = harmonic_ratio("reattack")
    require(ratios["square_third_harmonic"] > 0.15 and
            ratios["sine_third_harmonic"] < 0.01, ratios)

    event_frames = {c["name"]: c["frame"] for c in commands}
    # Duplicate selected Note On in the settled sine phase, before the
    # existing analysis window. The envelope should rise from sustain.
    attack = event_frames["retrigger"]
    def local_rms(start, end):
        return math.sqrt(math.fsum(v * v for v in samples[start:end]) / (end - start))
    before = local_rms(attack - 480, attack)
    after = local_rms(attack + 240, attack + 960)
    require(before > 1e-5 and after / before > 1.4,
            ("musical retrigger", before, after))
    ratios["retrigger_rms"] = after / before
    first_note = event_frames["note_on"]
    pedal_up = event_frames["pedal_up"]
    second_note = event_frames["second_note"]
    kill = event_frames["kill"]
    require(all(v == 0 for v in samples[:first_note]),
            "nonzero output before first Note On")
    # Shared decay mode selects 50 ms, NOT the 150 ms independent
    # release. The extra block avoids asserting its rounding rule.
    release_end = pedal_up + RATE // 20 + BLOCK
    require(release_end < second_note
            and max(abs(v) for v in samples[pedal_up:pedal_up + RATE // 100]) > 1e-5
            and all(v == 0 for v in samples[release_end:second_note]),
            "pedal release did not produce a tail followed by silence")
    require(max(abs(v) for v in samples[kill - BLOCK:kill]) > 1e-5
            and all(v == 0 for v in samples[kill:]),
            "CC120 did not silence the VCA at its scheduled sample")
    return {"captured_frames": count, "peak": peak, "ratios": ratios,
            "phases": phases, "commands": commands, "daemon_stats": stats}


def experiment(args, root, output):
    # The consumer sees copied public SDK and application code only.
    consumer = root / "consumer"
    consumer.mkdir()
    shutil.copytree(args.sdk_root / "grafite_client",
                    consumer / "grafite_client",
                    ignore=shutil.ignore_patterns("__pycache__"))
    shutil.copy2(args.controller, consumer / "controller.py")
    sys.path.insert(0, str(consumer))
    import grafite_client
    import controller
    from grafite_client import Client, Queued, discover

    require(Path(grafite_client.__file__).resolve().parent
            == consumer / "grafite_client"
            and Path(controller.__file__).resolve() == consumer / "controller.py",
            "consumer import origin")
    os.environ["GRAFITE_RUNTIME_DIR"] = str(root / "runtime")
    os.environ.pop("GRAFITED_TOKEN", None)
    capture = output / "capture"
    started = time.monotonic()
    deadline = started + EXPERIMENT_TIMEOUT
    trace = deque(maxlen=64)
    status_count = 0
    status_max_ms = 0.0
    stage = "startup"
    last_frame = None
    last_http = None
    pending_target = None
    pending_phase = None
    commands = []
    phases = []

    def record(kind, **fields):
        trace.append(dict(kind=kind, elapsed_s=time.monotonic() - started,
                          stage=stage, **fields))

    def diagnostics():
        return dict(elapsed_s=time.monotonic() - started, stage=stage,
                    last_frame=last_frame, last_http=last_http,
                    pending_target=pending_target,
                    pending_measurement=pending_phase,
                    experiment_timeout_s=EXPERIMENT_TIMEOUT,
                    clock_progress_timeout_s=CLOCK_PROGRESS_TIMEOUT,
                    status_count=status_count, status_max_ms=status_max_ms,
                    commands=commands, completed_phases=phases,
                    recent=list(trace))
    with tempfile.TemporaryFile() as log:
        proc = subprocess.Popen(
            [str(args.daemon), "--backend=null", "--no-midi", "--listen=0",
             "--state",
             "--session=" + str(args.session),
             f"--seconds={DAEMON_TIMEOUT}",
             "--capture-dir=" + str(capture),
             "--capture-frames=" + str(CAPACITY)],
            stdout=log, stderr=subprocess.STDOUT)
        instrument = None
        try:
            def alive():
                if proc.poll() is not None:
                    raise RuntimeError("daemon exited: " + read_log(log))

            def port_ready():
                alive()
                match = re.search(r"grafited http=127\.0\.0\.1:(\d+)",
                                  read_log(log))
                return int(match.group(1)) if match else None

            port = wait_until(port_ready, deadline, "daemon startup")
            stage = "discovery"
            record("startup", port=port)
            instances = discover()
            require(len(instances) == 1 and instances[0].pid == proc.pid
                    and instances[0].port == port, "isolated daemon discovery")
            client = Client.connect_local(port=port, instance=instances[0].instance)
            stage = "controller discovery"
            instrument = controller.InstrumentController(client)
            record("controller ready")
            caps = client.capabilities
            require(caps.sample_rate == RATE and caps.max_block == BLOCK
                    and "absolute_frame" in caps.scheduling
                    and caps.horizon_frames >= RATE * 1.5
                    and caps.lead_frames < RATE // 4
                    and instrument.midi_writable
                    and instrument.midi_source == "service", "instrument capabilities")

            def read_status():
                nonlocal status_count, status_max_ms, last_frame, last_http
                alive()
                before = time.monotonic()
                try:
                    status = client.status()
                except Exception as exc:
                    record("status error", duration_ms=(time.monotonic() - before) * 1000,
                           error=type(exc).__name__)
                    raise
                duration = (time.monotonic() - before) * 1000
                status_count += 1
                status_max_ms = max(status_max_ms, duration)
                last_frame = status.clock_anchor_frame
                last_http = asdict(status.http)
                record("status", frame=last_frame, duration_ms=duration,
                       generation=status.generation, clock_epoch=status.clock_epoch,
                       backend=status.backend, graph_count=status.graph_count,
                       sample_rate=status.sample_rate, max_block=status.max_block,
                       host_mute=asdict(status.host_mute), http=last_http)
                return status

            def clock():
                return observe_clock_anchor(read_status, caps, deadline)

            def wait_frame(target):
                nonlocal pending_target
                require(target + BLOCK < CAPACITY, "capture budget")
                pending_target = target + BLOCK
                record("wait frame", target=pending_target)
                before = time.monotonic()
                first, last = wait_for_frame(
                    clock, pending_target, deadline)
                reached_frame = last[1]
                elapsed = time.monotonic() - before
                # Rate between actual successful status observations, not
                # between a stale pre-wait frame and the end of the wait.
                observation_s = last[0] - first[0]
                record("frame reached", target=pending_target,
                       frame=reached_frame, duration_s=elapsed,
                       observed_frames_per_s=(last[1] - first[1]) / observation_s
                       if observation_s > 0 else None)
                pending_target = None
                return reached_frame

            def future(margin=RATE // 2):
                # Admission can overlap the preceding capture window,
                # but the scheduled mutation must never enter it.
                end = pending_phase["end"] if pending_phase else None
                return next_phase_frame(clock(), margin, end)

            stream_id = None

            def submit(name, frame, callback, *values):
                nonlocal stream_id, stage
                stage = "submit " + name
                require(pending_phase is None or frame >= pending_phase["end"],
                        "mutation overlaps pending measurement")
                before = time.monotonic()
                try:
                    receipt = callback(*values, frame=frame)
                except Exception as exc:
                    record("submit error", frame=frame,
                           duration_ms=(time.monotonic() - before) * 1000,
                           error=type(exc).__name__)
                    raise
                record("receipt", frame=frame,
                       duration_ms=(time.monotonic() - before) * 1000)
                outcome = receipt.outcome
                if stream_id is None:
                    stream_id = receipt.stream_id
                require(isinstance(outcome, Queued) and not receipt.replayed
                        and receipt.generation == caps.generation
                        and stream_id > 0 and receipt.stream_id == stream_id
                        and receipt.sequence == len(commands) + 1
                        and outcome.clock_epoch == caps.clock_epoch
                        and outcome.scheduled_frame == frame
                        and outcome.adjustment_frames == 0, receipt)
                commands.append(dict(name=name, frame=frame,
                                     sequence=receipt.sequence, stream=stream_id,
                                     values=values))

            def applied(frame, expected):
                nonlocal stage
                finish_measurement()
                stage = "applied " + ",".join(expected)
                # Do not repeatedly enumerate all parameters before the
                # scheduled frame can possibly have been processed.
                wait_frame(frame)
                def observed():
                    alive()
                    found = {}
                    before = time.monotonic()
                    pages = instrument.state()
                    record("parameter pages", count=len(pages),
                           duration_ms=(time.monotonic() - before) * 1000)
                    for page in pages:
                        end = page["applied_frame_end"]
                        require(page["generation"] == caps.generation,
                                "wrong state generation")
                        if end is None or end <= frame:
                            continue
                        for value in page["values"]:
                            name = value["name"]
                            if name not in expected:
                                continue
                            target = expected[name]
                            raw = value["applied_raw"]
                            if (raw is not None
                                    and math.isclose(value["requested_raw"], target,
                                                     abs_tol=1e-7, rel_tol=1e-6)
                                    and math.isclose(raw, target,
                                                     abs_tol=1e-7, rel_tol=1e-6)):
                                found[name] = dict(
                                    expected_raw=target,
                                    requested_raw=value["requested_raw"],
                                    applied_raw=raw, frame_end=end,
                                    sequence=page["applied_sequence"])
                    return found if set(found) == set(expected) else None
                return wait_until(observed, deadline, "applied parameter targets")

            def finish_measurement():
                nonlocal pending_phase, stage
                if pending_phase is None:
                    return
                phase = pending_phase
                stage = "measure " + phase["name"]
                before = time.monotonic()
                wait_frame(phase["end"])
                phases.append(dict(**phase,
                                   elapsed_s=time.monotonic() - started,
                                   wait_s=time.monotonic() - before))
                record("phase completed", start=phase["start"], end=phase["end"])
                pending_phase = None

            def measure(name, start, hz):
                nonlocal pending_phase, stage
                finish_measurement()
                stage = "plan measurement " + name
                end = start + measurement_window(hz)
                require(not phases or start >= phases[-1]["end"],
                        "overlapping measurement windows")
                require(end + BLOCK < CAPACITY, "capture budget")
                pending_phase = dict(name=name, start=start, end=end,
                                     expected_hz=hz)
                record("phase planned", start=start, end=end)

            # Silence is measured before any Note On, including initial patch
            # changes. The shared producer can schedule equal-frame events.
            initial = future(RATE * 3 // 2)
            for name, value, _ in PATCH:
                submit(name, initial, instrument.set, name, value)
            observations = {"initial_patch": applied(
                initial, {name: raw for name, _, raw in PATCH})}
            measure("initial_silence", initial + SETTLE, None)

            frame = future()
            submit("note_on", frame, instrument.note_on, 69, 100)
            submit("lower_note", frame, instrument.note_on, 57, 100)
            measure("baseline", frame + SETTLE, 220.0)

            def change(name, control, value, raw, hz):
                frame = future()
                submit(name, frame, instrument.set, control, value)
                observations[name] = applied(frame, {control: raw})
                measure(name, frame + SETTLE, hz)

            change("master_double", "master.gain", 0.08, 0.08, 220.0)
            change("level_half", "osc3.level", 50, 0.5, 220.0)
            frame = future()
            submit("retuned", frame, instrument.tune, 3, 0)
            observations["retuned"] = applied(frame, {"osc3.tune": 1})
            measure("retuned", frame + SETTLE, 440.0)
            # A four-pole ladder attenuates more strongly than the SVF.
            # Keep the low-cutoff signal measurable while retaining the
            # independent attenuation-ratio gate (<0.25).
            change("low_cutoff", "filter.cutoff", 180, 180, 440.0)

            frame = future()
            submit("restore_cutoff", frame, instrument.set, "filter.cutoff", 3000)
            submit("bend_up", frame, instrument.bend, 16383)
            observations["restore_cutoff"] = applied(frame, {"filter.cutoff": 3000})
            bent = 440.0 * 2 ** (2 / 12)
            measure("bent", frame + SETTLE, bent)

            frame = future()
            submit("lower_release", frame, instrument.note_off, 57)
            submit("pedal_down", frame, instrument.sustain, True)
            submit("note_off", frame, instrument.note_off, 69)
            measure("sustained", frame + SETTLE, bent)
            frame = future()
            submit("decay_switch", frame, instrument.set, "contour.release_mode", "decay")
            submit("pedal_up", frame, instrument.sustain, False)
            observations["decay_switch"] = applied(frame, {"contour.release_mode": 2})
            measure("released", frame + SETTLE, None)

            frame = future()
            submit("release_restore", frame, instrument.set, "contour.release_mode", "independent")
            submit("bend_center", frame, instrument.bend, 8192)
            submit("sine_wave", frame, instrument.waveform, 3, "sine")
            submit("range_up", frame, instrument.range, 3, 4)
            submit("base_down", frame, instrument.tune, 3, -12)
            submit("master_tune", frame, instrument.set, "master.tune", 50)
            submit("fine_compensate", frame, instrument.fine, 3, -50)
            submit("half_sustain", frame, instrument.set, "amp_env.sustain", 50)
            submit("second_note", frame, instrument.note_on, 69, 100)
            submit("retrigger", frame + RATE // 10, instrument.note_on, 69, 100)
            observations["sine_wave"] = applied(frame, {
                "osc3.waveform": 0, "osc3.range": 4, "osc3.tune": 0.5,
                "master.tune": 50, "osc3.fine": -50, "amp_env.sustain": 0.5})
            measure("reattack", frame + SETTLE, 440.0)
            frame = future()
            submit("osc3_off", frame, instrument.set, "osc3.enabled", "off")
            submit("noise_on", frame, instrument.set, "noise.enabled", "on")
            observations["white_noise"] = applied(frame, {
                "osc3.enabled": 0, "noise.enabled": 1})
            measure("white_noise", frame + SETTLE, "noise")
            change("pink_noise", "noise.color", "pink", 1, "noise")
            change("sources_off", "noise.enabled", "off", 0, None)
            frame = future()
            # No measurement was made between restore and fixed mode.
            # Apply both at one frame and still verify all three targets.
            submit("osc3_restore", frame, instrument.set, "osc3.enabled", "on")
            submit("osc3_fixed", frame, instrument.set, "osc3.frequency_mode", "fixed")
            submit("osc3_fine_zero", frame, instrument.set, "osc3.fine", 0)
            observations["fixed_frequency"] = applied(frame, {
                "osc3.enabled": 1, "osc3.frequency_mode": 1, "osc3.fine": 0})
            measure("fixed_frequency", frame + SETTLE, 640.0)
            frame = future()
            submit("fixed_bend", frame, instrument.bend, 16383)
            submit("fixed_note", frame, instrument.note_on, 81, 100)
            measure("fixed_after_midi", frame + SETTLE, 640.0)
            change("fixed_low", "osc3.frequency_range", "low", 1, "low_frequency")
            # Keep OSC3 at 10 Hz, but take it out of the audible mixer.
            # The modulation tap is before the audio level and switch.
            frame = future(RATE * 3 // 2)
            submit("mod_osc3_off", frame, instrument.set, "osc3.enabled", "off")
            submit("mod_osc3_square", frame, instrument.waveform, 3, "square")
            submit("mod_osc1_level", frame, instrument.set, "osc1.level", 100)
            submit("mod_osc1_sine", frame, instrument.waveform, 1, "sine")
            submit("mod_osc1_range", frame, instrument.range, 1, 8)
            submit("mod_osc1_fine", frame, instrument.fine, 1, 0)
            submit("mod_master_zero", frame, instrument.set, "master.tune", 0)
            submit("mod_bend_center", frame, instrument.bend, 8192)
            submit("mod_note_off", frame, instrument.note_off, 81)
            submit("mod_osc1_on", frame, instrument.set, "osc1.modulation_enabled", "on")
            submit("mod_wheel_full", frame, instrument.modulation_wheel, 127)
            observations["pitch_modulation"] = applied(frame, {
                "osc3.enabled": 0, "osc3.waveform": 3,
                "osc1.level": 1, "osc1.waveform": 0, "osc1.range": 3,
                "osc1.fine": 0, "master.tune": 0, "osc1.modulation_enabled": 1})
            measure("pitch_modulation", frame + SETTLE, "pitch_modulation")
            frame = future()
            submit("mod_wheel_zero", frame, instrument.modulation_wheel, 0)
            measure("wheel_zero", frame + SETTLE, 440.0)
            frame = future()
            submit("pitch_mod_off", frame, instrument.set, "osc1.modulation_enabled", "off")
            submit("tracking_cutoff", frame, instrument.set, "filter.cutoff", 440)
            submit("tracking_on", frame, instrument.set, "filter.keyboard_tracking", 100)
            submit("tracking_resonance", frame, instrument.set, "filter.resonance", 50)
            submit("tracking_drive", frame, instrument.set, "filter.drive", 1)
            observations["tracking_a4"] = applied(frame, {
                "osc1.modulation_enabled": 0, "filter.cutoff": 440,
                "filter.keyboard_tracking": 1, "filter.resonance": 3,
                "filter.drive": 1})
            measure("tracking_a4", frame + SETTLE, 440.0)
            frame = future()
            submit("tracking_a5_note", frame, instrument.note_on, 81, 100)
            measure("tracking_a5", frame + SETTLE, 880.0)
            frame = future()
            submit("tracking_a5_off", frame, instrument.note_off, 81)
            submit("filter_mod_on", frame, instrument.set, "filter.modulation_enabled", "on")
            submit("filter_mod_wheel", frame, instrument.modulation_wheel, 127)
            observations["filter_modulation"] = applied(frame, {"filter.modulation_enabled": 1})
            measure("filter_modulation", frame + SETTLE, "filter_modulation")
            frame = future()
            submit("filter_mod_wheel_zero", frame, instrument.modulation_wheel, 0)
            measure("filter_mod_wheel_zero", frame + SETTLE, 440.0)

            # A stationary 440 Hz sine at a higher cutoff and drive
            # gives a measurable delayed-loop effect, without operating
            # near ladder self-oscillation. Keep the existing guard,
            # capture capacity, deadlines and numerical phase checks.
            frame = future(RATE * 3 // 2)
            submit("feedback_cutoff", frame, instrument.set, "filter.cutoff", 3000)
            submit("feedback_resonance", frame, instrument.set, "filter.resonance", 0)
            submit("feedback_drive", frame, instrument.set, "filter.drive", 4)
            submit("feedback_tracking_off", frame, instrument.set,
                   "filter.keyboard_tracking", 0)
            submit("feedback_filter_mod_off", frame, instrument.set,
                   "filter.modulation_enabled", "off")
            submit("feedback_prepare_level", frame, instrument.set, "feedback.level", 4)
            observations["feedback_baseline"] = applied(frame, {
                "filter.cutoff": 3000, "filter.resonance": 0, "filter.drive": 4,
                "filter.keyboard_tracking": 0, "filter.modulation_enabled": 0,
                "feedback.level": 4, "feedback.enabled": 0})
            measure("feedback_baseline", frame + SETTLE, 440.0)
            change("feedback_on", "feedback.enabled", "on", 1, 440.0)
            change("feedback_zero", "feedback.level", 0, 0, 440.0)
            frame = future()
            submit("feedback_restore", frame, instrument.set, "feedback.level", 4)
            submit("feedback_master", frame, instrument.set, "master.gain", 0.04)
            observations["feedback_master_half"] = applied(frame, {
                "feedback.level": 4, "feedback.enabled": 1, "master.gain": 0.04})
            measure("feedback_master_half", frame + SETTLE, 440.0)
            frame = future()
            submit("kill", frame, instrument.kill)
            measure("killed", frame, None)
            finish_measurement()

            stage = "controller close"
            require(instrument.close(), "controller stream close")
            after_close = clock()
            measure("after_close", after_close + BLOCK, None)
            finish_measurement()
            # Administration belongs to the test harness, never to the
            # ordinary application close path. No implicit shutdown/retry.
            stage = "daemon shutdown"
            client.shutdown()
            require(proc.wait(timeout=5) == 0, "daemon shutdown failed")
            stage = "capture verification"
            result = verify_capture(capture, phases, commands, read_log(log))
            result.update(generation=caps.generation, clock_epoch=caps.clock_epoch,
                          stream=stream_id, daemon_pid=proc.pid,
                          consumer_pid=os.getpid(), applied_observations=observations,
                          timing=diagnostics())
            return result
        except Exception as exc:
            # Final service counters are emitted only on orderly stop.
            # Do not issue another HTTP request after an unresolved failure.
            report = diagnostics()
            stop_error = None
            try:
                if proc.poll() is None:
                    proc.terminate()
                    proc.wait(timeout=5)
            except (OSError, subprocess.TimeoutExpired) as stop_exc:
                stop_error = type(stop_exc).__name__
            report.update(error_type=type(exc).__name__, error=str(exc),
                          stop_error=stop_error, daemon_returncode=proc.poll(),
                          daemon_log=read_log(log))
            payload = json.dumps(report, indent=2)
            print("subtractive failure diagnostics:\n" + payload, file=sys.stderr)
            try:
                (output / "failure.json").write_text(payload + "\n")
            except OSError as write_exc:
                print("failure report write:", write_exc, file=sys.stderr)
            raise
        finally:
            # On failure stop the test-owned child, not an arbitrary service.
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


def main():
    source = Path(__file__).resolve().parents[2]
    instrument = source / "examples/instruments/subtractive"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--daemon", required=True, type=Path)
    parser.add_argument("--session", type=Path,
                        default=instrument / "subtractive.session.json")
    parser.add_argument("--controller", type=Path,
                        default=instrument / "controller.py")
    parser.add_argument("--sdk-root", type=Path, default=source / "python")
    parser.add_argument("--output-dir", type=Path,
                        help="new directory for retained capture and metrics")
    args = parser.parse_args()
    for name in ("daemon", "session", "controller", "sdk_root"):
        setattr(args, name, getattr(args, name).resolve())
    with tempfile.TemporaryDirectory(prefix="grafite-subtractive-") as tmp:
        root = Path(tmp).resolve()
        output = root / "output" if args.output_dir is None else args.output_dir.resolve()
        output.mkdir()  # Refuse to overwrite any previous report.
        report = experiment(args, root, output)
        (output / "metrics.json").write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(report, indent=2))
    print("SUBTRACTIVE END-TO-END NUMERICAL CHECKS PASSED")


if __name__ == "__main__":
    main()
