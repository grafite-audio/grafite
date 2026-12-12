# GRAFITE session format

The current experimental format is UTF-8 JSON, with explicit versioning. It is
intended for editable configuration, not audio samples, transient DSP
state, device indices or credentials. Use the conventional extension
.json (for example lead.session.json). See
[the gain example](../examples/session/gain.session.json).

## Schema 1

A document contains format (exactly "grafite.session"), schema_version
(integer 1), identity, processing and graphs. Optional root arrays are
audio_connections, audio_inputs, audio_outputs and event_inputs.
Object members may be reordered. Array order is preserved and may
affect execution construction or logical bus order. The serializer
sorts object keys and omits empty optional members; output is stable
for the same definition. Readable (two-space indentation) is the
default; compact mode changes whitespace only.

An identity contains id (required) and label (optional, defaults empty).
IDs are case-sensitive machine keys of 1–128 ASCII characters, starting
with a letter or underscore, followed by letters, digits, underscores,
hyphens or dots. Labels are editable UTF-8 text.

Processing contains sample_rate (number), max_block_size (unsigned
integer) and max_events_per_port (unsigned integer).

Each graph contains identity and optional arrays:

| Field | Element |
| --- | --- |
| modules | identity, type, contract_version, optional config |
| audio_inputs, audio_outputs | identity, channels |
| event_inputs, event_outputs | identity |
| audio_connections, event_connections | source and destination module endpoints |
| audio_input_connections, event_input_connections | source boundary ID, destination module endpoint |
| audio_output_connections, event_output_connections | source module endpoint, destination boundary ID |
| parameters | input boundary ID, destination event input endpoint, parameter key |
| parameter_buses | input boundary ID, destination event input endpoint |

A module endpoint has module and port fields, both symbolic IDs.
A root boundary endpoint has graph and port fields. Intergraph audio
connections have source and destination boundary endpoints. Root audio
bindings have identity and endpoint. Event queues have identity, input
(boundary endpoint) and capacity (unsigned integer).

Configuration options are ordinary JSON numbers or strings, keyed by
the registered constructor option name. For instance:

```json
{
  "channels": 2,
  "initial_gain": 0.5,
  "smoothing_seconds": 0.02
}
```

No type tags are required. The preferred registry-aware reader uses
the registered ModuleDescriptor to resolve the expected C++ type.
Integer options accept decimal/exponent notation only if the original
decimal value is mathematically integral and fits signed int64.
Integer-spelled tokens supplied for real options must fit signed int64
and be exactly representable as binary64; decimal/exponent spellings
use ordinary finite double conversion. Strings are never interpreted
as numbers; booleans, null, arrays and objects are not constructor
values. JSON tools limited to binary64 need lossless integer handling
outside ±(2^53−1). Unknown modules, options and invalid enum choices
reject in registry-aware decoding; module contract versions and
semantic constructor constraints still require SessionBuilder.

The registry-independent reader infers int64 from integer spellings
and double from decimal/exponent spellings, and accepts strings.
The writer always emits a decimal point or exponent for double
constructor values, including integral-valued doubles and negative
zero. Finite doubles use classic-locale max_digits10 precision.
Round trips without a registry preserve variant types. Omitted options
remain omitted and resolve to contract defaults at build time.
Incompatible changes to defaults require a new module contract.
Schema 1 stores positive integer major versions only (N means N.0).
A nonzero minor cannot be serialized until the coordinated schema
migration; writing it is rejected rather than silently truncated.
The direct C++ ModuleRegistry/SessionBuilder API retains exact type
checking. Schema version 1 is an unreleased prototype; the earlier experimental
tagged representation is not read.

## API and validation

```cpp
#include <grafite/session/session_file.hpp>

// All calls occur during setup/control, not audio processing.
auto definition = grafite::session::load_session("gain.session.json", registry);
auto built = builder.build(definition); // existing SessionBuilder
grafite::session::save_session("copy.session.json", definition);
```

The memory API is serialize_session(definition, JsonStyle) and
deserialize_session(text, registry) (preferred for user-edited files)
or deserialize_session(text) (lexical types); file helpers use
std::filesystem::path and offer the same two loading modes.
The parser rejects unknown and duplicate members, unsupported versions,
incorrect types, missing required fields, invalid UTF-8, invalid number
syntax and excess resource limits. Format errors have byte position
(for syntax) or field/index context (for schema); file errors include
the path. No migration is implemented in schema 1. Future supported
migrations must be explicit, not best-effort interpretation.

Parsing alone does not guarantee a buildable graph. SessionBuilder
checks identities, registered module contracts, symbolic references,
configuration types and graph/domain routing. The application must
establish resource budgets before building untrusted configurations:
JSON limits do not constrain arbitrary factory allocations or
processing configuration sizes. Files are limited to 8 MiB, decoded
strings to 1 MiB, depth to 48 (root at zero), values to 250000 and
number tokens to 128 bytes.

File saves serialize first, stage a complete file in a unique sibling
directory, then close and rename over the target. No in-place truncation
of an existing file. Only regular files, not symlinks, are supported.
This is not a crash-durable transaction: no fsync, old metadata
preservation or concurrent writer arbitration. Use trusted directories
and local filesystems. Credentials and external audio assets remain
outside the session file.

## Initial parameter state and presets

The optional session root array parameter_state contains sparse initial
targets. For example:

```json
"parameter_state": [
  {"graph": "processor", "input": "parameters", "parameter": "gain", "value": 0.75}
]
```

Values use the parameter descriptor's physical unit, not normalized
sliders. Each address must be unique, exposed and have a bound event
queue. The builder checks ranges and queue/port capacity and submits
initialization events at frame zero to a fresh host. Omitted values
use constructor defaults. These are configuration targets, not
persisted queued events or transient signal state.

Presets are independent JSON documents with format grafite.preset,
schema_version 1, identity and a nonempty parameters array. Each
element has input, parameter, module, port, type, contract_version,
unit and value. For example:

```json
{
  "format": "grafite.preset",
  "schema_version": 1,
  "identity": {"id": "quiet", "label": "Quiet"},
  "parameters": [
    {
      "input": "parameters", "parameter": "gain",
      "module": "gain", "port": "parameters",
      "type": "grafite.gain", "contract_version": 1,
      "unit": "ratio", "value": 0.25
    }
  ]
}
```

The graph is selected by the caller when recalling. Receiver identity,
type, version, port, unit and target range must match; omitted entries
are unchanged. Use load_preset/save_preset (preset_file.hpp) or
serialize_preset/deserialize_preset (preset_json.hpp). with_preset
returns a validated session definition copy; build it for recall.
capture_applied_state and capture_applied_preset require quiescence;
make_preset can use an explicitly supplied coherent controller or
published target snapshot. Pending events and smoothing internals are
not saved. Generic live preset recall remains future work; the daemon can save
quiescent applied targets. See [the preset example](../examples/session/quiet.preset.json).

## Session-local composite types

The optional top-level `composites` array declares reusable types with
`type`, `contract_version` and a complete symbolic `graph` definition.
The graph boundary IDs are the module's public port keys; its explicit
parameter exposures are the public parameter schema. A normal module
instance references the type and contract version with empty config.
Fixed child options belong to the template, not the instance. Templates
may reference other templates in any declaration order. Types must be
unique and must not shadow provider types. Cycles, wrong versions and
nonempty composite options reject. Each instantiation owns a fresh child
graph. Schema version 1 remains an additive prototype format.
The registry-aware reader uses private descriptor-only placeholders for
local types and does not invoke factories. SessionBuilder validates and
owns an augmented setup registry without changing the provider catalog.
The existing compiler validates all child templates including unused ones. Applied
target inspection follows a single direct schema-compatible receiver;
ambiguous fan-out or unsupported inspection returns no target.

## Declarative polyphonic templates

A local composite type can declare a `polyphony` object alongside its
`graph`. This selects PolyphonicVoiceNode rather than CompositeNode.
Schema 1 implicitly selects the named voice interface
`grafite.voice.midi1` version `1.0`. The setup-side reference is explicit;
other interface types/versions cannot be written in schema 1. An explicit
`voice_interface` JSON member is reserved for the next schema, not
accepted by the strict schema-1 reader.
The graph describes ONE voice; its six mono audio input IDs must be
`frequency`, `gate`, `velocity`, `wheel`, `bend`, `sustain` (unused
controls need not be connected). Outputs must be `audio` (configured
channel count) and mono `complete`, both connected. No event outputs.
Each event input must expose at least one parameter through the existing
single-direct-receiver rules. Public voice parameter keys must be unique
across buses and cannot collide with `master_gain`. Public numeric IDs
are allocated at build time (master gain ID 1, then bus declaration order
and sorted parameter keys); child IDs remain receiver-local.

The object contains all of these typed fields:

```json
{
  "voices": 8, "reserve": 2, "channels": 2, "channel": 0,
  "master_gain": 0.1, "bend_range": 2.0,
  "smoothing_seconds": 0.0, "mix": "capacity",
  "steal_seconds": 0.002, "overlap_seconds": 0.01
}
```

The MIDI channel is zero-based; mix is capacity, root_capacity or unity.
The outer module contract exposes event inputs midi and parameters and
one audio output audio. Voice topology and parameter replay capacity
are checked with the session processing spec, including RT reset. The
existing voice allocator, stealing, overlap and mixing remain authoritative.
The expansion budget multiplies the recursively expanded child cost by
voices + reserve before creating factories. No plugin ABI, declarative CC mapping or generic Panic semantics are implied.
Native/merged source binding is local startup policy, not session schema.

See [polyphonic.session.json](../examples/session/polyphonic.session.json)
for a complete runnable stereo instrument with eight voices and two
reserve slots. Run grafited --backend=null --seconds=1 --session=<path>
for a silent startup smoke check, or use the existing generic HTTP MIDI
and parameter endpoints to play notes. No native device is required.

## Explicit event input capabilities

No new schema fields are required. The configured receiver advertises
MIDI support through its node contract; parameter descriptors and
existing parameters/parameter_buses exposures declare public scalar
control. A graph input with no receivers, or with any receiver lacking
MIDI capability, is not a public MIDI ingress. A parameter receiver
without a public exposure is not a public parameter control. Composite
boundaries propagate the same rule recursively. Queue declarations bind
to resolved boundary capabilities; names, including midi, are not
capability declarations. Existing mono/poly session files are unchanged.

See [session architecture](architecture/session.md) for lifecycle and
[daemon guide](GRAFITED_SESSION.md) for runtime binding/control.
