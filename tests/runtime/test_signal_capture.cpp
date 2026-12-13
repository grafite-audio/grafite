// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/session_runtime.hpp"
#include "../../apps/grafited/session_null_driver.hpp"
#include "../../apps/grafited/signal_capture.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <thread>

using namespace grafite;
using daemon::SessionRuntime;
using daemon::SignalCapture;

namespace {
template<class Exception, class F>
void reject(F fn)
{
    try { fn(); }
    catch (const Exception&) { return; }
    GRAFITE_CHECK(false);
}

void deterministic(const std::string& path)
{
    SessionRuntime s(path);
    auto& host = s.host();
    GRAFITE_CHECK(s.outputs == std::vector<ChannelCount>({1, 1}));
    auto& inner = host.processor();
    reject<std::invalid_argument>([&] { SignalCapture c(host, inner, s.outputs, 0); });
    reject<std::invalid_argument>([&] { SignalCapture c(host, inner, {}, 1); });
    reject<std::invalid_argument>([&] {
        SignalCapture c(host, inner, s.outputs,
                        std::numeric_limits<FrameCount>::max());
    });
    SignalCapture c(host, inner, s.outputs, 12000);
    AudioBuffer a(1, 512), b(1, 512);
    std::array<AudioBufferView, 2> out{a.view(), b.view()};
    c.process({}, out, 0);
    for (unsigned i = 0; i < 24; ++i) c.process({}, out, 512);
    GRAFITE_CHECK(c.captured_frames() == 12000 && c.invalid_blocks() == 0);
    GRAFITE_CHECK(host.stopped_frame_position() == 12288);
    double sum = 0;
    const auto data = c.samples();
    for (std::size_t i = 0; i < data.size(); i += 2) {
        GRAFITE_CHECK(std::isfinite(data[i]) && data[i] == data[i + 1]);
        sum += double(data[i]) * data[i];
    }
    GRAFITE_CHECK_NEAR(std::sqrt(sum / 12000), 0.25 / std::sqrt(2.0), 1e-6);
    const auto first = data[2];
    c.process({}, out, 512);
    GRAFITE_CHECK(c.samples()[2] == first && c.samples().size() == 24000);
    c.process({}, out, 513);
    GRAFITE_CHECK(c.invalid_blocks() == 1);
}

// Deliberately inject anomalous raw samples after a real accepted block.
// The diagnostic must not silently quantize, clip or replace them.
class AnomalousOutput final : public io::AudioProcessor {
public:
    explicit AnomalousOutput(io::AudioProcessor& inner) : inner_(inner) {}

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        inner_.process(inputs, outputs, frames);
        if (frames && frames <= 512) {
            outputs[0](0, 0) = std::numeric_limits<Sample>::quiet_NaN();
            outputs[1](0, 0) = 2.0F;
        }
    }

private:
    io::AudioProcessor& inner_;
};

void partial_and_invalid(const std::string& path)
{
    SessionRuntime s(path);
    auto& host = s.host();
    AnomalousOutput source(host.processor());
    SignalCapture c(host, source, s.outputs, 1000);
    AudioBuffer a(1, 512), b(1, 512);
    std::array<AudioBufferView, 2> out{a.view(), b.view()};
    c.process({}, out, 17);
    GRAFITE_CHECK(c.captured_frames() == 17 && c.samples().size() == 34);
    GRAFITE_CHECK(std::isnan(c.samples()[0]) && c.samples()[1] == 2.0F);
    GRAFITE_CHECK(std::isnan(a(0, 0)) && b(0, 0) == 2.0F);
    reject<std::invalid_argument>([&] { c.write("unused", {"only_one"}); });
    c.process({}, out, 513);
    c.process({}, out, 1);
    GRAFITE_CHECK(c.invalid_blocks() == 1 && c.captured_frames() == 17);
    GRAFITE_CHECK(host.stopped_frame_position() == 18);
}

void threaded(const std::string& path)
{
    SessionRuntime s(path);
    auto& host = s.host();
    SignalCapture c(host, host.processor(), s.outputs, 600);
    runtime::RuntimeSession<daemon::SessionNullDriver> run(host,
        std::make_unique<daemon::SessionNullDriver>(
            c, s.inputs, s.outputs, s.definition.processing));
    run.start();
    reject<std::logic_error>([&] { (void)c.samples(); });
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(5);
    bool advanced = false;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto anchor = host.clock().snapshot();
        if (anchor && anchor->frame >= 1024) { advanced = true; break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    run.stop();
    GRAFITE_CHECK(advanced && c.invalid_blocks() == 0);
    GRAFITE_CHECK(c.captured_frames() == 600 && c.samples().size() == 1200);
}
} // namespace

int main(int argc, char** argv)
{
    GRAFITE_CHECK(argc == 2);
    deterministic(argv[1]);
    partial_and_invalid(argv[1]);
    threaded(argv[1]);
}
