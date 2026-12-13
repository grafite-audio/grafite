# Independent client SDKs

Use these SDKs to develop applications that control an existing
`grafited` process without embedding its DSP engine or session codec.
Both clients implement semantic protocol 1.0 over HTTP v2, use typed
commands and receipts, and require no third-party runtime libraries.

| Language | Public interface | Distribution |
| --- | --- | --- |
| C++20 | `<grafite/client/client.hpp>`, namespace `grafite::client` | Optional static target `grafite::client` |
| Python 3.8+ | `import grafite_client` | Pure Python distribution `grafite-client` |

The APIs are experimental during pre-release development; do not assume
a stable source or binary ABI. The supported end-to-end software
platforms are macOS and Linux. C++ and automatic discovery use POSIX;
Python explicit-credential transport does not require POSIX discovery,
but Windows end-to-end acceptance is not established.

## 1. Start a service

The SDK does not start, configure, or embed the daemon. A separate
service process must already host the resources the application wants
to control. For a first silent experiment, from the GRAFITE checkout:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \
    -DGRAFITE_BUILD_TOOLS=ON
cmake --build build-release --parallel
unset GRAFITED_TOKEN
./build-release/grafited --backend=null --listen=0 \
    --session=examples/session/polyphonic.session.json
```

Keep the service running in its terminal. The null backend advances
the software processing clock but discards the audio; it is not a
hardware/audio-output test. The supplied session has graph `voice`,
parameter input `parameters`, parameter `master_gain`, module `synth`,
and MIDI queue `keyboard`. Other sessions expose different resources.
Use discovery rather than assuming these keys in a general application.

See the [daemon guide](../GRAFITED_SESSION.md) for native audio/MIDI,
host configuration, saving, explicit credentials and shutdown. An
existing service needs no rebuilding or reinstalling merely to use
the independently distributed client.

## 2. Python quickstart

Use a separate working directory for your application. With `GRAFITE_SRC`
set to the absolute path of the checkout, a dedicated environment
avoids modifying the system Python installation:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install "$GRAFITE_SRC"
```

Setuptools >=61 and wheel are packaging tools, not runtime dependencies.
The default pip build may retrieve build tools. To build/install without
network access when those tools are already installed in the environment:

```sh
python -m pip wheel --no-deps --no-build-isolation --no-index \
    --wheel-dir dist "$GRAFITE_SRC"
python -m pip install --no-deps --no-index dist/grafite_client-*.whl
```

Alternatively use the source package without installation by setting
`PYTHONPATH="$GRAFITE_SRC/python"`. A client-enabled CMake installation
also stages the pure Python source under `share/grafite/python`
(or the configured data directory); that directory can be added to
PYTHONPATH instead. The CMake staging is not a pip installation and
does not install the wheel's console-script entry point.

Save the following as `client_example.py` in your application directory.
In the client terminal unset GRAFITED_TOKEN when using automatic discovery.

```python
from grafite_client import Client, Parameter, Queued

client = Client.connect_local()  # Requires exactly one discovered daemon.

for page in client.parameters("voice"):
    for parameter in page.items:
        print(parameter.key, parameter.requested, parameter.applied)

stream = client.open_stream()
receipt = stream.submit(Parameter(
    "voice", "parameters", "master_gain", 0.125, client.arrival()
))
if isinstance(receipt.outcome, Queued):
    print("Scheduled frame:", receipt.outcome.scheduled_frame)
else:
    print("Outcome:", receipt.outcome)
stream.close()
```

```sh
python client_example.py
```

This is a minimal success-path example, not a recovery loop. Read
[command lifecycle and errors](#5-command-lifecycle-and-errors)
before adding failure handling. The
[Python API reference](../api/client-python.md) lists all public
classes, properties and methods.

## 3. C++ quickstart

A client-only producer builds no DSP, session, native audio or
application targets. From the GRAFITE checkout, use a fresh build and
install prefix (do not mix a client-only and full install in one
existing prefix):

```sh
cmake -S . -B build-client -DCMAKE_BUILD_TYPE=Release \
    -DGRAFITE_CLIENT_ONLY=ON -DGRAFITE_BUILD_CLIENT=ON \
    -DGRAFITE_INSTALL=ON
cmake --build build-client --parallel
cmake --install build-client --prefix "$PWD/_install-client"
```

The install contains the client public header, static archive, CMake
package metadata, license and staged Python package. It does not contain
a daemon executable. Install directory overrides must be relative to
the prefix. Use a matching architecture/compiler C++ runtime when
consuming the static archive.

In a separate application directory, create `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_client LANGUAGES CXX)

find_package(grafite CONFIG REQUIRED COMPONENTS client)
add_executable(my_client main.cpp)
target_link_libraries(my_client PRIVATE grafite::client)
```

Create `main.cpp`:

```cpp
#include <grafite/client/client.hpp>
#include <exception>
#include <iostream>

int main()
{
    using namespace grafite::client;
    try {
        auto client = Client::connect_local();
        for (std::size_t offset = 0;;) {
            const auto page = client.parameters("voice", offset);
            for (const auto& p : page.items)
                std::cout << p.key << ": " << p.requested << '\n';
            if (!page.next_offset) break;
            offset = *page.next_offset;
        }
        auto stream = client.open_stream();
        const auto r = stream.submit(Parameter{
            "voice", "parameters", "master_gain", 0.125, client.arrival()});
        if (const auto* q = std::get_if<Queued>(&r.outcome))
            std::cout << "Scheduled frame: " << q->scheduled_frame << '\n';
        else {
            stream.close();
            return 1;
        }
        stream.close();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
```

Configure/build the external project with GRAFITE_SRC pointing to the
checkout used for the producer:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$GRAFITE_SRC/_install-client"
cmake --build build --parallel
./build/my_client
```

If using source embedding instead of an installed package, replace the
`find_package` line with:

```cmake
set(GRAFITE_CLIENT_ONLY ON CACHE BOOL "")
set(GRAFITE_BUILD_CLIENT ON CACHE BOOL "")
set(GRAFITE_INSTALL OFF CACHE BOOL "")
add_subdirectory("/absolute/path/to/grafite" grafite)
```

Use client-only mode only when the consumer needs no DSP/session
targets; a normal full configuration can also expose grafite::client.
GRAFITE_BUILD_CLIENT defaults to ON for a top-level POSIX build;
embedding outside client-only mode requires enabling it explicitly.
A versioned find_package request uses the installed package's
ExactVersion compatibility policy. See the
[C++ API reference](../api/client-cpp.md).

## 4. Connect and discover resources

Both clients negotiate once, pinning the runtime generation and clock
epoch. Capabilities is the original negotiation observation, not a
live clock. Fetch status() for a newer clock anchor. Every other
request is tied to that generation; after daemon restart construct a
new client, rediscover resources and make new application decisions.

| Task | Python | C++ |
| --- | --- | --- |
| Enumerate local services | discover() | grafite::client::discover() |
| Connect to unique service | Client.connect_local() | Client::connect_local() |
| Select by port or instance | connect_local(port=..., instance=...) | connect_local(port, instance) |
| Explicit credentials | Client(port, token) | Client(port, token) |
| Discover graph resources | graphs(), buses(), queues(), modules(graph), parameters(graph) | Same names, explicit offset/limit |
| Read service state | status(), session() | Same |
| Prepare timing | arrival(), at_frame(frame) | Same |

An absent or ambiguous selection fails. Discover returns instance,
pid and port, not credentials. The instance ID is a discovery selector,
not the runtime generation. For automatic discovery use the same
effective user and GRAFITE_RUNTIME_DIR (if configured) as the daemon.
The default is /tmp/grafite-UID; private directory mode 0700,
descriptor mode 0600, final no-follow opens and an exclusive advisory
lock distinguish live records from stale ones. Use a trusted parent
directory; stale descriptors are ignored, not automatically removed.
A live record is only an observation, not proof the subsequent
connection succeeds. Manual token mode publishes no descriptor.
Tokens are 32–128 URL-safe characters; do not log them. There is no
remote connection, proxy, redirect, TLS or per-client access isolation.
Same-user local access is a trust model, not a security sandbox.

Resource keys are case-sensitive symbolic IDs (ASCII letter or
underscore first; then letters, digits, underscore, hyphen or dot,
up to 128 bytes). Labels and units are descriptive and may be absent.
Discover writable scalar parameters and queue capabilities instead
of assuming a module accepts a particular command. Native-exclusive
MIDI queues are not service-writable; merged MIDI queues can accept
service MIDI as well.

Python returns frozen dataclasses with tuple items and lazy page
iterators; C++ returns owning DTOs with explicit pages. Follow
next_offset, not offset+limit: byte budgets can shorten a page.
Default limit 16, maximum 64. Preserve publication metadata on each
parameter page. A null/None label or unit means omitted metadata
(not the same as an empty string or dimensionless unit). All counters,
IDs and frames defined as uint64 on the wire are exact integer types
in the SDKs. They remain decimal strings in the JSON CLI.

## 5. Command lifecycle and errors

A client is a logical generation-bound connection; each HTTP request
opens and closes its own socket. Register a stream with open_stream(),
then use that stream for typed commands. Multiple independent streams
may interleave on the service's single control owner. They are not
authentication credentials, graph leases or ownership of notes.

| Command | Arguments | Successful outcome |
| --- | --- | --- |
| Parameter | graph, input, key, finite value, schedule | Queued |
| Midi | queue, complete MIDI 1 short message of 1–3 bytes, schedule | Queued |
| Mute | muted (boolean) | Operation |
| Panic | graph, module | Operation |
| Cancel | queue | Operation |

For example, the polyphonic fixture accepts
`Midi("keyboard", (144, 69, 100), client.arrival())` in Python and
`Midi{"keyboard", {144, 69, 100}, client.arrival()}` in C++.
Send the corresponding note-off (128, 69, 0) as a separate command.
A stream closure is not a note-off. Use low volume on native backends.

arrival() requests ordered arrival scheduling. at_frame(frame)
requests strict absolute scheduling in the pinned clock epoch, in
processing frames (not milliseconds or device time). The admissible
window is based on the service's estimated current frame, from
estimate + lead_frames to estimate + horizon_frames, inclusive;
currently lead is three maximum blocks and horizon is two seconds of
frames. Leave timing margin for transport and processing. The producer
watermark also constrains order. Arrival may move a request forward;
absolute requests outside the window or out of order reject.
Cancellation does not reset the watermark.

A receipt contains generation, stream_id, sequence, replayed and one
of four outcomes:

| Outcome | Meaning |
| --- | --- |
| Queued | Admitted timed event, actual scheduled frame and adjustment |
| Operation | Accepted operation, request_id for scoped state polling |
| Rejected | Explicit domain rejection; sequence consumed, no successful admission |
| Indeterminate | Admission outcome cannot be established; stream faulted |

Admission is not confirmation of execution, audible output or hardware
playback. Do not equate transport success with admission: the rejected
and indeterminate outcomes are returned normally as typed receipts.
An invalid parameter range, queue_full or native_midi_owned is a
domain outcome, not a successful mutation. Read-only and outer
protocol errors instead raise exceptions.

### Retry and uncertainty

| SDK event | Required handling |
| --- | --- |
| Invalid local input | Correct the input before sending; no sequence consumed |
| Rejected | Inspect error; a later, deliberate command has a new sequence |
| UncertainSubmission | No trustworthy receipt; stream retains exact request; no new submit or close |
| retry() | Explicitly resend the retained request on that same stream/generation/sequence |
| RemoteError | Inspect HTTP status and code; consult pending/faulted, do not infer prior nonadmission |
| Indeterminate or faulted pending stream | Stop new commands; reconcile state, abandon if recovery is impossible |
| TransportError / ProtocolError outside submit/retry | No reliable response; lifecycle calls may already have taken effect |

On a first submission only, explicit malformed_command/invalid_sequence
(400) or unsupported_protocol_version (409) clear the pending request
without advancing. Other outer errors fault the stream conservatively
with pending retained. Any outer error on retry faults it: an error
now does not prove that the earlier attempt did not consume the sequence.
The SDKs do not automatically reconnect, reopen, downgrade or retry.

For example, an application that explicitly chooses to make one
immediate recovery attempt after a lost command response can use:

```python
from grafite_client import UncertainSubmission, RemoteError

# stream already registered, command already constructed
try:
    receipt = stream.submit(command)
except UncertainSubmission:
    try:
        receipt = stream.retry()
    except (UncertainSubmission, RemoteError):
        # No trustworthy recovery; do not resubmit on another stream.
        stream.abandon()
        raise
# Still inspect receipt.outcome before continuing.
```

The equivalent C++ pattern:

```cpp
// stream already registered, command already constructed
auto receipt = [&]() {
    try {
        return stream.submit(command);
    } catch (const UncertainSubmission&) {
        try {
            return stream.retry();
        } catch (const ClientError&) {
            stream.abandon();
            throw;
        }
    }
}();
// Still inspect receipt.outcome before continuing.
```

Retry is permitted only with pending=true and faulted=false on an
open stream. An exact retry may be the first successful delivery, or
a replay of the retained outcome (replayed=true). The server retains
64 outcomes per stream, at most 32 streams, with lazy idle expiration
after 120 seconds; use negotiated capabilities. New admitted-to-domain
attempts (including domain rejection) and exact replay refresh activity.
Read polling does not keep streams alive. Registration itself is not
deduplicated. A lost open response can occupy a slot until expiry.
A new stream cannot recover an expired outcome or a previous generation.

close() is explicit, never cancels notes or shuts down the service,
and refuses while an outcome is pending. A failed close leaves the
local handle closed; repeating close is not a network retry. abandon()
only discards local state; server expiry handles orphaned streams.
Destruction does no network cleanup. C++ streams are move-only; Python
streams reject copying. Construct streams through Client.open_stream(),
not directly. Use one caller per stream; no concurrent calls on
the same stream or SDK object are promised. Keep network operations
off the audio callback.

### Read and completion semantics

Requested is the latest admitted control-side target. Applied is a
receiver target from a published DSP block, not instantaneous smoothed
gain. Before publication (sequence zero) applied is absent and
applied_frame_end is absent. Applied may also be unavailable for an
individual target. Pages from separate requests may reflect different
publications; do not construct an atomic snapshot by concatenating
pages. Equality between requested and applied does not acknowledge
a particular command. The nominal snapshot publication limit is 20 Hz;
choose bounded polling and a finite application deadline, not busy
waiting.

Mute completion: poll status().host_mute; a matching completed_id
with pending=false identifies completion of the latest target at a
software block boundary. An opposing newer request may supersede
the earlier mute. Panic and cancel completion: poll panic_state(graph,
module) or cancel_state(queue); request IDs are scoped per resource,
and coalescing can cover earlier IDs. Do not compare IDs across
resources or generations. Panic does not cancel queued events and
cancel does not terminate active notes; neither is an acoustic safety
guarantee. Mute leaves DSP and event processing running. See
[daemon semantics](../GRAFITED_SESSION.md#host-output-mute).

shutdown() is a separate, explicit, generation-bound administration
call. It returns normally when stopping is accepted, not when the
process has exited or saved successfully. Never call it as routine
client cleanup. If its response is lost, check service/process state
rather than blindly repeating it.

## 6. CLI and troubleshooting

The installed `grafite-sessionctl` and
`python3 examples/session/sessionctl.py` source launcher use the same
Python SDK for generic v2 operations. In a separate client terminal:

```sh
unset GRAFITED_TOKEN
grafite-sessionctl instances
grafite-sessionctl capabilities
grafite-sessionctl status
grafite-sessionctl graphs
grafite-sessionctl parameters voice
grafite-sessionctl set voice parameters master_gain 0.125
grafite-sessionctl midi keyboard 144 69 100
grafite-sessionctl midi keyboard 128 69 0
grafite-sessionctl panic-state voice synth
grafite-sessionctl cancel-state keyboard
```

Other commands: session, buses, queues, modules GRAPH, mute, unmute,
panic GRAPH MODULE, cancel QUEUE, shutdown. Use --port PORT or
--instance ID before the command to select an instance. With an explicit
GRAFITED_TOKEN use --port (default 8765) and no --instance. With
--service grafite_synth only instances/status/shutdown use the separate
standalone v1 contract; generic SDK clients do not target that interface.

The CLI prints wire-shaped JSON (lists wrapped as generation/pages,
with snapshot metadata); successful requests exit 0, rejected or
indeterminate mutations and runtime errors exit 1, argument errors
exit 2. Each mutation uses a one-shot stream; uncertain submissions
are abandoned locally and reported, not automatically retried. Repeating
a CLI invocation is a new command, not recovery of a lost receipt.

| Symptom | Check |
| --- | --- |
| No matching local service | Service running with --listen, automatic mode, same UID/runtime directory |
| Multiple local instances | Select the reported instance or port |
| Unsafe runtime descriptor | Check directory/file ownership and permissions; do not relax security checks |
| Unauthorized | Correct explicit token and port, or use automatic discovery consistently |
| stale_generation | Runtime changed; negotiate again, rediscover and do not replay uncertain mutations |
| unknown_parameter / native_midi_owned | Discover exact graph/input/key or MIDI queue capabilities |
| schedule_too_early / out_of_order | Use current status anchor, negotiated lead/horizon and producer ordering |
| No audible output | Null backend intentionally discards audio; inspect backend, mute and routing |
| CMake cannot find client component | Correct prefix, ensure client enabled, use matching build architecture |
| Python import fails | Activate the intended environment or set the appropriate PYTHONPATH |

## 7. Connected multi-client demonstration

The [multi-client example](../../examples/multi_client/README.md) runs
independent C++ and Python controllers against one connected session and
verifies actual signal transfer using the daemon's bounded diagnostic
capture. It requires no native audio device or new SDK dependencies.

## 8. Further reference

- [C++ public API](../api/client-cpp.md) and
  [Python public API](../api/client-python.md).
- [Control protocol](../CONTROL_PROTOCOL.md) and
  [OpenAPI wire schema](../openapi/control-v2.json) for exact semantics,
  bounds, errors and non-SDK consumers.
- [Generic daemon](../GRAFITED_SESSION.md) for backend configuration,
  MIDI ownership, mute, emergency operations and applied state.
- [Development gates](../DEVELOPMENT.md) for tested packaging and
  integration scenarios (including external source/installed consumers
  and an offline Python wheel test).

The SDK is synchronous and intended for trusted local control. The
current protocol does not stream audio, upload graphs, mutate live
topology, support remote authorization, provide a plugin ABI, or
guarantee sample delivery after a queued receipt. Use the DSP core
directly when implementing an embedded audio processor rather than
controlling a separate daemon.
