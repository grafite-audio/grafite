"""Verify the actual daemon's raw connected-session capture, without hardware."""
import json
import math
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def capture_run(base, args, target_frame):
    # Poll the actual DSP anchor, not a presumed wall-time sample count.
    with tempfile.TemporaryFile() as log:
        proc = subprocess.Popen(base + args + ["--state"], stdout=log,
                                stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                output = os.pread(log.fileno(), 65536, 0)
                require(proc.poll() is None, repr(output))
                frames = re.findall(rb"session_frame=(\d+)", output)
                if frames and int(frames[-1]) >= target_frame:
                    break
                time.sleep(0.02)
            else:
                raise RuntimeError("DSP capture deadline: " + repr(output))
            proc.terminate()  # SIGTERM is the daemon's graceful local stop.
            status = proc.wait(timeout=5)
            require(status == 0, repr(os.pread(log.fileno(), 65536, 0)))
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()


def main():
    binary, fixture = sys.argv[1:3]
    base = [binary, "--backend=null", "--session=" + fixture,
            "--no-listen", "--no-midi"]
    with tempfile.TemporaryDirectory() as root:
        output = Path(root) / "capture"
        args = ["--capture-dir=" + str(output), "--capture-frames=12000"]
        capture_run(base, args, 12512)
        info = json.loads((output / "capture.json").read_text())
        require(info["format"] == "grafite.diagnostic.capture"
                and info["version"] == 1
                and info["encoding"] == "float32-le"
                and info["layout"] == "frame-interleaved", info)
        require(info["sample_rate"] == 48000 and info["first_frame"] == 0
                and info["captured_frames"] == info["capacity_frames"] == 12000
                and info["processed_frames"] > 12000 and info["truncated"]
                and info["invalid_blocks"] == 0, info)
        require(info["buses"] == [{"id": "reference", "channels": 1},
                                  {"id": "processed", "channels": 1}], info)
        data = (output / "samples.f32le").read_bytes()
        require(len(data) == 12000 * 2 * 4, "capture size")
        energy = 0.0
        for n, (a, b) in enumerate(struct.iter_unpack("<ff", data)):
            expected = 0.25 * math.sin(2 * math.pi * 80 * n / 48000)
            require(math.isfinite(a) and math.isfinite(b)
                    and abs(a - expected) <= 1e-6 and abs(a - b) <= 1e-6,
                    (n, a, b, expected))
            energy += a * a
        require(abs(math.sqrt(energy / 12000) - 0.25 / math.sqrt(2)) < 1e-6,
                "reference RMS")
        # A graceful early stop publishes only the frames actually retained.
        partial = Path(root) / "partial"
        capture_run(base, ["--capture-dir=" + str(partial),
                           "--capture-frames=1000000"], 512)
        short = json.loads((partial / "capture.json").read_text())
        require(0 < short["captured_frames"] == short["processed_frames"]
                < short["capacity_frames"] and not short["truncated"]
                and short["invalid_blocks"] == 0, short)
        require((partial / "samples.f32le").stat().st_size
                == short["captured_frames"] * 8, "partial capture size")

        # A device-only mapping must not change logical null capture.
        host = Path(root) / "mapped.host.json"
        host.write_text(json.dumps({"format": "grafite.host", "version": 1,
                                    "backend": "null", "output_map": [0, 0]}))
        for invalid in (["--output-map=0,0"], ["--host=" + str(host)]):
            result = subprocess.run(base + invalid + ["--seconds=1"],
                                    capture_output=True, timeout=10)
            require(result.returncode != 0 and
                    b"Output map requires native playback" in result.stderr,
                    (invalid, result.returncode, result.stderr))

        # Native acquisition is opt-in and cannot silently fall back to null.
        native_host = Path(root) / "native-input.host.json"
        native_host.write_text(json.dumps({"format": "grafite.host",
                                           "version": 1, "audio_input": "external"}))
        for invalid in (["--audio-input=external"],
                        ["--host=" + str(native_host)]):
            result = subprocess.run(base + invalid + ["--seconds=1"],
                                    capture_output=True, timeout=10)
            require(result.returncode != 0 and
                    b"Audio input requires native playback" in result.stderr,
                    (invalid, result.returncode, result.stderr))
        for invalid in (["--audio-input=external", "--no-audio-input"],
                        ["--no-audio-input", "--audio-input=external"],
                        ["--audio-input=external", "--audio-input=external"],
                        ["--audio-input="]):
            result = subprocess.run(base + invalid + ["--seconds=1"],
                                    capture_output=True, timeout=10)
            require(result.returncode != 0, (invalid, result.stderr))
        override = subprocess.run(base + ["--host=" + str(native_host),
                                          "--no-audio-input", "--seconds=1"],
                                  capture_output=True, timeout=10)
        require(override.returncode == 0, override.stderr)

        # Input PCM configuration is separate from the logical binding;
        # neither option may silently activate capture on the null backend.
        native_host.write_text(json.dumps({"format": "grafite.host",
                                           "version": 1, "audio_input": "external",
                                           "input_pcm": "test-input"}))
        for invalid in (["--input-pcm=test-input"],
                        ["--no-audio-input", "--input-pcm=test-input"],
                        ["--input-pcm=test-input", "--no-audio-input"],
                        ["--input-pcm="]):
            result = subprocess.run(base + invalid + ["--seconds=1"],
                                    capture_output=True, timeout=10)
            require(result.returncode != 0, (invalid, result.stderr))
        override = subprocess.run(base + ["--no-audio-input",
                                          "--host=" + str(native_host),
                                          "--seconds=1"],
                                  capture_output=True, timeout=10)
        require(override.returncode == 0, override.stderr)

        # Exercise the actual compiled native CLI without reaching any PCM:
        # this fixture has no logical input bus, so a valid selection still
        # fails at the binding gate, before hardware construction.
        help_text = subprocess.check_output([binary, "--help"], text=True)
        for backend in ("coreaudio", "alsa"):
            if "|" + backend not in help_text:
                continue
            native = [binary, "--backend=" + backend, "--session=" + fixture,
                      "--no-listen", "--no-midi", "--seconds=1"]
            cases = [
                (["--audio-input=external"],
                 b"Native capture requires the explicitly named sole mono input bus"),
                (["--input-pcm=test-input"],
                 b"Input PCM requires enabled ALSA audio input"),
            ]
            if backend == "alsa":
                cases.extend([
                    (["--audio-input=external", "--input-pcm=test-input"],
                     b"Native capture requires the explicitly named sole mono input bus"),
                    (["--audio-input=external", "--input-pcm=null"],
                     b"ALSA null input is unpaced"),
                    (["--host=" + str(native_host)],
                     b"Native capture requires the explicitly named sole mono input bus"),
                ])
            else:
                cases.append((["--audio-input=external", "--input-pcm=test-input"],
                              b"Input PCM requires enabled ALSA audio input"))
            for flags, message in cases:
                result = subprocess.run(native + flags, capture_output=True, timeout=10)
                require(result.returncode != 0 and message in result.stderr,
                        (backend, flags, result.returncode, result.stderr))

        # No overwrite and incomplete or excessive CLI requests are rejected.
        for invalid in (args, args[:1], ["--capture-frames=12000"],
                        ["--capture-dir=" + str(Path(root) / "too_big"),
                         "--capture-frames=4194304"]):
            result = subprocess.run(base + invalid + ["--seconds=1"],
                                    capture_output=True, timeout=10)
            require(result.returncode != 0, ("unexpected success", invalid))
        require((output / "samples.f32le").read_bytes() == data, "overwrite")
        missing = Path(root) / "missing" / "capture"
        failure = subprocess.run(base + ["--seconds=1",
                                 "--capture-dir=" + str(missing),
                                 "--capture-frames=512"],
                                 capture_output=True, timeout=10)
        require(failure.returncode != 0 and not missing.exists(),
                "invalid export destination")
    print("Connected daemon capture PASS")


if __name__ == "__main__":
    main()
