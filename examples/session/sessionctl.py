"""Independent, standard-library client for grafited's local session API."""

import argparse
import http.client
import json
import math
import os
import re
import sys

from local_discovery import instances, public_info, select
from local_control import LocalSession, request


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
    args = parser.parse_args()
    if args.port is not None and not 1 <= args.port <= 65535:
        parser.error("port must be 1..65535")
    if args.instance is not None and not re.fullmatch(r"[0-9a-f]{32}", args.instance):
        parser.error("invalid instance ID")
    try:
        if args.command == "instances":
            print(json.dumps([public_info(i) for i in instances(args.service)], indent=2))
            return 0
        token = os.environ.get("GRAFITED_TOKEN")
        if token is not None:
            if not re.fullmatch(r"[A-Za-z0-9_-]{32,128}", token):
                parser.error("invalid GRAFITED_TOKEN")
            if args.instance is not None:
                parser.error("--instance requires automatic discovery")
            port = args.port if args.port is not None else 8765
        else:
            item = select(args.service, args.port, args.instance)
            port, token = item["port"], item["token"]
    except (OSError, ValueError, RuntimeError) as e:
        print("sessionctl: {}".format(e), file=sys.stderr)
        return 1
    try:
        if args.service == "grafite_synth":
            if args.command not in ("status", "shutdown"):
                parser.error("standalone supports status, instances and shutdown")
            method = "POST" if args.command == "shutdown" else "GET"
            result = request(port, token, method, "/v1/" + args.command)
        else:
            session = LocalSession(port, token)
            if args.command == "capabilities":
                result = session.capabilities
            elif args.command == "shutdown":
                result = session.shutdown()
            elif args.command in ("graphs", "buses", "queues", "modules", "parameters"):
                path = args.command
                if args.command in ("modules", "parameters"):
                    path = "graphs/{}/{}".format(args.graph, args.command)
                result = {"generation": session.generation, "pages": session.pages(path)}
            elif args.command in ("set", "midi", "mute", "unmute"):
                schedule = {"clock_epoch": session.capabilities["clock_epoch"], "frame": None}
                if args.command == "set":
                    command = {"type": "parameter", "graph": args.graph, "input": args.input,
                               "key": args.parameter, "value": args.value, "schedule": schedule}
                elif args.command == "midi":
                    if len(args.bytes) > 3:
                        parser.error("expected a MIDI short message of 1..3 bytes")
                    command = {"type": "midi", "queue": args.queue,
                               "bytes": args.bytes, "schedule": schedule}
                else:
                    command = {"type": "mute", "muted": args.command == "mute"}
                result = session.submit_once(command)
                if result["outcome"]["kind"] not in ("queued", "operation"):
                    print(json.dumps(result, indent=2))
                    return 1
            else:
                result = session.read(args.command)
        print(json.dumps(result, ensure_ascii=False, indent=2))
    except (OSError, ValueError, RuntimeError, http.client.HTTPException) as e:
        print("sessionctl: {}".format(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
