"""Loopback-only browser application for the subtractive instrument.

The HTTP adapter is private to this example, not a grafited API.
One worker owns the public SDK and every synchronous daemon operation.
"""
import argparse
from collections import deque
from copy import deepcopy
from dataclasses import asdict
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
from pathlib import Path
import re
import secrets
import sys
import threading
import time

from grafite_client import Client, Indeterminate, Operation, Queued, Rejected, discover
from controller import CONTROLS, InstrumentController
import patches

SPECS = {spec.name: spec for spec in CONTROLS}
MAX_PENDING = 128
SCALAR_LIMIT = 64
LEASE_SECONDS = 8.0
POLL_SECONDS = 0.25
MAX_REQUEST_BYTES = 16384
ASSETS = Path(__file__).with_name("panel_web")
LOGO = Path(__file__).resolve().parents[3] / "logo/grafite-logo.svg"


class PanelWorker:
    """Bounded single-owner SDK adapter; no daemon I/O on the UI thread."""

    def __init__(self, *, discover_fn=discover, connect_fn=Client.connect_local):
        self._discover = discover_fn
        self._connect = connect_fn
        self._condition = threading.Condition()
        self._commands = deque()
        self._mode = "disconnected"
        self._instances = []
        self._pages = []
        self._generation = None
        self._playback = None
        self._notice = ""
        self._receipt = None
        self._completed = 0
        self._patch = None
        self._held = set()
        self._stop = False
        self._disconnect = False
        self._thread = threading.Thread(target=self._run, name="panel-sdk",
                                        daemon=True)
        self._thread.start()

    def snapshot(self):
        with self._condition:
            return deepcopy(dict(mode=self._mode, instances=self._instances,
                                 pages=self._pages, generation=self._generation,
                                 playback=self._playback, notice=self._notice,
                                 receipt=self._receipt, completed=self._completed,
                                 patch=self._patch,
                                 pending=len(self._commands)))

    def submit(self, action, *args):
        """Admission to application queue, NOT admission by the daemon."""
        with self._condition:
            if self._stop or self._disconnect:
                raise ValueError("Disconnect in progress")
            if action == "discover":
                if self._mode not in ("disconnected", "fault"):
                    raise ValueError("Disconnect before discovery")
                if args:
                    raise ValueError("Discovery takes no arguments")
                self._mode = "discovering"
                self._instances = []
                self._notice = ""
            elif action == "connect":
                if self._mode not in ("disconnected", "fault"):
                    raise ValueError("Disconnect before connecting")
                if len(args) != 1 or not any(
                        item["instance"] == args[0] for item in self._instances):
                    raise ValueError("Select an explicitly discovered instance")
                self._mode = "connecting"
                self._notice = ""
                self._receipt = None
                self._patch = None
                self._pages = []
                self._generation = None
                self._playback = None
            elif action in ("factory", "recall", "capture"):
                if self._mode != "connected" or self._commands:
                    raise ValueError("Wait for pending panel commands before patch operation")
                if len(args) != 2 or args[0] != self._generation:
                    raise ValueError("Patch operation requires the connected generation")
                if action == "factory":
                    patch = patches.factory(args[1])
                elif action == "recall":
                    patch = patches.parse(args[1])
                else:
                    if not patches.label_ok(args[1]):
                        raise ValueError("Invalid patch label")
                    patch = args[1]
                # Admit the entire validated intent as one application
                # barrier. Daemon submissions are still individual.
                self._patch = dict(status="pending", admitted=0, total=55,
                                   generation=self._generation)
                self._mode = "patching"
                self._commands.append(("capture" if action == "capture" else "recall",
                                       self._generation, patch))
                self._condition.notify()
                return
            else:
                if self._mode != "connected":
                    raise ValueError("Not connected or patch operation in progress")
                self._validate(action, args)
                if action not in ("set", "mute") and not self._playback["midi_writable"]:
                    raise ValueError("Service MIDI unavailable")
                if action == "mute" and not self._playback["mute_supported"]:
                    raise ValueError("Host mute unavailable")
                # Only coalesce adjacent, unsubmitted writes to the same
                # control. Never move a scalar across a MIDI edge or barrier.
                if (action == "set" and self._commands
                        and self._commands[-1][:2] == ("set", args[0])):
                    self._commands[-1] = (action, *args)
                    return
                limit = SCALAR_LIMIT if action == "set" else MAX_PENDING
                if len(self._commands) >= limit:
                    raise ValueError("Application queue full; command not admitted")
            self._commands.append((action, *args))
            self._condition.notify()

    @staticmethod
    def _validate(action, args):
        if action == "set":
            if len(args) != 2 or not isinstance(args[0], str) or args[0] not in SPECS:
                raise ValueError("Unknown control")
            SPECS[args[0]].encode(args[1])
            return
        if action in ("sustain", "mute"):
            if len(args) == 1 and type(args[0]) is bool:
                return
        elif action in ("note_on", "note_off", "bend", "modulation_wheel"):
            maximum = 16383 if action == "bend" else 127
            if len(args) == 1 and type(args[0]) is int and 0 <= args[0] <= maximum:
                return
        elif action in ("kill", "all_notes_off") and not args:
            return
        raise ValueError("Invalid panel command")

    def disconnect(self):
        """Discard unsubmitted intent, release admitted panel notes on worker."""
        with self._condition:
            if self._patch and self._patch["status"] == "pending":
                self._patch = {**self._patch, "status": "cancelled"}
            self._commands.clear()
            self._disconnect = True
            self._mode = "disconnecting"
            self._condition.notify()

    def close(self, timeout=15):
        with self._condition:
            if self._patch and self._patch["status"] == "pending":
                self._patch = {**self._patch, "status": "cancelled"}
            self._commands.clear()
            self._disconnect = True
            self._mode = "disconnecting"
            self._stop = True
            self._condition.notify()
        self._thread.join(timeout)
        return not self._thread.is_alive()

    def _update(self, **fields):
        with self._condition:
            for name, value in fields.items():
                setattr(self, "_" + name, value)

    def _observe(self, controller):
        pages = controller.state()
        playback = controller.playback_status()
        playback["mute_supported"] = controller.mute_supported
        self._update(pages=pages, playback=playback)

    def _release(self, controller):
        if controller is None:
            return
        # These notes share the instrument's keyboard; this is best-effort
        # cleanup of our own admitted note numbers, not scoped cancellation.
        try:
            for note in sorted(self._held):
                if not isinstance(controller.note_off(note).outcome, Queued):
                    raise RuntimeError("Panel note release not admitted")
        finally:
            self._held.clear()
            if not controller.close():
                raise RuntimeError("Stream release not established")

    def _fault(self, controller, error, phase):
        # A transport/indeterminate failure is not retried. Never send
        # compensating mutations into a potentially uncertain stream.
        unresolved = bool(self._held)
        self._held.clear()
        if controller is not None:
            try:
                unresolved = not controller.close() or unresolved
            except (RuntimeError, ValueError, OSError):
                unresolved = True
        with self._condition:
            self._commands.clear()
            self._mode = "fault"
            if self._patch and self._patch["status"] in ("running", "pending"):
                self._patch = {**self._patch, "status": "indeterminate"}
            self._notice = phase + ": " + str(error) + (
                "; note/stream state may be unresolved" if unresolved
                else "; no automatic reconnect or replay")
            self._playback = None
            self._pages = []
            print("Panel fault: " + self._notice, file=sys.stderr, flush=True)

    def _patch_operation(self, controller, command):
        action, generation, data = command
        report = dict(status="running", admitted=0, total=55,
                      generation=generation)
        self._update(patch=report)
        # No implicit shared note, mute or sustain action. A user must
        # release virtual and physical keys before recalling a patch.
        if self._held and action == "recall":
            report = {**report, "status": "rejected",
                      "error": "Release panel-held keys before recall"}
        elif action == "capture":
            try:
                page = controller.state(limit=64)
                patch = patches.capture(data, page, generation)
                report = {**report, "status": "captured", "data": patch,
                          "frame": page[0]["applied_frame_end"]}
            except ValueError as exc:
                report = {**report, "status": "rejected", "error": str(exc)}
        else:
            report = {**report, "label": data["label"]}
            # If recall fails, an admitted prefix is never undone.
            # Master is last, so raising volume is not an implicit
            # preparatory action. No claim of atomic application.
            ordered = [s for s in CONTROLS if s.name != "master.gain"] + [SPECS["master.gain"]]
            for spec in ordered:
                with self._condition:
                    if self._disconnect:
                        report = {**report, "status": "cancelled"}
                        break
                report = {**report, "current": spec.name}
                self._update(patch=report)
                receipt = controller.set(spec.name, data["controls"][spec.name])
                outcome = receipt.outcome
                if isinstance(outcome, Indeterminate):
                    raise RuntimeError("Indeterminate patch submission: " + outcome.error)
                if isinstance(outcome, Rejected):
                    report = {**report, "status": "rejected", "error": outcome.error}
                    break
                if not isinstance(outcome, Queued):
                    raise RuntimeError("Unexpected patch receipt")
                report = {**report, "admitted": report["admitted"] + 1}
                self._update(patch=report, completed=self._completed + 1,
                             receipt=dict(action="recall", sequence=receipt.sequence,
                                          outcome="Queued", details=asdict(outcome)))
            else:
                report = {**report, "status": "admitted"}
        with self._condition:
            self._patch = report
            if not self._disconnect:
                self._mode = "connected"

    def _dispatch(self, controller, command):
        action, *args = command
        if action in ("capture", "recall"):
            self._patch_operation(controller, command)
            return
        # Suppress duplicate note edges only for this panel's own note set.
        if action == "note_on" and args[0] in self._held:
            return
        if action == "note_off" and args[0] not in self._held:
            return
        receipt = getattr(controller, action)(*args)
        outcome = receipt.outcome
        if isinstance(outcome, Indeterminate):
            raise RuntimeError("Indeterminate daemon submission: " + outcome.error)
        if isinstance(outcome, Rejected):
            # A rejected release must not be silently treated as a release.
            if action == "note_off":
                raise RuntimeError("Daemon rejected note release: " + outcome.error)
            self._update(notice="Daemon rejected " + action + ": " + outcome.error)
        elif isinstance(outcome, (Queued, Operation)):
            if action == "note_on":
                self._held.add(args[0])
            elif action == "note_off":
                self._held.discard(args[0])
            elif action in ("kill", "all_notes_off"):
                self._held.clear()
        else:
            raise RuntimeError("Unexpected daemon receipt")
        self._update(receipt=dict(action=action, sequence=receipt.sequence,
                                  outcome=type(outcome).__name__,
                                  details=asdict(outcome)),
                     completed=self._completed + 1)

    def _run(self):
        controller = None
        next_poll = time.monotonic()
        while True:
            with self._condition:
                while not self._disconnect and not self._commands:
                    delay = (max(0, next_poll - time.monotonic())
                             if controller is not None else None)
                    if delay == 0:
                        break
                    self._condition.wait(delay)
                disconnect = self._disconnect
                if disconnect:
                    self._commands.clear()
                    command = None
                elif controller is not None and time.monotonic() >= next_poll:
                    command = None
                else:
                    command = self._commands.popleft() if self._commands else None
            phase = "disconnect" if disconnect else (command[0] if command else "state observation")
            try:
                if disconnect:
                    try:
                        self._release(controller)
                    finally:
                        controller = None
                    with self._condition:
                        self._disconnect = False
                        self._mode = "disconnected"
                        self._pages = []
                        self._playback = None
                        self._generation = None
                        if self._stop:
                            return
                elif command is None:
                    if controller is not None:
                        self._observe(controller)
                        next_poll = time.monotonic() + POLL_SECONDS
                elif command[0] == "discover":
                    self._update(instances=[asdict(item) for item in self._discover()],
                                 mode="disconnected")
                elif command[0] == "connect":
                    client = self._connect(instance=command[1])
                    controller = InstrumentController(client)
                    self._observe(controller)
                    self._update(generation=client.generation, mode="connected")
                    next_poll = time.monotonic() + POLL_SECONDS
                else:
                    self._dispatch(controller, command)
            except (RuntimeError, ValueError, OSError) as exc:
                self._fault(controller, exc, phase)
                controller = None
                with self._condition:
                    self._disconnect = False
                    if self._stop:
                        return


class PanelServer(HTTPServer):
    """Single bounded-request loop, one browser lease, separate SDK owner."""

    def __init__(self, worker, port=0):
        self.worker = worker
        self.token = secrets.token_hex(32)
        self.owner = None
        self.deadline = 0.0
        super().__init__(("127.0.0.1", port), PanelHandler)
        self.timeout = 0.2
        self.origin = f"http://127.0.0.1:{self.server_port}"

    def get_request(self):
        connection, address = super().get_request()
        connection.settimeout(2.0)
        return connection, address

    def expire(self):
        if self.owner is not None and time.monotonic() >= self.deadline:
            self.owner = None
            print("Panel lease expired; disconnecting application", file=sys.stderr, flush=True)
            self.worker.disconnect()

    def action(self, request):
        self.expire()
        if (not isinstance(request, dict)
                or set(request) != {"tab", "action", "args"}
                or not isinstance(request["tab"], str)
                or not re.fullmatch(r"[a-f0-9]{32}", request["tab"])
                or not isinstance(request["action"], str)
                or not isinstance(request["args"], list)):
            raise ValueError("Invalid request")
        tab, action, args = request["tab"], request["action"], request["args"]
        if action == "attach":
            if args or (self.owner is not None and self.owner != tab):
                raise ValueError("Panel already attached in another tab")
            self.owner = tab
        elif self.owner != tab:
            raise ValueError("Panel lease expired; attach explicitly")
        self.deadline = time.monotonic() + LEASE_SECONDS
        if action == "detach" and not args:
            self.owner = None
            self.worker.disconnect()
        elif action == "disconnect" and not args:
            self.worker.disconnect()
        elif action in ("attach", "snapshot") and not args:
            pass
        else:
            self.worker.submit(action, *args)
        return dict(state=self.worker.snapshot(),
                    controls=[asdict(spec) for spec in CONTROLS]
                    if action == "attach" else None,
                    factories=patches.catalog() if action == "attach" else None,
                    defaults=patches.factory("default")["controls"]
                    if action == "attach" else None)


class PanelHandler(BaseHTTPRequestHandler):
    server_version = "GrafitePanel"
    sys_version = ""

    def log_message(self, _format, *args):
        pass  # Never log browser capability or request data.

    def _host_ok(self):
        return self.headers.get_all("Host") == [
            f"127.0.0.1:{self.server.server_port}"]

    def _reply(self, status, content, media):
        self.send_response(status)
        self.send_header("Content-Type", media)
        self.send_header("Content-Length", str(len(content)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("X-Frame-Options", "DENY")
        self.send_header("Content-Security-Policy",
                         "default-src 'none'; script-src 'self'; style-src 'self'; "
                         "connect-src 'self'; img-src 'self'; frame-ancestors 'none'; base-uri 'none'; "
                         "form-action 'none'")
        self.end_headers()
        self.wfile.write(content)

    def do_GET(self):
        assets = {"/": ("index.html", "text/html; charset=utf-8"),
                  "/panel.js": ("panel.js", "text/javascript; charset=utf-8"),
                  "/panel.css": ("panel.css", "text/css; charset=utf-8"),
                  "/grafite-logo.svg": (LOGO, "image/svg+xml")}
        if not self._host_ok() or self.path not in assets:
            self._reply(404, b"Not found", "text/plain")
            return
        name, media = assets[self.path]
        self._reply(200, (ASSETS / name).read_bytes(), media)

    def _json(self, status, data):
        self._reply(status, json.dumps(data, allow_nan=False).encode(),
                    "application/json")

    def do_POST(self):
        token = self.headers.get_all("X-Grafite-Panel")
        if (not self._host_ok() or self.path != "/api"
                or self.headers.get_all("Origin") != [self.server.origin]
                or token is None or len(token) != 1 or not token[0].isascii()
                or not secrets.compare_digest(token[0], self.server.token)):
            self._json(403, {"error": "Panel access denied"})
            return
        lengths = self.headers.get_all("Content-Length")
        if (self.headers.get("Transfer-Encoding") is not None
                or self.headers.get_all("Content-Type") != ["application/json"]
                or lengths is None or len(lengths) != 1
                or not re.fullmatch(r"[0-9]{1,5}", lengths[0])
                or not 1 <= int(lengths[0]) <= MAX_REQUEST_BYTES):
            self._json(400, {"error": "Invalid request body"})
            return
        try:
            def bad_constant(_):
                raise ValueError("Nonfinite JSON")
            request = json.loads(self.rfile.read(int(lengths[0])),
                                 parse_constant=bad_constant)
            data = self.server.action(request)
        except (ValueError, RecursionError, UnicodeError) as exc:
            self._json(400, {"error": str(exc)})
        else:
            self._json(200, data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=0,
                        help="application HTTP port (default: ephemeral)")
    args = parser.parse_args()
    worker = PanelWorker()
    try:
        with PanelServer(worker, args.port) as server:
            print(f"Open {server.origin}/#{server.token}", flush=True)
            print("Ctrl-C stops the panel, not grafited.", flush=True)
            while True:
                server.handle_request()
                server.expire()
    except KeyboardInterrupt:
        pass
    finally:
        closed = worker.close()
    if not closed:
        print("Panel SDK shutdown not established; note state may be unresolved.")
        return 1
    state = worker.snapshot()
    if state["notice"]:
        print(state["notice"])
    return 1 if state["mode"] == "fault" else 0


if __name__ == "__main__":
    raise SystemExit(main())
