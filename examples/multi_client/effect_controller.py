"""Independent downstream controller: only the public SDK and stdlib."""

from collections import deque
from dataclasses import asdict
import json
import math
import sys
import time
import traceback

from grafite_client import Client, Parameter, Queued, discover


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


# Private diagnostic history. Never write telemetry to the line protocol
# during normal operation and never retry a failed request.
TRACE = deque(maxlen=32)
STARTED = time.monotonic()


def anchor(client):
    # A successful read can overlap the audio writer's publication. Only
    # a missing observation permits another bounded read; exceptions and
    # any other invalid runtime state still fail immediately.
    for attempt in range(4):
        before = time.monotonic()
        try:
            status = client.status()
        except Exception as exc:
            TRACE.append(dict(elapsed_s=time.monotonic() - STARTED,
                              duration_ms=(time.monotonic() - before) * 1000,
                              error=type(exc).__name__))
            raise
        TRACE.append(dict(elapsed_s=time.monotonic() - STARTED,
                          duration_ms=(time.monotonic() - before) * 1000,
                          frame=status.clock_anchor_frame, http=asdict(status.http)))
        caps = client.capabilities
        mute = status.host_mute
        require(status.generation == caps.generation
                and status.clock_epoch == caps.clock_epoch
                and status.backend == "null" and status.graph_count == 2
                and status.sample_rate == caps.sample_rate
                and status.max_block == caps.max_block
                and not (mute.requested_muted or mute.completed_muted or mute.pending),
                "unexpected daemon status")
        if status.clock_anchor_frame is not None:
            return status.clock_anchor_frame
        if attempt < 3:
            time.sleep(0.002)
    raise RuntimeError("processing clock anchor unavailable")

def main():
    instances = discover()
    require(len(instances) == 1, "expected exactly one daemon")
    instance = instances[0]
    client = Client.connect_local(port=instance.port, instance=instance.instance)
    caps = client.capabilities
    require(client.session().id == "multi_client", "wrong session")
    require(caps.sample_rate == 48000 and caps.max_block == 512
            and caps.horizon_frames // 2 > caps.lead_frames
            and caps.horizon_frames - caps.horizon_frames // 2 >= 600,
            "unexpected timing capabilities")
    require({g.id for page in client.graphs() for g in page.items}
            == {"source", "effect"}, "graph discovery")
    require(any(q.id == "effect_control" and q.graph == "effect"
                and q.input == "parameters" and q.parameter
                and q.kind == "parameter" and q.source == "service"
                for page in client.queues() for q in page.items), "effect queue")
    buses = {b.id: (b.graph, b.port, b.direction, b.channels)
             for page in client.buses() for b in page.items}
    require(buses == {"reference": ("source", "out", "output", 1),
                      "processed": ("effect", "out", "output", 1)}, "bus discovery")
    parameters = [p for page in client.parameters("effect") for p in page.items]
    require(len(parameters) == 1, "effect parameter count")
    gain = parameters[0]
    require(gain.input == "parameters" and gain.key == "gain" and gain.writable
            and gain.minimum == 0 and gain.maximum == 4 and gain.requested == 1,
            "effect gain contract")
    anchor(client)
    stream = client.open_stream()
    print("ready", caps.generation, stream.stream_id, instance.pid,
          instance.port, caps.clock_epoch, int(caps.sample_rate), caps.max_block,
          flush=True)
    sequence = 0
    for line in sys.stdin:
        fields = line.split()
        if fields == ["close"] or fields == ["shutdown"]:
            stream.close()
            if fields == ["shutdown"]:
                client.shutdown()
                print("shutdown", flush=True)
            else:
                print("closed", flush=True)
            return
        if fields == ["status"]:
            print("frame", anchor(client), flush=True)
            continue
        require(len(fields) == 2 and fields[0] == "set",
                "expected set VALUE, status, close or shutdown")
        value = float(fields[1])
        require(math.isfinite(value) and gain.minimum <= value <= gain.maximum,
                "invalid gain")
        earliest = anchor(client) + caps.horizon_frames // 2
        # Put the gain transition at a sine peak, not a zero crossing.
        frame = earliest + (150 - earliest) % 600
        receipt = stream.submit(Parameter("effect", "parameters", "gain",
                                          value, client.at_frame(frame)))
        sequence += 1
        outcome = receipt.outcome
        require(isinstance(outcome, Queued) and not receipt.replayed
                and receipt.generation == caps.generation
                and receipt.stream_id == stream.stream_id
                and receipt.sequence == sequence
                and outcome.clock_epoch == caps.clock_epoch
                and outcome.scheduled_frame == frame
                and outcome.adjustment_frames == 0, repr(receipt))
        print("queued", receipt.generation, receipt.stream_id, receipt.sequence,
              outcome.clock_epoch, outcome.scheduled_frame, flush=True)
    raise RuntimeError("effect input closed without explicit stream close")


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print("effect_controller:", exc, file=sys.stderr)
        print("recent status diagnostics:", json.dumps(list(TRACE)),
              file=sys.stderr)
        traceback.print_exc()
        sys.exit(1)
