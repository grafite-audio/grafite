// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/session_runtime.hpp"

#include <array>
#include <stdexcept>
#include <string>

namespace {
using grafite::daemon::SessionRuntime;

template<class Function>
void reject(Function fn, const std::string& message)
{
    try {
        fn();
    } catch (const std::invalid_argument& error) {
        GRAFITE_CHECK(std::string(error.what()).find(message) != std::string::npos);
        return;
    }
    GRAFITE_CHECK(false);
}
}  // namespace

int main(int argc, char** argv)
{
    GRAFITE_CHECK(argc == 2);
    const std::string path(argv[1]);
    {
        SessionRuntime s(path);
        GRAFITE_CHECK(s.midi.count("keyboard") == 1);
        GRAFITE_CHECK(s.native_midi.empty());
        GRAFITE_CHECK(s.parameters.count("parameter_control") == 1);
    }
    {
        // Ownership is testable without opening a native device.
        SessionRuntime s(path, {{"keyboard", 7}});
        GRAFITE_CHECK(s.native_bindings.at("keyboard") == 7);
        GRAFITE_CHECK(s.native_midi.count("keyboard") == 1);
        GRAFITE_CHECK(s.midi.count("keyboard") == 0);
        GRAFITE_CHECK(s.parameters.count("parameter_control") == 1);

        // Simulate native and service producers through their actual
        // adapters, with an explicit clock anchor and offline processing.
        // Both event families must reach the DSP on their own queues.
        const auto frames = s.definition.processing.max_block_size;
        grafite::AudioBuffer audio(2, frames);
        std::array<grafite::AudioBufferView, 1> outputs{audio.view()};
        auto& processor = s.host().processor();
        processor.begin_render_batch(grafite::io::HostTime{1000000000});
        processor.process({}, outputs, frames);
        processor.end_render_batch();
        const auto anchor = s.host().clock().snapshot();
        GRAFITE_CHECK(anchor && anchor->frame == 0);
        const std::array<std::uint8_t, 3> note{0x90, 69, 100};
        GRAFITE_CHECK(s.native_midi.at("keyboard")->submit(anchor->host_time,
            note) == grafite::io::MidiSubmitResult::accepted);
        const auto& d = s.built.resolved.parameter(
            {"voice", "parameters", "master_gain"});
        GRAFITE_CHECK(s.parameters.at("parameter_control")->submit_frame(
            3 * static_cast<grafite::FrameIndex>(frames), d.id, 0.125) ==
            grafite::io::ParameterSubmitResult::accepted);
        bool audible = false;
        for (unsigned block = 1; block <= 8; ++block) {
            processor.process({}, outputs, frames);
            for (grafite::FrameCount i = 0; i < frames; ++i)
                audible = audible || audio.view()(0, i) != 0;
        }
        GRAFITE_CHECK(audible);
        const auto& queues = s.built.runtime.event_queues;
        GRAFITE_CHECK(queues.at("keyboard")->stats().delivered == 1);
        GRAFITE_CHECK(queues.at("keyboard")->stats().late == 0);
        GRAFITE_CHECK(queues.at("keyboard")->stats().dropped == 0);
        GRAFITE_CHECK(queues.at("parameter_control")->stats().delivered == 2);
        GRAFITE_CHECK(queues.at("parameter_control")->stats().dropped == 0);
    }
    reject([&] { SessionRuntime s(path, {{"missing", 0}}); },
           "Unknown MIDI source queue");
    reject([&] { SessionRuntime s(path, {{"parameter_control", 0}}); },
           "Native MIDI requires a MIDI-only queue");
    return 0;
}
