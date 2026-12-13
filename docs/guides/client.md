# Independent client SDK (development)

The Python source package is under `python/grafite_client`. It uses
only Python 3.8+ standard library and does not import the daemon,
session codec, DSP or the example CLI. The public surface is
experimental until E3e packaging/parity acceptance. C++ source and
basic installed target support are now available; client-only packaging
and external consumer validation follow in E3e.3.

Launch a local daemon with an explicit bearer as documented in
[GRAFITED_SESSION](../GRAFITED_SESSION.md). From a separate process:

```sh
PYTHONPATH="$PWD/python" python3 client_example.py
```

```python
import os
from grafite_client import Client, Parameter, Queued

client = Client(8765, os.environ["GRAFITED_TOKEN"])
for page in client.parameters("voice"):
    print(page)

stream = client.open_stream()
receipt = stream.submit(Parameter("voice", "parameters", "master_gain",
                                  0.125, client.arrival()))
if isinstance(receipt.outcome, Queued):
    print(receipt.outcome.scheduled_frame)
stream.close()
```

The example targets the polyphonic session. No implicit stream
registration, reconnect, downgrade, shutdown or retry. A Client pins
the generation and clock epoch at negotiation; capabilities returns a copy
of that negotiation response. A CommandStream has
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

Read methods return wire-shaped mappings and page iterators; keep
snapshot metadata per page. Integer wire IDs remain decimal strings
in read mappings, but typed commands and receipts use Python ints.
Only the pagination envelope and generation are validated at this
stage; typed read descriptor parity and packaging are E3e.3 work.
The transport is private, IPv4 loopback only, strict bounded HTTP/1.1,
with an absolute request deadline, no redirects/proxies, no automatic
retry. Explicit port/token only for now; automatic discovery and the
CLI remain as previously implemented until integration. The SDK is
synchronous and not thread-safe; do not share a stream between callers.
Do not use these calls inside an audio callback.

See [control protocol](../CONTROL_PROTOCOL.md) for all wire semantics.

## C++ SDK

On POSIX, the optional static target `grafite::client` is enabled by
default in a top-level build. For embedding, enable GRAFITE_BUILD_CLIENT
before add_subdirectory. It has no dependency on grafite::core,
grafite::session, native audio or the daemon. The existing full install
exports the client target when enabled; client-only installs and
external consumer tests follow in E3e.3.

```cmake
set(GRAFITE_BUILD_CLIENT ON CACHE BOOL "")
add_subdirectory(path/to/grafite grafite)
target_link_libraries(my_app PRIVATE grafite::client)
```

```cpp
#include <grafite/client/client.hpp>
#include <cstdlib>
#include <iostream>

int main()
{
    using namespace grafite::client;
    const auto* token = std::getenv("GRAFITED_TOKEN");
    if (!token) return 1;
    Client client(8765, token);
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
