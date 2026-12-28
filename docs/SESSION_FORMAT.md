# GRAFITE session format

The current experimental format is UTF-8 JSON, with explicit versioning. It is
intended for editable configuration, not audio samples, transient DSP
state, device indices or credentials. Use the conventional extension
.json (for example lead.session.json). See
[the gain example](../examples/session/gain.session.json).

## Schema 2

A document contains format (exactly "grafite.session"), schema_version
(integer 2), id, optional label, processing and graphs. Optional root arrays are
audio_connections, delayed_audio_connections, audio_inputs, audio_outputs
and event_inputs (also composites and parameter_state, described below).
Object members may be reordered. Array order is preserved and may
affect execution construction or logical bus order. The serializer
sorts object keys and omits empty optional members; output is stable
for the same definition. Readable (two-space indentation) is the
default; compact mode changes whitespace only.

An identity is represented by flat id (required) and label (optional,
defaults empty) fields of its containing object; there is no identity wrapper.
IDs are case-sensitive machine keys of 1–128 ASCII characters, starting
with a letter or underscore, followed by letters, digits, underscores,
hyphens or dots. Labels are editable UTF-8 text.

Processing contains sample_rate (number), max_block_size (unsigned
integer) and max_events_per_port (unsigned integer).

Each graph contains id, optional label and optional arrays:

| Field | Element |
| --- | --- |
| modules | id, optional label, type, contract_version, optional config |
| audio_inputs, audio_outputs | id, optional label, channels |
| event_inputs, event_outputs | id, optional label |
| audio_connections, event_connections | source and destination module endpoints |
| audio_input_connections, event_input_connections | source boundary ID, destination module endpoint |
| audio_output_connections, event_output_connections | source module endpoint, destination boundary ID |
| parameters | input boundary ID, destination event input endpoint, parameter key |
| parameter_buses | input boundary ID, destination event input endpoint |

A module endpoint is the string "module:port"; a root boundary endpoint
is "graph:port". Each component must be a valid symbolic ID, with exactly
one colon. A graph-local unqualified boundary remains an ordinary ID.
Intergraph audio connections have source and destination boundary
endpoints. Root audio bindings have id, optional label and endpoint.
Event queues have id, optional label, input (boundary endpoint) and
capacity (unsigned integer). The link category determines port direction
and kind; a string is not an expression or a path language.

### Delayed domain audio connections

The optional root array delayed_audio_connections declares explicitly
delayed transfers between existing graph boundary ports. For example:

```json
"delayed_audio_connections": [
  {"source": "producer:out", "destination": "consumer:in", "delay_frames": 1024}
]
```

All three fields are required; delay_frames is an unsigned integer JSON
token in frames (not milliseconds, decimal fractions, exponent notation
or a string). The normal structural reader checks types, fields and
endpoint syntax. SessionBuilder build validates directed audio ports,
equal nonzero channel counts, and a positive delay no smaller than
processing.max_block_size. Same-graph delayed links are allowed;
instantaneous graph and domain edges still have to be acyclic.
Duplicate source/destination pairs, including across instantaneous and
delayed arrays, reject; a routed input cannot also be bound as a logical
external input. The domain limits delayed links to 256 and their total
history plus scratch storage to 1,048,576 samples (4 MiB), with
overflow-safe validation at setup. See the [runtime contract](architecture/runtime.md).

The delay is fixed on the prepared timeline regardless of the actual
block partition. There is no implicit gain, limiter, stability guarantee
or latency compensation. The file stores only the link declaration, not
history or cursor state. The optional empty array is omitted on canonical
serialization. This additive extension to experimental schema 2 preserves
existing schema-2 files and canonical encodings that omit it; older strict
readers reject documents using the new field rather than silently dropping
a route. Schema-1 migration does not accept or synthesize this field.
Presets and module contracts are unchanged.

### Module connections and configuration

For example, a module-to-module audio connection is:

```json
{"source": "osc:audio", "destination": "amp:audio"}
```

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
Contract versions are strings "major.minor", each a decimal uint32
without signs, whitespace or leading zeroes, with major > 0. For
example "1.10" differs from "1.1". The schema number remains an
integer. The direct C++ ModuleRegistry/SessionBuilder API retains
exact type checking. Schema 2 is the current experimental canonical
format; schema 1 and earlier prototypes are rejected by the normal
reader. Use the explicit schema-1 migration tool described below.

## API and validation

```cpp
#include <grafite/session/session_file.hpp>

// All calls occur during setup/control, not audio processing.
auto definition = grafite::session::load_session("gain.session.json", registry);
auto built = builder.build(definition); // existing SessionBuilder
grafite::session::save_session("copy.session.json", definition);
```

Link the CMake target grafite::session
for JSON, file helpers and migration; it depends on grafite::core.
The memory API is serialize_session(definition, JsonStyle) and
deserialize_session(text, registry) (preferred for user-edited files)
or deserialize_session(text) (lexical types); file helpers use
std::filesystem::path and offer the same two loading modes.
The parser rejects unknown and duplicate members, unsupported versions,
incorrect types, missing required fields, invalid UTF-8, invalid number
syntax and excess resource limits. Format errors have byte position
(for syntax) or field/index context (for schema); file errors include
the path. Schema migration must be explicit, not best-effort
interpretation. The current reader accepts schema 2 only.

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

## Explicit migration from schema 1

Build the standalone command-line tool (GRAFITE_BUILD_TOOLS=ON by
default for a standalone build):

```sh
cmake --build build-release --target grafite_session_migrate
./build-release/grafite_session_migrate old.session.json new.session.json
./build-release/grafite_session_migrate --builtins old.preset.json new.preset.json
```

Only schema-1 grafite.session and grafite.preset documents are accepted.
The converter flattens identities, qualifies endpoints and preset
receivers, converts positive integer contract versions N to "N.0",
and inserts the explicit MIDI1 1.0 voice interface in polyphonic
templates. It does not upgrade the semantic contract or materialize
defaults. The original source is never edited. A complete staged output
is published under a new name via a hard link; existing destinations
(including the source) are rejected. This requires a trusted local
filesystem supporting hard links; no fallback to destructive overwrite,
no power-loss durability guarantee. The CLI is a build-tree tool, not
yet an installed command.

The optional --builtins flag validates constructor options against the
built-in registry (including session-local composite descriptors).
Without it the converter uses registry-independent lexical option
validation; provider-specific decimal integer spellings may require
the descriptor-aware C++ overload. External modules can be migrated
using their actual registry with migrate_schema1(text, registry, style).
Both memory overloads are in grafite/session/schema_migration.hpp.

All original numeric tokens are preserved in the converted tree,
including decimal spellings that represent exact int64 values only when
interpreted using a descriptor. The output is structurally validated
using the current strict codec but is not reserialized from decoded
numeric variants. Object keys are sorted; optional empty fields and
numeric spelling need not match the canonical serializer byte-for-byte.
Normal build-time semantic validation remains required. Neither
unknown fields, hybrid schemas nor older tagged prototypes are
silently repaired.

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
schema_version 2, id, optional label and a nonempty parameters array.
Each element has input, parameter, receiver ("module:port"), type,
contract_version, unit and value. For example:

```json
{
  "format": "grafite.preset",
  "schema_version": 2,
  "id": "quiet", "label": "Quiet",
  "parameters": [
    {
      "input": "parameters", "parameter": "gain",
      "receiver": "gain:parameters",
      "type": "grafite.gain", "contract_version": "1.0",
      "unit": "ratio", "value": 0.25
    }
  ]
}
```

The graph is selected by the caller when recalling. Receiver identity,
type, port, unit and target range must match. The target definition
must require the same major and at least the preset's minor, and the
resolved provider must support the preset's contract explicitly.
Omitted entries are unchanged. Use load_preset/save_preset (preset_file.hpp) or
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
graph. Local composite contract versions remain exact.
The registry-aware reader uses private descriptor-only placeholders for
local types and does not invoke factories. SessionBuilder validates and
owns an augmented setup registry without changing the provider catalog.
The existing compiler validates all child templates including unused ones. Applied
target inspection follows a single direct schema-compatible receiver;
ambiguous fan-out or unsupported inspection returns no target.

## Declarative polyphonic templates

A local composite type can declare a `polyphony` object alongside its
`graph`. This selects PolyphonicVoiceNode rather than CompositeNode.
Schema 2 requires a `voice_interface` object containing type and version.
Only `grafite.voice.midi1` version `1.0` is supported. Missing or
unsupported references reject; there is no implicit fallback.
The graph describes ONE voice; its six mono audio input IDs must be
`frequency`, `gate`, `velocity`, `wheel`, `bend`, `sustain` (unused
controls need not be connected). Outputs must be `audio` (configured
channel count) and mono `complete`, both connected. No event outputs.
Each event input must expose at least one parameter through the existing
single-direct-receiver rules. Public voice parameter keys must be unique
across buses and cannot collide with `master_gain`. The optional string
`parameter_keys` selects how keys are published:

- Omitted or `"local"`: receiver-local keys, with the original duplicate
  rejection across buses and the reserved master key.
- `"qualified"`: every exposed child key becomes `<event-input-id>.<child-key>`,
  including keys that are unique locally. For example `amp_env.attack`
  and `filter_env.attack` remain stable when other buses are added or
  reordered. Dotted components are allowed; any resulting duplicate or
  invalid key (including keys longer than 128 characters) rejects the
  recipe rather than disambiguating or truncating it. `master_gain` is
  unchanged. The mode is setup-only and changes a template's public
  parameter contract; do not silently change it in a persisted recipe.

Unknown modes reject. Existing valid sessions and serialized keys are
unchanged when the field is omitted. Older schema-2 readers that do not
support this optional field reject qualified recipes, rather than silently
interpreting them as local keys. Schema-1 migration does not accept this
new field. Public numeric IDs are allocated at build time (master gain ID
1, then bus declaration order and sorted receiver-local parameter keys);
child IDs remain receiver-local.

The object contains all of these required typed fields (plus the optional
`parameter_keys` described above):

```json
{
  "voice_interface": {"type": "grafite.voice.midi1", "version": "1.0"},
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
