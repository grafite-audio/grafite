"""Optional, private subprocess owner for the standalone panel.

Only a child launched by this object can be terminated. No service lookup
is ever used to select a process to stop.
"""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time

from grafite_client import Client, discover
from controller import GRAPH, controls_for, target_for

VOICE_COUNTS = (1, 2, 4, 8, 16)
HERE = Path(__file__).resolve().parent


class ManagedDaemon:
    def __init__(self, binary, backend, midi_index=None, pcm=None):
        self.binary = Path(binary).resolve()
        if not self.binary.is_file() or not os.access(self.binary, os.X_OK):
            raise ValueError("Managed grafited executable not found")
        self.backend = backend
        self.midi_index = midi_index
        self.pcm = pcm
        self.directory = tempfile.TemporaryDirectory(prefix="grafite-panel-")
        self.previous_runtime = os.environ.get("GRAFITE_RUNTIME_DIR")
        os.environ["GRAFITE_RUNTIME_DIR"] = self.directory.name
        self.process = None
        self._lock = threading.Lock()
        self._closed = False

    def _spawn(self, voices, values, cancelled):
        if self._closed or cancelled():
            raise RuntimeError("Managed start cancelled")
        if self.process is not None or voices not in VOICE_COUNTS:
            raise ValueError("Invalid managed launch")
        mode = "mono" if voices == 1 else "poly"
        name = "subtractive" if mode == "mono" else "subtractive_poly"
        doc = json.loads((HERE / (name + ".session.json")).read_text())
        if mode == "mono":
            master = next(m for m in doc["graphs"][0]["modules"]
                          if m["id"] == "master")
            master["config"]["initial_gain"] = 0
        else:
            poly = doc["composites"][0]["polyphony"]
            poly["voices"] = voices
            poly["master_gain"] = 0
            doc["label"] = f"{voices}-voice subtractive instrument"
        # Prepare all scalar targets before processing, with zero master
        # until the host mute has been acknowledged.
        initial = []
        for spec in controls_for(mode):
            inp, key = target_for(spec, mode)
            initial.append(dict(graph=GRAPH, input=inp, parameter=key,
                                value=spec.encode(0 if spec.name == "master.gain"
                                                  else values[spec.name])))
        doc["parameter_state"] = initial
        root = Path(self.directory.name)
        session = root / "managed.session.json"
        session.write_text(json.dumps(doc), encoding="utf-8")
        args = [str(self.binary), "--listen=0", "--backend=" + self.backend,
                "--session=" + str(session)]
        if self.backend != "null":
            args += ["--output-map=0,0", "--output-protection=on"]
        if self.midi_index is None:
            args.append("--no-midi")
        else:
            args.append(f"--merge-midi-source=keyboard:{self.midi_index}")
        if self.pcm:
            args.append("--pcm=" + self.pcm)
        env = os.environ.copy()
        env.pop("GRAFITED_TOKEN", None)
        with (root / "daemon.log").open("wb") as log:
            self.process = subprocess.Popen(args, env=env, stdout=log,
                                            stderr=subprocess.STDOUT,
                                            stdin=subprocess.DEVNULL,
                                            start_new_session=True)
        return self.process

    def start(self, voices, values, cancelled):
        with self._lock:
            process = self._spawn(voices, values, cancelled)
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            if cancelled():
                raise RuntimeError("Managed start cancelled")
            if process.poll() is not None:
                raise RuntimeError(f"Managed grafited exited ({process.returncode})")
            matches = [r for r in discover() if r.pid == process.pid]
            if len(matches) == 1:
                return Client.connect_local(instance=matches[0].instance)
            time.sleep(0.05)
        raise RuntimeError("Managed grafited discovery timed out")

    def stop(self):
        with self._lock:
            self._stop_locked()

    def _stop_locked(self):
        process = self.process
        if process is not None:
            if process.poll() is None:
                try:
                    process.terminate()
                except ProcessLookupError:
                    pass
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    try:
                        process.kill()
                    except ProcessLookupError:
                        pass
                    try:
                        process.wait(timeout=3)
                    except subprocess.TimeoutExpired as exc:
                        raise RuntimeError("Owned grafited did not exit") from exc
            self.process = None

    def close(self):
        with self._lock:
            self._closed = True
            self._stop_locked()
            if self.previous_runtime is None:
                os.environ.pop("GRAFITE_RUNTIME_DIR", None)
            else:
                os.environ["GRAFITE_RUNTIME_DIR"] = self.previous_runtime
            self.directory.cleanup()
