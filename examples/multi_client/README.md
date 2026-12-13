# Independent multi-client demonstration

This example uses one precomposed session in a single null-backend daemon.
The source controller is C++20 and links only grafite::client. The effect
controller is Python and imports only grafite_client and the standard
library. Each discovers its own control resource, opens an independent
stream and schedules gain commands in the shared processing timeline.

The coordinator is not an SDK consumer: it launches the processes, sends
private stdin commands to the applications, verifies their receipts,
waits for the DSP clock and analyzes the actual raw output after explicit
daemon shutdown. It copies only the Python SDK into an isolated import
directory. From the repository root:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \
    -DGRAFITE_BUILD_CLIENT=ON -DGRAFITE_BUILD_DAEMON=ON \
    -DGRAFITE_BUILD_EXAMPLES=ON
cmake --build build-release --parallel
mkdir -p develop/output/diagnostics
python3 examples/multi_client/run_demo.py \
    --daemon build-release/grafited \
    --source build-release/grafite_source_controller \
    --output-dir develop/output/diagnostics/multi-client-run
```

Choose a fresh output directory with an existing parent. Without
--output-dir the capture and report are temporary. Runtime discovery uses
a separate temporary directory and ephemeral loopback port; inherited
GRAFITED_TOKEN is removed from the child environment. The daemon's
capture has a fixed 30-second DSP-frame budget. The coordinator fails
on timeouts, missing frames, unexpected receipts or bad diagnostics.
It never automatically retries an uncertain mutation.

Both gain modules use zero smoothing. The 80 Hz LFO runs at 48000 Hz.
Five stable 12000-frame windows (20 periods each) verify the baseline,
downstream attenuation, upstream amplitude change, downstream zero and
downstream restoration. Every captured sample is also checked against the
source sine and downstream gain at the exact scheduled transition frames.
Each controller selects a future sine peak (frame modulo 600 equals 150)
so that one-frame timing errors are observable rather than hidden by
a zero crossing. The C++ controller closes its stream and exits before the last two
Python-controlled phases. This proves persistence of the source graph,
not client authorization or independent DSP ownership.

Expected reference RMS is source_gain/sqrt(2). Expected processed RMS
is effect_gain times the reference RMS. The report includes measured
RMS values, ratios, errors, frame windows, receipt identities and daemon
diagnostics. The example verifies raw DSP, not audible output or hardware
timing. It introduces no audio streaming or new control protocol.

The same runner is registered as CTest multi_client_demo when the daemon,
C++ client, tests and Python interpreter are enabled on POSIX.
