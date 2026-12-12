# E3d transport experiments (historical)

Superseded by the maintainer's decision to retain internal LocalHttp.
No external dependency is selected; these probes are optional historical
experiments and no longer a required validation gate.

These are isolated experimental programs, not installed targets, production
servers or endpoints of grafited. No dependency is introduced into the main
CMake project or its exports. Each binds an ephemeral IPv4 loopback port,
serves a fixed JSON response and runs on one owner thread with a nominal
2 ms polling interval. No credentials, real commands or session resources.

## Reproduce from repository root

Install Boost headers and libmicrohttpd development files with the host's
package manager; no download or vendoring by CMake. Candidate compatibility
floor Boost 1.71 and MHD 0.9.66 is not yet validated. The MHD callback return
type differs across versions and is selected using MHD_VERSION.

```sh
cmake -S develop/experiments/transport -B build/transport-probes \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build/transport-probes --parallel 2
mkdir -p develop/output/benchmarks
python3 develop/experiments/transport/probe.py \
    build/transport-probes/beast_probe \
    build/transport-probes/mhd_probe --count 200
```

Save stdout in the benchmark directory if desired; record host, compiler,
dependency versions, build flags and run count. To isolate one library use
a separate build directory and -DPROBE_MHD=OFF or -DPROBE_BEAST=OFF.
The harness terminates the child (it does not test graceful shutdown).
It reports rather than asserts trickle closure because the candidates
have different timeout semantics. Repeat measurements to compare variance.
It checks response content, rejects oversized bodies and verifies recovery.

## Initial isolated Beast measurement, 2026-12-12

Linux x86_64 container, GCC 14.2.0, Boost 1.83, direct compiler command
g++ -std=c++20 -O2 -pthread beast_probe.cpp -o beast_probe (not CMake
Release), one run of 200 requests per concurrency level. Compile wall
13.65 s; peak compiler RSS 724948 KiB; binary 976072 bytes (unstripped).

| Concurrent clients | requests/s | p50 ms | p95 ms | p99 ms | max ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1 | 460.6 | 2.111 | 2.209 | 3.573 | 4.349 |
| 4 | 1736.6 | 2.193 | 2.657 | 3.575 | 4.854 |

Seven partial-header peers: one normal request 1.139 ms. Trickle peer
closed 226.6 ms after trickle observation began (after initial setup).
Oversized body closed; subsequent valid request 2.263 ms. These are
observations, not guaranteed deadlines or DSP latency measurements.
MHD absent in that environment; no MHD compilation or measurements.
The repository itself was not compiled in that environment.

## Candidate assessment and remaining gate

Beast (Boost Software License 1.0, header-only HTTP on Asio) is the
provisional preference: explicit connection state, fixed read buffer,
header/body parser limits, separate absolute read/write deadlines,
and bounded owner polling. Still requires explicit target and serialized
response caps, duplicate/ambiguous-header and transfer-encoding policy,
strict auth before mutation, slow-reader handling, fairness and teardown
tests. The asynchronous completion budget is not a bound on all
internal handler work. No production security or resource audit yet.

MHD (LGPL-2.1-or-later or eCos option) is a compiled C library with
external MHD_run polling; prototype uses eight connections, a 16 KiB
connection memory pool and one-second inactivity timeout. Its body
limit is enforced by the callback. That memory pool is not an exact
header cap; the inactivity timeout is not an absolute header deadline.
Evaluate access to raw targets/duplicate headers, absolute lifetime
enforcement, work per MHD_run, disconnect cleanup, legacy API versions,
and Windows socket integration before choosing. The MHD probe is
uncompiled and its API compatibility remains to be demonstrated.

cpp-httplib (MIT) remains fallback: blocking/worker model would require
an additional bounded admission bridge; no probe in this gate.
libcurl remains client-only candidate; explicit disable of proxy and
redirects, bounded response callback and overall deadline required.
No production library is selected yet. Compare matched host builds and
the existing v1 security/compatibility contract before E3d.2. The
probes intentionally do not claim equivalent limits or measure the
full daemon. Do not expose them on a public interface.

Upstream references:
- https://www.boost.org/library/latest/beast/
- https://www.boost.org/latest/libs/beast/doc/html/beast/ref/boost__beast__http__basic_parser.html
- https://www.gnu.org/software/libmicrohttpd/
- https://github.com/yhirose/cpp-httplib
- https://curl.se/libcurl/security.html
