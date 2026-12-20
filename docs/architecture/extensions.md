# Module registry and extension boundaries

[Architecture overview](../ARCHITECTURE.md) · [Development](../DEVELOPMENT.md) · [Roadmap](../ROADMAP.md)

This reference describes the current implementation and its contract. Validation
records and earlier contracts belong to [history](../history/2026-12-08-pre-consolidation/MANIFEST.md)
and [STATUS](../STATUS.md). Future work belongs to the roadmap.

## Application and package dependencies

Standalone applications own an in-process runtime. Orchestrated clients
control grafited while it owns DSP/clock/devices/routing; no requirement
that one app support both models. Trusted DSP providers are a third
role, not clients. The [application model decision](../decisions/0002-application-models.md)
explains the rationale and future SDK/ABI boundaries.

## Registry and factories

ModuleRegistry is a reusable, explicitly owned, setup-only component in
grafite/core/module_registry.hpp. ModuleDescriptor identifies a node
type using a string key, a label and typed constructor options with
defaults and optional string choices. ModuleValue supports signed
64-bit integers, doubles and strings. Resolve rejects unknown options,
incorrect types, nonfinite doubles and invalid choices; constructors
remain authoritative for semantic ranges and cross-option constraints.
No implicit numeric coercion. No runtime parameter updates through
ModuleConfig; initial parameter values are constructor options and
subsequent updates continue through the existing parameter event model.

ModuleFactory returns a fresh unique_ptr<Node>. The registry does not
own or prepare instances. Graph::adopt_node transfers ownership and
assigns the local structural NodeId; the typed add_node API remains
available and delegates to the same ownership path. ModuleRegistry::
describe copies actual structural ports and parameter descriptors,
scoped by event input, from a configured node. inspect constructs a
temporary unprepared instance for the same purpose. This avoids
duplicating variable channel counts and configured parameter defaults.
No stable port names or complete static option bounds are claimed;
construction and inspection may allocate and throw.

grafite/dsp/builtin_modules.hpp explicitly registers twenty-six native node
types: gain, signal enable, oscillator, dynamic oscillator, noise, frequency source,
pitch scale, VCA, ADSR,
retrigger ADSR, switchable ADSR, release mode, SVF, modulated SVF,
LFO, control math, crossfade,
pitch modulation, frequency tracking, linear, nonlinear and oversampled ladder,
modulation depth, MIDI note
controller, articulated MIDI note controller and retrigger MIDI note
controller. Applications may register
custom node factories without any dependency on grafited, HTTP or
device backends. Keys are semantic type identifiers; versioned module contracts are
separate from any future plugin ABI. Registry operations are not thread-safe and
must not be performed in the audio callback. No static registration,
dynamic loading or active graph mutation.

## Graph builder

GraphDefinition is a reusable in-memory C++ recipe with named module
instances, typed constructor options, named external audio/event ports,
and six typed connection categories (internal, boundary input and
boundary output for audio and events). Node endpoint indices are local
to the port kind/direction; boundary names share Graph's per-kind and
per-direction scope. Instance names are unique within the definition;
they are not runtime NodeIds or persistent session IDs.

GraphBuilder borrows a ModuleRegistry and creates fresh nodes for each
build. BuiltGraph contains the ordinary Graph and separate GraphBindings
maps from names to local IDs. compile() consumes the new Graph and
returns CompiledGraph with the same bindings. IDs remain usable for
that build only; topological execution order is independent of declared
node order. No runtime name lookup is required. Existing Graph methods
validate channel counts, port indices, input ownership and output
connections; the compiler detects cycles. build() alone does not
validate acyclicity. Failure returns no partial graph; custom factory
side effects are not rolled back.

ParameterExposureDefinition explicitly copies a configured descriptor
from a directly connected event input. The declarative builder requires
exactly one destination for an exposed graph event input and retains the
original parameter ID. Whole-bus exposure is also explicit, copies descriptors from a unique
direct receiver and shares duplicate checks. Event fan-out without
scalar exposure is supported; graph boundary capability rules are
in the control reference.

The builder itself does not parse JSON, mutate active graphs or add
a second runtime. The builder is setup-only and independent
of native audio/MIDI, grafited and HTTP. Existing programmatic graph
construction is unchanged.

## Coordinated provider registration

session::ModuleCatalog provides coordinated atomic validation/commit of factory, descriptor, contract and provider
lifetime. Preserve the existing low-level C++ registration use cases.
Built-ins and source-linked contrib providers use this catalog path. A provider
batch pairs each descriptor, factory and versioned contract, owns its
factory closures by value, and validates default instances before
publication. Provider IDs own qualified module keys (provider.id plus
a dot and suffix); provider revision is independent of contract
version. Duplicate providers and types are rejected. Candidate state
is copied and swapped only after every registration validates. This
setup-side operation is not concurrent and invalidates borrowed catalog
references on success; register providers before creating builders.
Configured instances still undergo full contract resolution.
The current module contract is a major.minor pair; an explicit
compatible_since_minor declares a supported range in the same major.
Absent this declaration, only an exact version is accepted. See
[session contracts](session.md) for semantic compatibility restrictions.
Source-linked provider code remains resident; factories must own their
dependencies and nodes must not borrow temporary registration state.
There is no dynamic-library lifetime guarantee yet: the future plugin
host must pin code for factories and all created/retired instances,
including those that outlive the catalog. No unload or replacement.

The built-in provider registers factories/contracts together via
session::register_builtin_provider. ModuleCatalog supports explicit
source-linked contrib providers; low-level independent ModuleRegistry
and ModuleContracts remain available. No global mutable registry,
dynamic native loader, plugin SDK or live unload. Session-local typed
recipes and polyphony are in [session](session.md). Future binary
boundaries and control/resource transaction constraints are recorded in
[decision 0006](../decisions/0006-extension-boundaries.md), not current API.

## Packaging

Portable CMake INTERFACE grafite_core / grafite::core remains header-only.
The static grafite_session / grafite::session target links
core publicly; JSON codecs and explicit migration are compiled once,
not the DSP or SessionBuilder. The private JSON syntax parser lives
under src/common, session-specific serialization under src/session;
neither is installed. In-tree host configuration and v2 control use
the private parser without requiring a session archive for parsing. C++20 and
portable include paths
propagate; project diagnostic flags do not. Relative GNUInstallDirs
installs portable headers, the static archive, license and CMake
config/export/version files; excludes native backend headers/targets,
native compatibility shims, daemon, synth recipes, examples and tools.
ExactVersion matching now retains CMake's pointer-width check (no
ARCH_INDEPENDENT). This is experimental 0.x matching, not a stable ABI
or a full target-architecture/compiler/STL compatibility check. CMake 3.16 supported; embedding defaults
optional applications/tools and install OFF. The session archive is
excluded from the default embedded build unless required by a target.
Keep the unified repository. The measured extraction decision and
tradeoffs are recorded in STATUS; the full installed package includes
architecture-specific code even though core itself is header-only.
See [embedding guide](../guides/embedding.md).

The optional static grafite::client target now implements the independent
local control SDK on POSIX and is exported when enabled. It links neither
core nor session; the private parser is compiled into the archive. The
full installed package includes core/session; GRAFITE_CLIENT_ONLY=ON
configures only the client target and installs no DSP/session headers
or archive. Both source and installed client-only consumers are tested.
Python package grafite_client is independently installable via its
pure Python wheel; no DSP or C++ runtime dependency. CMake also stages
it under the configured datadir/grafite/python when client is enabled.
See [client guide](../guides/client.md). The planned plugin SDK
and plugin host boundaries remain in
[ADR 0006](../decisions/0006-extension-boundaries.md#planned-installable-target-boundaries).

## Guarantee boundary

| Guaranteed | Not guaranteed |
| --- | --- |
| Explicit setup-only registration, typed options and fresh ownership | Thread-safe registration or a plugin ABI |
| Atomic provider batch validation/commit | Native library pinning or rollback of external factory side effects |
| Portable dependency-light core target | Binary compatibility or independent native package distribution |
