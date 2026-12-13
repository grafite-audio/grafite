"""Independent, standard-library client for grafited's local session API."""

import argparse
import http.client
import json
import math
import os
import re
import sys

from .client import (
    Cancel, Client, Indeterminate, Midi, Mute, Operation, Panic, Parameter,
    Queued, Rejected,
)
from ._discovery import discover, public_info, records, select_record
from ._reads import wire
from ._transport import decode


def standalone_request(port, token, command):
    # Independent legacy standalone contract, not part of generic SDK.
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
    try:
        connection.request("POST" if command == "shutdown" else "GET",
                           "/v1/" + command,
                           headers={"Authorization": "Bearer " + token})
        response = connection.getresponse()
        raw = response.read(65537)
        if len(raw) > 65536:
            raise RuntimeError("standalone response exceeds budget")
        data = decode(raw)
        if not 200 <= response.status < 300:
            raise RuntimeError("standalone HTTP {}".format(response.status))
        return data
    finally:
        connection.close()


def receipt_wire(receipt):
    outcome = receipt.outcome
    if isinstance(outcome, Queued):
        value = {"kind": "queued", "clock_epoch": str(outcome.clock_epoch),
                 "scheduled_frame": str(outcome.scheduled_frame),
                 "adjustment_frames": str(outcome.adjustment_frames)}
    elif isinstance(outcome, Operation):
        value = {"kind": "operation", "request_id": str(outcome.request_id)}
    elif isinstance(outcome, (Rejected, Indeterminate)):
        value = {"kind": "rejected" if isinstance(outcome, Rejected) else "indeterminate",
                 "error": outcome.error}
    else:
        raise RuntimeError("unknown receipt type")
    return {"generation": receipt.generation, "stream_id": str(receipt.stream_id),
            "sequence": str(receipt.sequence), "replayed": receipt.replayed,
            "outcome": value}


def submit_once(client, command):
    stream = client.open_stream()
    try:
        receipt = stream.submit(command)
    except BaseException:
        stream.abandon()
        raise
    # A failed close must not conceal a trustworthy receipt.
    try:
        stream.close()
    except (OSError, ValueError, RuntimeError):
        stream.abandon()
    return receipt


def key(value):
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_.-]{0,127}", value):
        raise argparse.ArgumentTypeError("invalid symbolic key")
    return value


def byte(value):
    n = int(value)
    if not 0 <= n <= 255:
        raise argparse.ArgumentTypeError("expected a decimal byte (0..255)")
    return n


def real(value):
    x = float(value)
    if not math.isfinite(x):
        raise argparse.ArgumentTypeError("expected finite parameter value")
    return x


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int)
    parser.add_argument("--instance")
    parser.add_argument("--service", choices=("grafited", "grafite_synth"),
                        default="grafited")
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("status", "session", "graphs", "queues", "buses", "capabilities", "shutdown",
                 "instances", "mute", "unmute"):
        sub.add_parser(name)
    modules = sub.add_parser("modules")
    modules.add_argument("graph", type=key)
    params = sub.add_parser("parameters")
    params.add_argument("graph", type=key)
    update = sub.add_parser("set")
    update.add_argument("graph", type=key)
    update.add_argument("input", type=key)
    update.add_argument("parameter", type=key)
    update.add_argument("value", type=real)
    midi = sub.add_parser("midi")
    midi.add_argument("queue", type=key)
    midi.add_argument("bytes", type=byte, nargs="+")
    for name in ("panic", "panic-state"):
        p = sub.add_parser(name)
        p.add_argument("graph", type=key)
        p.add_argument("module", type=key)
    for name in ("cancel", "cancel-state"):
        p = sub.add_parser(name)
        p.add_argument("queue", type=key)
    args = parser.parse_args()
    if args.port is not None and not 1 <= args.port <= 65535:
        parser.error("port must be 1..65535")
    if args.instance is not None and not re.fullmatch(r"[0-9a-f]{32}", args.instance):
        parser.error("invalid instance ID")
    try:
        if args.command == "instances":
            if args.service == "grafited":
                result = [dict(service="grafited", instance=i.instance, pid=i.pid, port=i.port)
                          for i in discover()]
            else:
                result = [public_info(i) for i in records(args.service)]
            print(json.dumps(result, indent=2))
            return 0
        token = os.environ.get("GRAFITED_TOKEN")
        if token is not None:
            if not re.fullmatch(r"[A-Za-z0-9_-]{32,128}", token):
                parser.error("invalid GRAFITED_TOKEN")
            if args.instance is not None:
                parser.error("--instance requires automatic discovery")
            port = args.port if args.port is not None else 8765
        if args.service == "grafite_synth":
            if args.command not in ("status", "shutdown"):
                parser.error("standalone supports status, instances and shutdown")
            if token is None:
                item = select_record(args.service, args.port, args.instance)
                port, token = item["port"], item["token"]
            result = standalone_request(port, token, args.command)
        else:
            session = (Client(port, token) if token is not None else
                       Client.connect_local(args.port, args.instance))
            if args.command == "capabilities":
                result = wire(session.capabilities)
            elif args.command == "shutdown":
                session.shutdown()
                result = {"stopping": True}
            elif args.command in ("graphs", "buses", "queues", "modules", "parameters"):
                method = getattr(session, args.command)
                pages = method(args.graph) if args.command in ("modules", "parameters") else method()
                result = {"generation": session.generation, "pages": [wire(p) for p in pages]}
            elif args.command in ("set", "midi", "mute", "unmute", "panic", "cancel"):
                schedule = session.arrival()
                if args.command == "set":
                    command = Parameter(args.graph, args.input, args.parameter,
                                        args.value, schedule)
                elif args.command == "midi":
                    if len(args.bytes) > 3:
                        parser.error("expected a MIDI short message of 1..3 bytes")
                    command = Midi(args.queue, tuple(args.bytes), schedule)
                elif args.command == "panic":
                    command = Panic(args.graph, args.module)
                elif args.command == "cancel":
                    command = Cancel(args.queue)
                else:
                    command = Mute(args.command == "mute")
                receipt = submit_once(session, command)
                result = receipt_wire(receipt)
                if not isinstance(receipt.outcome, (Queued, Operation)):
                    print(json.dumps(result, indent=2))
                    return 1
            elif args.command == "panic-state":
                result = wire(session.panic_state(args.graph, args.module))
            elif args.command == "cancel-state":
                result = wire(session.cancel_state(args.queue))
            else:
                result = wire(getattr(session, args.command)())
        print(json.dumps(result, ensure_ascii=False, indent=2))
    except (OSError, ValueError, RuntimeError, http.client.HTTPException) as e:
        print("sessionctl: {}".format(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
