"""Independent, synchronous local control client (experimental API).

No DSP/session imports. One caller owns a Client and its CommandStream.
The client never reconnects or automatically repeats a mutation.
"""

from dataclasses import dataclass
import json
import math
import re
from typing import Optional, Tuple, Union

from ._transport import ClientError, ProtocolError, RemoteError, Transport, TransportError
from . import _reads
from ._discovery import select_record


MAX_U64 = _reads.MAX_U64


def _key(value):
    if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_.-]{0,127}", value):
        raise ValueError("invalid symbolic key")
    return value


def _u64(value):
    if type(value) is not int or not 0 <= value <= MAX_U64:
        raise ValueError("expected uint64")
    return str(value)


_decimal = _reads.decimal


def _exact(value, keys):
    if not isinstance(value, dict) or set(value) != set(keys):
        raise ProtocolError("unexpected response fields")


_integer = _reads.integer


def _encode(value):
    return json.dumps(value, allow_nan=False, separators=(",", ":")).encode("utf-8")


@dataclass(frozen=True)
class Schedule:
    clock_epoch: int
    frame: Optional[int] = None

    def wire(self):
        return {"clock_epoch": _u64(self.clock_epoch),
                "frame": None if self.frame is None else _u64(self.frame)}


@dataclass(frozen=True)
class Parameter:
    graph: str
    input: str
    key: str
    value: float
    schedule: Schedule

    def wire(self):
        if type(self.value) not in (int, float) or not math.isfinite(self.value):
            raise ValueError("expected finite parameter")
        return {"type": "parameter", "graph": _key(self.graph), "input": _key(self.input),
                "key": _key(self.key), "value": self.value, "schedule": self.schedule.wire()}


@dataclass(frozen=True)
class Midi:
    queue: str
    bytes: Tuple[int, ...]
    schedule: Schedule

    def wire(self):
        if not 1 <= len(self.bytes) <= 3 or any(
                type(b) is not int or not 0 <= b <= 255 for b in self.bytes):
            raise ValueError("expected 1..3 MIDI bytes")
        return {"type": "midi", "queue": _key(self.queue), "bytes": list(self.bytes),
                "schedule": self.schedule.wire()}


@dataclass(frozen=True)
class Mute:
    muted: bool

    def wire(self):
        if type(self.muted) is not bool:
            raise ValueError("expected bool")
        return {"type": "mute", "muted": self.muted}


@dataclass(frozen=True)
class Panic:
    graph: str
    module: str

    def wire(self):
        return {"type": "panic", "graph": _key(self.graph), "module": _key(self.module)}


@dataclass(frozen=True)
class Cancel:
    queue: str

    def wire(self):
        return {"type": "cancel", "queue": _key(self.queue)}


Command = Union[Parameter, Midi, Mute, Panic, Cancel]


@dataclass(frozen=True)
class Queued:
    clock_epoch: int
    scheduled_frame: int
    adjustment_frames: int


@dataclass(frozen=True)
class Operation:
    request_id: int


@dataclass(frozen=True)
class Rejected:
    error: str


@dataclass(frozen=True)
class Indeterminate:
    error: str


@dataclass(frozen=True)
class Receipt:
    generation: str
    stream_id: int
    sequence: int
    replayed: bool
    outcome: Union[Queued, Operation, Rejected, Indeterminate]


def _receipt(status, data, generation, stream_id, sequence):
    _exact(data, ("generation", "stream_id", "sequence", "replayed", "outcome"))
    if (data["generation"] != generation or _decimal(data["stream_id"]) != stream_id
            or _decimal(data["sequence"]) != sequence or type(data["replayed"]) is not bool):
        raise ProtocolError("receipt identity mismatch")
    o = data["outcome"]
    if not isinstance(o, dict):
        raise ProtocolError("invalid outcome")
    kind = o.get("kind")
    if kind == "queued" and status == 202:
        _exact(o, ("kind", "clock_epoch", "scheduled_frame", "adjustment_frames"))
        result = Queued(*(_decimal(o[k]) for k in
                          ("clock_epoch", "scheduled_frame", "adjustment_frames")))
    elif kind == "operation" and status == 202:
        _exact(o, ("kind", "request_id"))
        result = Operation(_decimal(o["request_id"]))
    elif kind in ("rejected", "indeterminate") and status == 200:
        _exact(o, ("kind", "error"))
        code = o["error"]
        if (not isinstance(code, str) or not re.fullmatch(r"[a-z][a-z0-9_]{0,127}", code)
                or (kind == "indeterminate") != (code == "admission_indeterminate")):
            raise ProtocolError("invalid outcome error")
        result = Rejected(code) if kind == "rejected" else Indeterminate(code)
    else:
        raise ProtocolError("invalid outcome/status combination")
    return Receipt(generation, stream_id, sequence, data["replayed"], result)


class UncertainSubmission(ClientError):
    """A command is pending; only exact retry on the same stream is allowed."""


class Client:
    """Explicit local endpoint. Constructing negotiates once and pins generation."""

    def __init__(self, port, token, timeout=3.0):
        self._transport = Transport(port, token, timeout)
        status, caps = self._transport.request("GET", "/v2/capabilities")
        if status != 200:
            raise ProtocolError("unsupported control contract")
        self._capabilities = _reads.capabilities(caps)

    @classmethod
    def connect_local(cls, port=None, instance=None, timeout=3.0):
        record = select_record("grafited", port, instance)
        return cls(record["port"], record["token"], timeout)

    @property
    def generation(self):
        return self._capabilities.generation

    @property
    def clock_epoch(self):
        return self._capabilities.clock_epoch

    @property
    def capabilities(self):
        """Immutable original negotiation observation."""
        return self._capabilities

    def arrival(self):
        return Schedule(self.clock_epoch)

    def at_frame(self, frame):
        _u64(frame)
        return Schedule(self.clock_epoch, frame)

    def _envelope(self, **fields):
        return _encode(dict(protocol_version="1.0", generation=self.generation, **fields))

    def _read(self, path, offset=None, limit=None):
        path = "/v2/" + path + "?generation=" + self.generation
        if offset is not None:
            path += "&offset=" + _u64(offset)
        if limit is not None:
            if type(limit) is not int or not 1 <= limit <= 64:
                raise ValueError("invalid page limit")
            path += "&limit=" + str(limit)
        status, data = self._transport.request("GET", path)
        if status != 200 or data.get("generation") != self.generation:
            raise ProtocolError("read identity mismatch")
        return data

    def status(self):
        return _reads.status(self._read("status"))

    def session(self):
        return _reads.session(self._read("session"))

    def panic_state(self, graph, module):
        return _reads.emergency(self._read(
            "graphs/{}/modules/{}/panic".format(_key(graph), _key(module))))

    def cancel_state(self, queue):
        return _reads.emergency(self._read("queues/{}/cancel".format(_key(queue))))

    def _pages(self, path, maximum, limit, decoder, parameters=False):
        if type(limit) is not int or not 1 <= limit <= 64:
            raise ValueError("invalid page limit")
        offset, total = 0, None
        while True:
            page = self._read(path, offset, limit)
            count = _integer(page.get("total"), 0, maximum)
            if total is None:
                total = count
            items = page.get("items")
            if (count != total or _integer(page.get("offset"), 0, maximum) != offset
                    or not isinstance(items, list) or len(items) > limit
                    or not all(isinstance(item, dict) for item in items)
                    or offset + len(items) > total or "next_offset" not in page):
                raise ProtocolError("invalid page")
            nxt = page["next_offset"]
            if nxt is None:
                if offset + len(items) != total:
                    raise ProtocolError("incomplete enumeration")
            elif (type(nxt) is not int or not items or nxt != offset + len(items)
                  or nxt >= total):
                raise ProtocolError("invalid next offset")
            decoded = tuple(decoder(item) for item in items)
            args = (self.generation, offset, total, decoded, nxt)
            if parameters:
                yield _reads.ParameterPage(*args, _decimal(page.get("applied_sequence")),
                                           _reads.optional(_decimal)(
                                               _reads.field(page, "applied_frame_end")))
            else:
                yield _reads.Page(*args)
            if nxt is None:
                return
            offset = nxt

    def graphs(self, limit=16):
        return self._pages("graphs", 32, limit, _reads.graph)

    def buses(self, limit=16):
        return self._pages("buses", 64, limit, _reads.bus)

    def queues(self, limit=16):
        return self._pages("queues", 128, limit, _reads.queue)

    def modules(self, graph, limit=16):
        return self._pages("graphs/{}/modules".format(_key(graph)), 256, limit, _reads.module)

    def parameters(self, graph, limit=16):
        return self._pages("graphs/{}/parameters".format(_key(graph)), 2048, limit,
                           _reads.scalar, parameters=True)

    def open_stream(self):
        status, data = self._transport.request("POST", "/v2/streams/open", self._envelope())
        _exact(data, ("generation", "stream_id", "next_sequence"))
        sid = _decimal(data["stream_id"])
        if status != 200 or data["generation"] != self.generation or not sid or data["next_sequence"] != "1":
            raise ProtocolError("invalid stream registration")
        return CommandStream(self, sid)

    def shutdown(self):
        status, data = self._transport.request("POST", "/v2/shutdown", self._envelope())
        if status != 202 or data != {"stopping": True} or data["stopping"] is not True:
            raise ProtocolError("invalid shutdown response")


class CommandStream:
    """One outstanding immutable wire request; explicit retry only.

    On an uncertain result no new sequence or close is allowed. A lost
    retry window or indeterminate receipt faults the stream. Abandonment
    is local, letting the server ledger expire, never a graph mutation.
    """

    def __init__(self, client, stream_id):
        self._client = client
        self._id = stream_id
        self._next = 1
        self._pending = None
        self._faulted = False
        self._closed = False

    def __copy__(self):
        raise TypeError("CommandStream cannot be copied")

    def __deepcopy__(self, memo):
        raise TypeError("CommandStream cannot be copied")

    @property
    def stream_id(self):
        return self._id

    @property
    def pending(self):
        return self._pending is not None

    @property
    def faulted(self):
        return self._faulted

    def submit(self, command: Command):
        if self._closed or self._faulted or self.pending:
            raise ClientError("stream cannot accept a new command")
        if not isinstance(command, (Parameter, Midi, Mute, Panic, Cancel)):
            raise TypeError("expected typed command")
        body = self._client._envelope(stream_id=_u64(self._id),
                                      sequence=_u64(self._next), command=command.wire())
        self._pending = body
        return self._send(False)

    def retry(self):
        if self._closed or self._faulted or not self.pending:
            raise ClientError("no retryable pending command")
        return self._send(True)

    def _send(self, retry):
        try:
            status, data = self._client._transport.request(
                "POST", "/v2/commands", self._pending)
            receipt = _receipt(status, data, self._client.generation, self._id, self._next)
            # Verify the successful receipt against the retained command,
            # not the caller's possibly changed mutable input.
            command = json.loads(self._pending)["command"]
            timed = command["type"] in ("parameter", "midi")
            outcome = receipt.outcome
            if (not retry and receipt.replayed) or (
                    isinstance(outcome, Queued) and not timed) or (
                    isinstance(outcome, Operation) and timed):
                raise ProtocolError("receipt contradicts command")
            if isinstance(outcome, Queued):
                schedule = command["schedule"]
                if (outcome.clock_epoch != int(schedule["clock_epoch"]) or
                        (schedule["frame"] is not None and
                         (outcome.scheduled_frame != int(schedule["frame"]) or
                          outcome.adjustment_frames != 0))):
                    raise ProtocolError("receipt contradicts schedule")
        except RemoteError as exc:
            # Even an explicit rejection on retry cannot prove that
            # the original attempt did not consume the sequence.
            if retry or (exc.status, exc.code) not in (
                    (400, "malformed_command"), (400, "invalid_sequence"),
                    (409, "unsupported_protocol_version")):
                self._faulted = True
            else:
                self._pending = None
            raise
        except (TransportError, ProtocolError) as exc:
            raise UncertainSubmission("no trustworthy receipt; exact retry only") from exc
        self._pending = None
        self._next += 1
        if isinstance(receipt.outcome, Indeterminate) or self._next > MAX_U64:
            self._faulted = True
        return receipt

    def close(self):
        if self._closed:
            return
        if self.pending:
            raise ClientError("pending outcome; retry or abandon explicitly")
        # No implicit retry if close itself is uncertain.
        self._closed = True
        status, data = self._client._transport.request(
            "POST", "/v2/streams/close", self._client._envelope(stream_id=_u64(self._id)))
        if status != 200 or data != {"closed": True} or data["closed"] is not True:
            raise ProtocolError("invalid close response")

    def abandon(self):
        self._closed = True
        self._pending = None
