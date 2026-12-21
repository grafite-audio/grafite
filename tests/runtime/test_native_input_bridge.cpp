// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/native_input.hpp"
#include "grafite/io/output_channel_router.hpp"
#include "grafite/runtime/runtime_host.hpp"
#include "../support/processing_probe.hpp"

#include <array>
#include <atomic>
#include <iostream>
#include <thread>

using namespace grafite;
using namespace grafite::daemon;

namespace {

template<class F>
void rejects(F f)
{
    bool rejected = false;
    try { f(); } catch (const std::invalid_argument&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

void binding_and_policy()
{
    const std::vector<session::AudioBinding> bindings{{{"external", ""}, {}}};
    validate_native_input_binding("external", bindings, {1});
    rejects([&] { validate_native_input_binding("other", bindings, {1}); });
    rejects([&] { validate_native_input_binding("external", bindings, {2}); });
    rejects([&] { validate_native_input_binding("external", {}, {}); });
    rejects([&] { validate_native_input_binding("external",
        {bindings[0], bindings[0]}, {1, 1}); });
    const auto normal = native_input_buffer_spec({48000, 512, 16});
    GRAFITE_CHECK(normal.target == 2400 && normal.capacity == 9600);
    const auto large = native_input_buffer_spec({8000, 4096, 16});
    GRAFITE_CHECK(large.target == 16384 && large.capacity == 65536);
    rejects([] { (void)native_input_buffer_spec({48000, 4097, 16}); });
    rejects([] { (void)native_input_buffer_spec({0, 64, 16}); });
    rejects([] { (void)native_input_buffer_spec({48000, 15, 16}); });
}

void sink_and_fifo()
{
    io::AudioRingBuffer ring(2, 4);
    io::RingBufferInputSink sink(ring);
    AudioBuffer samples(2, 6), read(2, 4), wrong(1, 6);
    for (FrameCount i = 0; i < 6; ++i) {
        samples(0, i) = static_cast<float>(i + 1);
        samples(1, i) = -samples(0, i);
    }
    sink.process_input(wrong.view(), 0);
    sink.process_input(wrong.view(), 1);
    sink.process_input(samples.view(), 7);
    sink.process_input(samples.view(), 6);
    auto stats = sink.diagnostics();
    GRAFITE_CHECK(stats.invalid_blocks == 2 && stats.received_frames == 6);
    GRAFITE_CHECK(stats.written_frames == 4 && stats.dropped_frames == 2 &&
                  stats.overflow_events == 1);
    GRAFITE_CHECK(ring.read(read.view(), 4) == 4);
    for (ChannelCount ch = 0; ch < 2; ++ch)
        for (FrameCount i = 0; i < 4; ++i)
            GRAFITE_CHECK(read(ch, i) == samples(ch, i));

    // Actual concurrent producer/consumer transfer, retained in TSan.
    constexpr FrameCount total = 4096;
    io::AudioRingBuffer threaded_ring(1, total);
    io::RingBufferInputSink threaded_sink(threaded_ring);
    std::atomic<bool> done{false};
    std::thread producer([&] {
        AudioBuffer block(1, 16);
        for (FrameCount i = 0; i < total; i += 16) {
            for (FrameCount j = 0; j < 16; ++j)
                block(0, j) = static_cast<float>(i + j);
            threaded_sink.process_input(block.view(), 16);
        }
        done.store(true, std::memory_order_release);
    });
    AudioBuffer block(1, 31);
    FrameCount consumed = 0;
    while (consumed < total) {
        const auto n = threaded_ring.read(block.view(), 31);
        for (FrameCount i = 0; i < n; ++i)
            GRAFITE_CHECK(block(0, i) == static_cast<float>(consumed + i));
        consumed += n;
        if (!n) {
            if (done.load(std::memory_order_acquire) &&
                !threaded_ring.available_read()) break;
            std::this_thread::yield();
        }
    }
    producer.join();
    stats = threaded_sink.diagnostics();
    GRAFITE_CHECK(consumed == total && stats.written_frames == total &&
                  stats.dropped_frames == 0 && stats.invalid_blocks == 0);
}

void bridge_signal()
{
    test::GainFixture fixture(0.5);
    constexpr ProcessSpec spec{48000, 64, 16};
    ExecutionDomain domain(std::move(fixture.graph).compile(spec));
    runtime::RuntimeHost host(std::move(domain),
        {{{1}, fixture.input}}, {{{1}, fixture.output}});
    io::OutputChannelRouter router(host.processor(), 1, 64,
                                   io::ChannelRouting({0, 0}));
    NativeInputBridge bridge(router, spec);
    AudioBuffer stereo(2, 64), mono(1, 64);
    std::array<AudioBufferView, 1> out{stereo.view()}, wrong{mono.view()};
    std::array<ConstAudioBufferView, 1> in{mono.view()};
    auto check_samples = [&](FrameCount n, float expected) {
        for (ChannelCount ch = 0; ch < 2; ++ch)
            for (FrameCount i = 0; i < n; ++i)
                GRAFITE_CHECK(std::abs(stereo(ch, i) - expected) < 1e-6F);
    };
    bridge.process({}, out, 64);
    check_samples(64, 0);
    GRAFITE_CHECK(host.stopped_frame_position() == 64);
    GRAFITE_CHECK(bridge.diagnostics().underflow_frames == 0 &&
                  !bridge.diagnostics().healthy());
    const auto target = bridge.buffer_spec().target;
    AudioBuffer capture(1, target);
    for (FrameCount i = 0; i < target; ++i) capture(0, i) = 0.5F;
    bridge.sink().process_input(capture.view(), target);
    bridge.process(in, out, 64);
    bridge.process({}, wrong, 64);
    bridge.process({}, out, 65);
    bridge.process({}, out, 0);
    GRAFITE_CHECK(bridge.diagnostics().pending_frames == target &&
                  bridge.diagnostics().invalid_blocks == 3 &&
                  host.stopped_frame_position() == 64);
    check_samples(64, 0);
    for (FrameCount n : {17, 64, 1, 32, 63}) {
        bridge.begin_render_batch(std::nullopt);
        bridge.process({}, out, n);
        bridge.end_render_batch();
        check_samples(n, 0.25F);
    }
    GRAFITE_CHECK(host.stopped_frame_position() == 241);
    auto stats = bridge.diagnostics();
    GRAFITE_CHECK(stats.capture.written_frames == target &&
                  stats.pending_frames < target && stats.peak_occupancy == target &&
                  stats.underflow_frames == 0 && std::abs(stats.drift_ppm) <= 300);
    for (FrameCount i = 0; i < target / 64 + 2; ++i)
        bridge.process({}, out, 64);
    check_samples(64, 0);
    stats = bridge.diagnostics();
    GRAFITE_CHECK(stats.underflow_events == 1 && stats.underflow_frames > 0 &&
                  stats.recovery_events == 0 && stats.pending_frames == 0 &&
                  !stats.healthy());
    bridge.sink().process_input(capture.view(), target);
    bridge.process({}, out, 64);
    check_samples(64, 0.25F);
    stats = bridge.diagnostics();
    GRAFITE_CHECK(stats.recovery_events == 1 && stats.underflow_events == 1);
    std::cout << "native_input_fifo_target=" << target
              << " native_input_fifo_capacity=" << bridge.buffer_spec().capacity
              << " native_input_constant_output=0.25"
              << " native_input_underflow_events=" << stats.underflow_events
              << " native_input_underflow_frames=" << stats.underflow_frames
              << " native_input_recoveries=" << stats.recovery_events << '\n';

    NativeInputBridge clean(router, spec);
    clean.sink().process_input(capture.view(), target);
    clean.process({}, out, 64);
    check_samples(64, 0.25F);
    GRAFITE_CHECK(clean.diagnostics().healthy());
    AudioBuffer excessive(1, clean.buffer_spec().capacity);
    const auto pending = clean.diagnostics().pending_frames;
    clean.sink().process_input(excessive.view(), clean.buffer_spec().capacity);
    GRAFITE_CHECK(clean.diagnostics().capture.dropped_frames == pending &&
                  !clean.diagnostics().healthy());
}

struct FakeStream {
    std::vector<int>& log;
    int id;
    bool fail_start = false, fail_stop = false;
    ~FakeStream() { log.push_back(30 + id); }
    void start() {
        log.push_back(10 + id);
        if (fail_start) throw std::runtime_error("start");
    }
    void stop() {
        log.push_back(20 + id);
        if (fail_stop) throw std::runtime_error("stop");
    }
};

void lifetime()
{
    using Driver = CapturePlaybackDriver<FakeStream, FakeStream>;
    for (int failure : {0, 1, 2, 3, 4}) {
        test::GainFixture fixture(0.5);
        ExecutionDomain domain(std::move(fixture.graph).compile(test::probe_spec));
        runtime::RuntimeHost host(std::move(domain),
            {{{1}, fixture.input}}, {{{1}, fixture.output}});
        std::vector<int> log;
        log.reserve(8);
        bool threw = false;
        {
            auto capture = std::unique_ptr<FakeStream>(
                new FakeStream{log, 1, failure == 1, failure == 4});
            auto playback = std::unique_ptr<FakeStream>(
                new FakeStream{log, 2, failure == 2, failure == 3});
            runtime::RuntimeSession<Driver> session(host,
                std::make_unique<Driver>(std::move(capture), std::move(playback)));
            try { session.start(); session.stop(); }
            catch (const std::runtime_error&) { threw = true; }
            GRAFITE_CHECK(session.state() == (failure ?
                runtime::SessionState::failed : runtime::SessionState::stopped));
        }
        GRAFITE_CHECK(threw == (failure != 0));
        const std::vector<int> normal{11, 12, 22, 21, 32, 31};
        const std::vector<int> capture_start_failure{11, 32, 31};
        const std::vector<int> playback_start_failure{11, 12, 32, 31};
        const std::vector<int> playback_stop_failure{11, 12, 22, 32, 31};
        GRAFITE_CHECK(log == (failure == 1 ? capture_start_failure :
            failure == 2 ? playback_start_failure :
            failure == 3 ? playback_stop_failure : normal));
        GRAFITE_CHECK(host.stopped_frame_position() == 0);
    }
    CaptureProgress progress;
    const auto t = CaptureProgress::Clock::time_point{};
    using namespace std::chrono_literals;
    GRAFITE_CHECK(!progress.stalled(0, t));
    GRAFITE_CHECK(!progress.stalled(0, t + 1s));
    GRAFITE_CHECK(progress.stalled(0, t + 2s));
    GRAFITE_CHECK(!progress.stalled(100, t + 2s));
    GRAFITE_CHECK(!progress.stalled(100, t + 3s));
    GRAFITE_CHECK(progress.stalled(99, t + 3s));
    GRAFITE_CHECK(progress.stalled(100, t + 4s));
}

} // namespace

int main()
{
    binding_and_policy();
    sink_and_fifo();
    bridge_signal();
    lifetime();
}
