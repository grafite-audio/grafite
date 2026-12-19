"""Typed read DTOs and private wire decoders for protocol 1.0."""

from dataclasses import dataclass, fields
import math
import re
from typing import Generic, Optional, Tuple, TypeVar

from ._transport import ProtocolError

MAX_U64 = 2**64 - 1
T = TypeVar("T")


def decimal(value):
    if (not isinstance(value, str) or not re.fullmatch(r"0|[1-9][0-9]{0,19}", value)
            or int(value) > MAX_U64):
        raise ProtocolError("invalid uint64")
    return int(value)


def integer(value, minimum, maximum):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ProtocolError("invalid bounded integer")
    return value


def text(value):
    if not isinstance(value, str):
        raise ProtocolError("invalid string")
    return value


def key(value):
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_.-]{0,127}", text(value)):
        raise ProtocolError("invalid symbolic key")
    return value


def flag(value):
    if type(value) is not bool:
        raise ProtocolError("invalid boolean")
    return value


def real(value):
    if type(value) not in (int, float):
        raise ProtocolError("invalid real")
    try:
        x = float(value)
    except OverflowError as exc:
        raise ProtocolError("invalid real") from exc
    if not math.isfinite(x):
        raise ProtocolError("invalid real")
    return x


def obj(value):
    if not isinstance(value, dict):
        raise ProtocolError("invalid object")
    return value


def field(o, name):
    if name not in o:
        raise ProtocolError("missing response field")
    return o[name]


def optional(decode):
    return lambda v: None if v is None else decode(v)


def bounded(maximum, minimum=0):
    return lambda v: integer(v, minimum, maximum)


def choice(*values):
    def decode(v):
        if text(v) not in values:
            raise ProtocolError("unknown enumeration value")
        return v
    return decode


def array(decode, maximum):
    def parse(value):
        if not isinstance(value, list) or len(value) > maximum:
            raise ProtocolError("invalid array")
        return tuple(decode(v) for v in value)
    return parse


def metadata(o, name):
    v = field(o, name)
    omitted = flag(field(o, name + "_omitted"))
    if omitted != (v is None):
        raise ProtocolError("invalid metadata omission")
    if v is not None and len(text(v).encode("utf-8")) > 1024:
        raise ProtocolError("metadata exceeds byte budget")
    return v


@dataclass(frozen=True)
class Capabilities:
    generation: str
    clock_epoch: int
    lead_frames: int
    horizon_frames: int
    max_block: int
    sample_rate: float
    clock_anchor_frame: Optional[int]
    active_streams: int
    retained_outcomes: int
    max_key_bytes: int
    idle_timeout_ns: int
    max_body_bytes: int
    max_response_body_bytes: int
    default_page_size: int
    max_page_size: int
    metadata_bytes: int
    command_types: Tuple[str, ...]
    scheduling: Tuple[str, ...]
    state_polling: bool
    sequenced_retry: bool
    graceful_shutdown: bool


@dataclass(frozen=True)
class MuteState:
    request_id: int
    completed_id: int
    requested_muted: bool
    completed_muted: bool
    pending: bool


@dataclass(frozen=True)
class HttpDiagnostics:
    accept_errors: int
    resource_backoffs: int
    configure_errors: int
    idle_evictions: int
    header_timeouts: int
    response_timeouts: int


@dataclass(frozen=True)
class Status:
    generation: str
    backend: str
    sample_rate: float
    max_block: int
    clock_epoch: int
    graph_count: int
    clock_anchor_frame: Optional[int]
    host_mute: MuteState
    http: HttpDiagnostics


@dataclass(frozen=True)
class SessionIdentity:
    generation: str
    id: str
    label: Optional[str]
    schema_version: int


@dataclass(frozen=True)
class Graph:
    id: str
    label: Optional[str]


@dataclass(frozen=True)
class Bus:
    id: str
    graph: str
    port: str
    direction: str
    channels: int


@dataclass(frozen=True)
class Module:
    id: str
    panic_supported: bool


@dataclass(frozen=True)
class Queue:
    id: str
    graph: str
    input: str
    kind: str
    source: str
    capacity: int
    midi: bool
    parameter: bool
    midi_writable: bool
    cancel_supported: bool
    native_indices: Tuple[int, ...]


@dataclass(frozen=True)
class ParameterChoice:
    value: int
    key: str


@dataclass(frozen=True)
class Scalar:
    input: str
    key: str
    label: Optional[str]
    unit: Optional[str]
    minimum: float
    maximum: float
    default_value: float
    requested: float
    applied: Optional[float]
    writable: bool
    choices: Tuple[ParameterChoice, ...] = ()


@dataclass(frozen=True)
class Page(Generic[T]):
    generation: str
    offset: int
    total: int
    items: Tuple[T, ...]
    next_offset: Optional[int]


@dataclass(frozen=True)
class ParameterPage(Page[Scalar]):
    applied_sequence: int
    applied_frame_end: Optional[int]


@dataclass(frozen=True)
class EmergencyState:
    generation: str
    request_id: int
    completed_id: int
    batches: int
    discarded_events: int
    pending: bool


def _record(cls, value, **decoders):
    o = obj(value)
    return cls(**{name: decode(field(o, name)) for name, decode in decoders.items()})


def capabilities(value):
    o = obj(value)
    g = text(field(o, "generation"))
    if (not re.fullmatch(r"[0-9a-f]{32}", g) or
            field(o, "protocol_version") != "1.0" or
            integer(field(o, "http_api_version"), 2, 2) != 2):
        raise ProtocolError("unsupported control contract")
    retry = obj(field(o, "retry"))
    merged = dict(o)
    for name in ("active_streams", "retained_outcomes", "max_key_bytes", "idle_timeout_ns"):
        merged[name] = field(retry, name)
    c = _record(Capabilities, merged, generation=text, clock_epoch=decimal,
                lead_frames=decimal, horizon_frames=decimal, max_block=decimal,
                sample_rate=real, clock_anchor_frame=optional(decimal),
                active_streams=bounded(32, 1), retained_outcomes=bounded(64, 1),
                max_key_bytes=bounded(128, 128), idle_timeout_ns=decimal,
                max_body_bytes=bounded(8192, 8192),
                max_response_body_bytes=bounded(61440, 61440),
                default_page_size=bounded(16, 16), max_page_size=bounded(64, 64),
                metadata_bytes=bounded(1024, 1024), command_types=array(text, 64),
                scheduling=array(text, 64), state_polling=flag, sequenced_retry=flag,
                graceful_shutdown=flag)
    if (not c.clock_epoch or not c.max_block or c.sample_rate <= 0 or
            c.lead_frames > c.horizon_frames or not c.state_polling or
            not c.sequenced_retry or not c.graceful_shutdown or
            c.command_types != ("parameter", "midi", "mute", "panic", "cancel") or
            c.scheduling != ("arrival", "absolute_frame")):
        raise ProtocolError("unsupported capabilities")
    return c


def mute(value):
    return _record(MuteState, value, request_id=decimal, completed_id=decimal,
                   requested_muted=flag, completed_muted=flag, pending=flag)


def diagnostics(value):
    return _record(HttpDiagnostics, value, **{f.name: decimal for f in fields(HttpDiagnostics)})


def status(value):
    o = obj(value)
    if flag(field(o, "running")) is not True or field(o, "mode") != "session":
        raise ProtocolError("invalid service status")
    return _record(Status, o, generation=text, backend=text, sample_rate=real,
                   max_block=decimal, clock_epoch=decimal, graph_count=bounded(32),
                   clock_anchor_frame=optional(decimal), host_mute=mute, http=diagnostics)


def session(value):
    o = obj(value)
    return SessionIdentity(text(field(o, "generation")), key(field(o, "id")),
                           metadata(o, "label"), integer(field(o, "schema_version"), 0, MAX_U64))


def graph(o):
    return Graph(key(field(o, "id")), metadata(o, "label"))


def bus(o):
    return _record(Bus, o, id=key, graph=key, port=key, direction=choice("input", "output"),
                   channels=bounded(32, 1))


def module(o):
    return _record(Module, o, id=key, panic_supported=flag)


def queue(o):
    return _record(Queue, o, id=key, graph=key, input=key,
                   kind=choice("raw_midi", "parameter", "mixed", "unclassified"),
                   source=choice("service", "none", "native_midi", "merged"),
                   capacity=bounded(16384, 1), midi=flag, parameter=flag, midi_writable=flag,
                   cancel_supported=flag, native_indices=array(bounded(2**32-1), 16384))


def parameter_choice(o):
    o = obj(o)
    if set(o) != {"value", "key"}:
        raise ProtocolError("invalid parameter choice")
    name = key(field(o, "key"))
    if len(name) > 64:
        raise ProtocolError("invalid parameter choice key")
    return ParameterChoice(integer(field(o, "value"), -(2**31), 2**31 - 1), name)


def scalar(o):
    choices = array(parameter_choice, 32)(o["choices"]) if "choices" in o else ()
    result = Scalar(key(field(o, "input")), key(field(o, "key")),
                    metadata(o, "label"), metadata(o, "unit"),
                    real(field(o, "minimum")), real(field(o, "maximum")),
                    real(field(o, "default")), real(field(o, "requested")),
                    optional(real)(field(o, "applied")), flag(field(o, "writable")),
                    choices)
    if "choices" in o:
        values = tuple(c.value for c in choices)
        if (len(choices) < 2 or any(a >= b for a, b in zip(values, values[1:]))
                or len({c.key for c in choices}) != len(choices)
                or result.minimum != values[0] or result.maximum != values[-1]
                or result.default_value not in values or result.requested not in values
                or (result.applied is not None and result.applied not in values)):
            raise ProtocolError("invalid discrete parameter descriptor")
    return result


def emergency(o):
    return _record(EmergencyState, o, generation=text, request_id=decimal,
                   completed_id=decimal, batches=decimal, discarded_events=decimal, pending=flag)


# A private presentation codec for the existing JSON CLI, not a second
# protocol client. All validation happens in the SDK before presentation.
_COUNTERS = {
    "clock_epoch", "lead_frames", "horizon_frames", "max_block", "clock_anchor_frame",
    "idle_timeout_ns", "request_id", "completed_id", "accept_errors", "resource_backoffs",
    "configure_errors", "idle_evictions", "header_timeouts", "response_timeouts",
    "applied_sequence", "applied_frame_end", "batches", "discarded_events",
}


def wire(value):
    if isinstance(value, tuple):
        return [wire(v) for v in value]
    if not hasattr(value, "__dataclass_fields__"):
        return value
    result = {}
    for f in fields(value):
        v = getattr(value, f.name)
        name = f.name
        if name in _COUNTERS:
            result[name] = None if v is None else str(v)
        elif isinstance(value, Scalar) and name == "choices" and not v:
            continue
        elif name in ("label", "unit"):
            result[name] = v
            result[name + "_omitted"] = v is None
        else:
            result["default" if name == "default_value" else name] = wire(v)
    if isinstance(value, Capabilities):
        result.update(protocol_version="1.0", http_api_version=2)
        result["retry"] = {name: result.pop(name) for name in
                           ("active_streams", "retained_outcomes", "max_key_bytes", "idle_timeout_ns")}
    if isinstance(value, Status):
        result.update(running=True, mode="session")
    return result
