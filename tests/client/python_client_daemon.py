"""Run a copied source SDK against a real null-backend daemon."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def wait_until(predicate):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.02)
    raise RuntimeError("SDK integration timeout")


def main():
    binary, fixture = sys.argv[1:3]
    package = Path(__file__).resolve().parents[2] / "python/grafite_client"
    with tempfile.TemporaryDirectory() as root:
        # Only the SDK package is copied; no DSP, session or application files
        # are imported by the consumer.
        if len(sys.argv) == 4:
            # Exercise the actual relocated installation, not a source fallback.
            package_root = Path(sys.argv[3]).resolve()
        else:
            package_root = Path(root).resolve()
            shutil.copytree(package, package_root / "grafite_client",
                            ignore=shutil.ignore_patterns("__pycache__"))
        sys.path.insert(0, str(package_root))
        import grafite_client
        require(Path(grafite_client.__file__).resolve().parent ==
                package_root / "grafite_client", "wrong SDK import origin")
        from grafite_client import (
            Cancel, Client, Midi, Mute, Operation, Panic, Parameter, Queued, Rejected, discover,
        )
        env = dict(os.environ, GRAFITE_RUNTIME_DIR=str(Path(root) / 'runtime'))
        env.pop('GRAFITED_TOKEN', None)
        with tempfile.TemporaryFile() as log:
            proc = subprocess.Popen(
                [binary, "--backend=null", "--session=" + fixture, "--listen=0"],
                env=env,
                stdout=log, stderr=subprocess.STDOUT)
            try:
                def port():
                    require(proc.poll() is None, "daemon exited")
                    match = re.search(rb"grafited http=127\.0\.0\.1:(\d+)",
                                      os.pread(log.fileno(), 65536, 0))
                    return int(match.group(1)) if match else None

                actual_port = wait_until(port)
                # SDK discovery uses this process's environment, not the child env.
                os.environ['GRAFITE_RUNTIME_DIR'] = env['GRAFITE_RUNTIME_DIR']
                instances = discover()
                require(len(instances) == 1 and instances[0].pid == proc.pid and
                        instances[0].port == actual_port and not hasattr(instances[0], 'token'),
                        'SDK discovery')
                c = Client.connect_local(port=actual_port, instance=instances[0].instance)
                require(c.session().id == "poly_voice", "session identity")
                require([g.id for page in c.graphs(limit=1) for g in page.items]
                        == ["voice"], "graph discovery")
                require(any(q.id == "keyboard" for page in c.queues(limit=1)
                            for q in page.items), "queue discovery")
                require(any(b.channels == 2 for page in c.buses(limit=1)
                            for b in page.items), "bus descriptors")
                require(any(m.id == "synth" and m.panic_supported
                            for page in c.modules("voice") for m in page.items),
                        "module descriptors")
                stream = c.open_stream()
                other = c.open_stream()
                require(stream.stream_id != other.stream_id, "stream identity")
                rejected = stream.submit(Parameter("voice", "parameters", "master_gain",
                                                   5, c.arrival()))
                require(rejected.outcome == Rejected("parameter_out_of_range"), "domain rejection")
                gain = stream.submit(Parameter("voice", "parameters", "master_gain",
                                               0.125, c.arrival()))
                require(gain.sequence == 2 and isinstance(gain.outcome, Queued), "gain admission")
                def applied():
                    for page in c.parameters("voice", limit=1):
                        for p in page.items:
                            if p.key == "master_gain":
                                return p.requested == 0.125 and p.applied == 0.125
                    return False
                wait_until(applied)
                mute = other.submit(Mute(True))
                require(isinstance(mute.outcome, Operation), "mute admission")
                wait_until(lambda: c.status().host_mute.completed_id ==
                           mute.outcome.request_id)
                now = c.status().clock_anchor_frame
                future = now + 72000
                note = stream.submit(Midi("keyboard", (144, 69, 100), c.at_frame(future)))
                require(isinstance(note.outcome, Queued) and note.outcome.scheduled_frame == future,
                        "explicit MIDI timing")
                cancel = stream.submit(Cancel("keyboard"))
                require(isinstance(cancel.outcome, Operation), "cancel admission")
                wait_until(lambda: c.cancel_state("keyboard").completed_id ==
                           cancel.outcome.request_id)
                panic = stream.submit(Panic("voice", "synth"))
                require(isinstance(panic.outcome, Operation), "panic admission")
                wait_until(lambda: c.panic_state("voice", "synth").completed_id ==
                           panic.outcome.request_id)
                stream.close()
                other.close()
                require(c.status().host_mute.completed_muted, "close changed runtime")
                c.shutdown()
                require(proc.wait(timeout=5) == 0, "daemon failed")
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
    print("Independent Python SDK PASS")


if __name__ == "__main__":
    main()
