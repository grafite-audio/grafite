// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "grafite/io/output_channel_router.hpp"
#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset.hpp"
#include "grafite/session/session_file.hpp"

namespace sess = grafite::session;
using namespace grafite;

namespace {

constexpr FrameCount total = 4096;
constexpr FrameCount note_on = 17;
constexpr FrameCount note_off = 2000;
constexpr FrameCount kill = 3001;

struct Driver {
    Driver(io::AudioProcessor& inner, FrameCount block, ChannelCount channels)
        : inner(inner), block(block), audio(channels, block) {}
    void start() {}
    void stop() {}
    io::AudioProcessor& inner;
    FrameCount block;
    AudioBuffer audio;
    void render()
    {
        const std::array<ConstAudioBufferView, 0> in{};
        std::array<AudioBufferView, 1> out{audio.view()};
        inner.process(in, out, block);
    }
};

std::vector<Sample> render(FrameCount block, unsigned isolated = 0,
                           bool change = false, bool stereo = false)
{
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    auto d = sess::load_session(
        "examples/instruments/subtractive/subtractive.session.json",
        catalog.registry());
    for (auto& m : d.graphs.at(0).modules) {
        for (unsigned i = 1; i <= 3; ++i) {
            if (isolated && isolated != i &&
                m.identity.id == "level" + std::to_string(i))
                m.config["initial_gain"] = 0.0;
        }
    }

    const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());
    auto built = builder.build(d);
    GRAFITE_CHECK(built.resolved.event_input_capabilities({"voice", "midi"})
                  == event::InputCapabilities{true, false});
    auto& notes = *built.runtime.event_queues.at("keyboard");
    GRAFITE_CHECK(notes.submit(note_on, event::MidiEvent::make(0, 0x90, 69, 100))
                  == event::SubmitResult::accepted);
    GRAFITE_CHECK(notes.submit(note_off, event::MidiEvent::make(0, 0x80, 69, 0))
                  == event::SubmitResult::accepted);
    GRAFITE_CHECK(notes.submit(kill, event::MidiEvent::make(0, 0xb0, 120, 0))
                  == event::SubmitResult::accepted);
    const auto& level = built.resolved.parameter({"voice", "level2", "gain"});
    if (change) {
        GRAFITE_CHECK(built.runtime.event_queues.at("level2_control")->submit(
            1024, event::ParameterEvent::make(0, level.id, 0.0))
            == event::SubmitResult::accepted);
    }
    auto& host = *built.runtime.host;
    io::OutputChannelRouter router(host.processor(), 1, block,
                                   io::ChannelRouting({0, 0}));
    io::AudioProcessor& processor = stereo ?
        static_cast<io::AudioProcessor&>(router) : host.processor();
    runtime::RuntimeSession<Driver> run(
        host, std::make_unique<Driver>(processor, block, stereo ? 2 : 1));
    std::vector<Sample> result;
    result.reserve(total);
    run.start();
    for (FrameCount n = 0; n < total; n += block) {
        run.driver().render();
        const auto audio = run.driver().audio.view();
        for (FrameCount i = 0; i < block; ++i) {
            if (stereo) GRAFITE_CHECK(audio(0, i) == audio(1, i));
            result.push_back(audio(0, i));
        }
    }
    run.stop();
    GRAFITE_CHECK(host.stopped_frame_position() == total);
    GRAFITE_CHECK(router.invalid_blocks() == 0);
    if (change) {
        bool found = false;
        for (const auto& value : sess::capture_applied_state(built)) {
            if (value.graph == "voice" && value.input == "level2" &&
                value.parameter == "gain") {
                GRAFITE_CHECK(value.value == 0.0);
                found = true;
            }
        }
        GRAFITE_CHECK(found);
    }
    return result;
}

void check_instrument()
{
    const auto mix = render(512);
    const auto small = render(64);
    const auto a = render(512, 1);
    const auto b = render(512, 2);
    const auto c = render(512, 3);
    const auto changed = render(512, 0, true);
    GRAFITE_CHECK(render(512, 0, true, true) == changed);
    GRAFITE_CHECK(render(64, 0, false, true) == small);
    std::array<double, 3> energy{};
    double difference = 0;
    for (FrameCount n = 0; n < total; ++n) {
        GRAFITE_CHECK(std::isfinite(mix[n]));
        GRAFITE_CHECK(std::abs(mix[n]) < 0.2);
        GRAFITE_CHECK_NEAR(mix[n], small[n], 1e-6);
        GRAFITE_CHECK_NEAR(mix[n],
                           static_cast<double>(a[n]) + b[n] + c[n], 1e-6);
        if (n < note_on || n >= kill) {
            GRAFITE_CHECK(mix[n] == 0);
            GRAFITE_CHECK(changed[n] == 0);
        }
        if (n < 1024)
            GRAFITE_CHECK_NEAR(mix[n], changed[n], 1e-7);
        else
            difference += std::abs(mix[n] - changed[n]);
        energy[0] += std::abs(a[n]);
        energy[1] += std::abs(b[n]);
        energy[2] += std::abs(c[n]);
    }
    for (double value : energy)
        GRAFITE_CHECK(value > 0.001);
    GRAFITE_CHECK(difference > 0.001);
}

} // namespace

int main()
{
    check_instrument();
    return 0;
}
