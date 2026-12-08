"""Independent, standard-library client for grafited's local session API."""

import argparse
import http.client
import json
import math
import os
import re
import sys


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


def request(port, token, method, path):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
    try:
        conn.request(method, "/v1/" + path,
                     headers={"Authorization": "Bearer " + token})
        response = conn.getresponse()
        body = json.loads(response.read(65537))
        if not 200 <= response.status < 300:
            raise RuntimeError("HTTP {}: {}".format(response.status, body))
        return body
    finally:
        conn.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8765)
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("status", "session", "graphs", "queues", "shutdown"):
        sub.add_parser(name)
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
    if not 1 <= args.port <= 65535:
        parser.error("port must be 1..65535")
    token = os.environ.get("GRAFITED_TOKEN", "")
    if not re.fullmatch(r"[A-Za-z0-9_-]{32,128}", token):
        parser.error("set GRAFITED_TOKEN in the environment")
    method, path = "GET", args.command
    if args.command == "parameters":
        path = "graphs/{}/parameters".format(args.graph)
    elif args.command == "set":
        method = "POST"
        # Scientific notation may contain '+'; the narrow protocol
        # accepts raw numeric arguments rather than percent encoding.
        path = "graphs/{}/parameters/{}/{}?value={}".format(
            args.graph, args.input, args.parameter, repr(args.value))
    elif args.command == "midi":
        if len(args.bytes) > 3:
            parser.error("expected a MIDI short message of 1..3 bytes")
        method = "POST"
        path = "queues/{}/midi?bytes={}".format(
            args.queue, ",".join(str(x) for x in args.bytes))
    elif args.command == "shutdown":
        method = "POST"
    try:
        print(json.dumps(request(args.port, token, method, path),
                         ensure_ascii=False, indent=2))
    except (OSError, ValueError, RuntimeError, http.client.HTTPException) as e:
        print("sessionctl: {}".format(e), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
