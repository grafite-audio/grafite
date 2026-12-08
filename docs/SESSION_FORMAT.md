# GRAFITE session format

The initial format is UTF-8 JSON, with explicit versioning. It is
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

Configuration options are keyed by the registered constructor option
name and contain exactly one type tag. For instance:

```json
{
  "channels": { "integer": 2 },
  "initial_gain": { "real": 0.5 },
  "mode": { "string": "lowpass" }
}
```

The tags preserve the exact C++ variant, including a real whose JSON
number is written as 1 instead of 1.0. Integers are signed 64-bit;
JSON tooling limited to binary64 must use lossless integer conversion
for values outside ±(2^53−1). Ordinary configuration values are much
smaller. Real values are finite doubles, written using the classic
locale and max_digits10 precision; no NaN or infinity. Omitted
constructor options resolve to the contract's defaults at build time.
Incompatible changes to those defaults require a new module contract.

## API and validation

```cpp
#include <grafite/session/session_file.hpp>

// All calls occur during setup/control, not audio processing.
auto definition = grafite::session::load_session("gain.session.json");
auto built = builder.build(definition); // existing SessionBuilder
grafite::session::save_session("copy.session.json", definition);
```

The memory API is serialize_session(definition, JsonStyle) and
deserialize_session(text); file helpers use std::filesystem::path.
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

Preset state and daemon load/save integration are subsequent increments.
