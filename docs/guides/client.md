# Independent client SDK (development)

The Python source package is under `python/grafite_client`. It uses
only Python 3.8+ standard library and does not import the daemon,
session codec, DSP or the example CLI. The public surface is
experimental during pre-release development. Both SDKs are independent
of the DSP/session codec. Client-only CMake and Python wheel installation
are supported.

Launch a local daemon with automatic discovery or an explicit bearer as documented in
[GRAFITED_SESSION](../GRAFITED_SESSION.md). From a separate process:

```sh
PYTHONPATH="$PWD/python" python3 client_example.py
# Or install into a dedicated Python environment (no runtime dependencies):
python3 -m pip install .
```

```python
from grafite_client import Client, Parameter, Queued

client = Client.connect_local()  # or Client(port, token)
for page in client.parameters("voice"):
    for parameter in page.items:
        print(parameter.key, parameter.requested, parameter.applied)

stream = client.open_stream()
receipt = stream.submit(Parameter("voice", "parameters", "master_gain",
                                  0.125, client.arrival()))
if isinstance(receipt.outcome, Queued):
    print(receipt.outcome.scheduled_frame)
stream.close()
```

The example targets the polyphonic session. No implicit stream
registration, reconnect, downgrade, shutdown or retry. A Client pins
the generation and clock epoch at negotiation; capabilities returns an
immutable typed negotiation observation. A CommandStream has
one owner and one outstanding request. Use typed Parameter, Midi,
Mute, Panic and Cancel commands. Schedule(epoch, None) represents
ordered arrival; at_frame(frame) uses an explicit integer frame.
Typed receipts distinguish Queued, Operation, Rejected and Indeterminate;
domain rejections consume a sequence, while outer errors raise
RemoteError. On UncertainSubmission, the stream retains exact encoded
bytes. Call retry() explicitly on the same stream; do not submit a
different command or open a replacement stream to repeat it.
A lost retry window or indeterminate receipt faults the stream.
abandon() only discards local state; server ledger expiry follows.
close() is explicit and never cancels notes or shuts down the service.
shutdown() is a separate generation-bound lifecycle call; acceptance
is not confirmation of successful save.

Read methods return frozen dataclasses and page iterators with tuple
items. Descriptor, status, capability and emergency fields are typed;
all 64-bit counters/IDs/frames are Python ints. Missing descriptive
metadata is None, distinct from an empty string. Preserve applied_sequence
and applied_frame_end per parameter page. This replaces the earlier
experimental dictionary API.
The transport is private, IPv4 loopback only, strict bounded HTTP/1.1,
with an absolute request deadline, no redirects/proxies, no automatic
retry. Explicit port/token and automatic POSIX discovery are supported.
The SDK is
synchronous and not thread-safe; do not share a stream between callers.
Do not use these calls inside an audio callback.

See [control protocol](../CONTROL_PROTOCOL.md) for all wire semantics.

## C++ SDK

On POSIX, the optional static target `grafite::client` is enabled by
default in a top-level POSIX build. It has no dependency on grafite::core,
grafite::session, native audio or the daemon. For a truly client-only
configuration (no DSP/session targets or headers installed):

```sh
cmake -S . -B build-client -DGRAFITE_CLIENT_ONLY=ON \
    -DGRAFITE_INSTALL=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-client --parallel
cmake --install build-client --prefix "$PWD/_install-client"
```

A separate project uses `find_package(grafite CONFIG REQUIRED COMPONENTS client)`
with CMAKE_PREFIX_PATH pointing to that prefix, and links grafite::client.
For source-only embedding:

```cmake
set(GRAFITE_CLIENT_ONLY ON CACHE BOOL "")
set(GRAFITE_BUILD_CLIENT ON CACHE BOOL "")
add_subdirectory(path/to/grafite grafite)
target_link_libraries(my_app PRIVATE grafite::client)
```

```cpp
#include <grafite/client/client.hpp>
#include <iostream>

int main()
{
    using namespace grafite::client;
    auto client = Client::connect_local();  // or Client(port, token)
    auto stream = client.open_stream();
    const auto r = stream.submit(Parameter{
        "voice", "parameters", "master_gain", 0.125, client.arrival()});
    if (const auto* q = std::get_if<Queued>(&r.outcome))
        std::cout << q->scheduled_frame << '\n';
    stream.close();
}
```

C++ read methods return typed DTOs and individual pages; follow
next_offset until null, preserving each parameter page's applied
sequence/frame. A null label/unit represents omitted metadata, not
an empty string. Capabilities is the original negotiation observation.
Stream handles are move-only, keep their connection alive, and never
perform network operations in their destructor. UncertainSubmission,
retry(), abandon(), RemoteError and Indeterminate have the same
semantics as Python. The transport uses nonblocking POSIX sockets
with poll and a single absolute deadline; no public socket/JSON types,
mandatory third-party library, Winsock support or RT-call guarantee.

## Local discovery and CLI

Python discover() and C++ grafite::client::discover() return only
instance, pid and port, never the bearer. connect_local(port, instance)
accepts either or both selectors (optional in both languages); absent
or ambiguous instances fail rather than choosing an arbitrary server.
Use the descriptor directory convention GRAFITE_RUNTIME_DIR or
/tmp/grafite-UID, same-user permissions, no-follow opens, bounded JSON
and the server's exclusive advisory lock. Discovery is POSIX only;
it is an observation, not a liveness guarantee after return. Explicit
credentials do not depend on discovery; neither client automatically
reconnects after restart. Same-user local control is not a security
boundary between mutually untrusted applications.

The source launcher examples/session/sessionctl.py and installed
grafite-sessionctl use the same Python SDK and preserve JSON wire
output for shell consumers. Commands include panic, panic-state,
cancel and cancel-state. Only the standalone status/shutdown path
uses its own v1 helper; it is not part of the generic SDK.

CMake installs the Python source package under share/grafite/python
when the client is enabled; use the configured datadir if overridden.
Alternatively build a pure Python wheel from pyproject.toml and install
it without the C++ package. Setuptools (>=61) and wheel are packaging
tools, not runtime dependencies. The client_only_consumer CTest
configures and relocates an independent package and exercises both
source and installed consumers; python_client_wheel performs an
offline wheel build/install and real-daemon test. The wheel test is
skipped locally if the packaging tools are unavailable and required
in the Linux GCC Release CI job.
