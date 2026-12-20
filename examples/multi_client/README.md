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
It never automatically retries an uncertain mutation. A successful
status response can lack a coherent processing-clock snapshot when
publication overlaps the read. The example controllers validate the
other status fields on each observation and allow at most four
reads separated by 2 ms only for an absent anchor. A valid frame
of zero is accepted. Exhaustion, invalid state and transport errors
remain failures; no scheduling from a guessed or stale anchor.

Both gain modules use zero smoothing. The 80 Hz LFO runs at 48000 Hz.
Five stable 12000-frame windows (20 periods each) verify the baseline,
downstream attenuation, upstream amplitude change, downstream zero and
downstream restoration. Every captured sample is also checked against the
source sine and downstream gain at the exact scheduled transition frames.
Each controller selects a future sine peak (frame modulo 600 equals 150)
so that one-frame timing errors are observable rather than hidden by
a zero crossing. The C++ controller closes its stream and exits before
the last two Python-controlled phases. This proves persistence of the
source graph, not client authorization or independent DSP ownership.

Expected reference RMS is source_gain/sqrt(2). Expected processed RMS
is effect_gain times the reference RMS. The report includes measured
RMS values, ratios, errors, frame windows, receipt identities and daemon
diagnostics. The example verifies raw DSP, not audible output or hardware
timing. It introduces no audio streaming or new control protocol.

## Expected results and acceptance

| Phase | Source gain | Effect gain | Expected source RMS | Expected effect RMS |
| --- | ---: | ---: | ---: | ---: |
| Baseline | 0.25 | 1 | 0.176777 | 0.176777 |
| Attenuate effect | 0.25 | 0.5 | 0.176777 | 0.088388 |
| Raise source | 0.5 | 0.5 | 0.353553 | 0.176777 |
| Zero effect | 0.5 | 0 | 0.353553 | 0 |
| Restore effect | 0.5 | 0.25 | 0.353553 | 0.088388 |

Success ends with MULTI-CLIENT NUMERICAL CHECKS PASSED. The numerical
criteria are source RMS relative error <= 1e-3, nonzero gain ratio
relative error <= 1e-4, zero-effect RMS <= 1e-7, and maximum absolute
whole-capture sample error and window transfer RMS/max error <= 1e-6.
Four gain commands must be delivered, with no late/dropped events,
nonfinite samples, clipping or invalid blocks. Stream IDs and absolute
frame positions can differ between executions.

The maintainer's two macOS Release runs at `1d81780` on 2026-12-13
reported the expected ratios exactly and zero transfer error in all
five windows; maximum whole-capture error was approximately 1.48e-8.
The [checkpoint](../../docs/STATUS.md#e3f3-numerical-evidence-and-closing-review)
records the measured evidence and scope. These are sample-domain tests,
not a hardware latency or concurrent-client contention benchmark.

## Regression test and output

The same runner is registered as CTest multi_client_demo when the daemon,
C++ client, tests and Python interpreter are enabled on POSIX.

```sh
ctest --test-dir build-release --output-on-failure --no-tests=error \
    -R '^multi_client_demo

```

The runner prints the JSON report and the final pass marker to stdout;
CTest normally hides successful test output. Use --verbose only when
the complete report is needed. A retained output directory contains
metrics.json and capture/{capture.json,samples.f32le}. Keep these
run-specific diagnostics outside version control.
