// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// GRAFITE is designed as a flexible foundation for building modular,
// reusable, and interoperable audio applications and processing components.
//
// Copyright (c) 2026 GRAFITE contributors.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
// This file is part of GRAFITE and is distributed under the terms of the
// GNU Lesser General Public License. See the LICENSE file for details.
// =============================================================================

#include "service.hpp"
#include "synth_runtime.hpp"
#include "null_driver.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace grafite::app::synth {

int self_test()
{
    Options o;
    SynthRuntime synth(o);
    auto& instrument = synth.instrument(1);
    instrument.schedule_demo(o.channel, o.gain);
    PanicProcessor emergency(synth);
    Meter meter(emergency);
    RuntimeSession<NullDriver> session(*synth.host,
        std::make_unique<NullDriver>(meter, 2, block, rate, false));
    session.start();
    constexpr FrameIndex frames = 48000;
    for (FrameIndex pos = 0; pos < frames;) {
        const auto n = static_cast<FrameCount>(
            std::min<FrameIndex>(block, frames - pos));
        session.driver().render(n);
        pos += n;
    }
    session.stop();
    const auto& state = instrument.state();
    const auto m = synth.midi_stats();
    const auto p = synth.parameter_stats();
    const auto out = session.driver().output();
    bool quiet = true;
    const auto last = frames % block;
    for (ChannelCount ch = 0; ch < out.channels(); ++ch)
        for (FrameCount i = 0; i < last; ++i)
            quiet = quiet && out(ch, i) == 0;
    const bool idle = std::all_of(state.voices.begin(), state.voices.end(),
        [](const auto& voice) { return voice.phase == dsp::VoicePhase::idle; });
    const auto target = [&](ParameterId id, double value) {
        return std::any_of(state.parameters.begin(), state.parameters.end(),
            [&](const auto& x) { return x.id == id && x.target == value; });
    };
    if (synth.host->stopped_frame_position() != frames ||
        state.frame_end != frames || !idle || state.active_tails ||
        state.pending_transitions || state.stolen_debt ||
        !target(filter_cutoff_id, 3000) ||
        !target(dsp::PolyphonicVoiceNode::master_gain_id, o.gain * 0.5) ||
        meter.finite != 2 * frames || meter.nonfinite || !meter.sum || !quiet ||
        m.delivered != 4 || p.delivered != 2 || m.late || m.dropped ||
        p.late || p.dropped)
        throw std::runtime_error("grafite_synth offline self-test failed");
    std::cout << "grafite_synth self-test PASS frames=" << frames
              << " midi_delivered=" << m.delivered
              << " parameter_delivered=" << p.delivered
              << " peak=" << meter.peak << " final_idle=1\n";
    return 0;
}

// Check actual sample routing, not just resource metadata. Compare the
// mixed native output against the two graph-owned diagnostic views while
// the synchronous test driver is the sole processing owner.
int self_test_multigraph()
{
    Options o;
    o.instruments = 2;
    SynthRuntime synth(o);
    auto& a = synth.instrument(1);
    auto& b = synth.instrument(2);
    a.schedule_note(0, 60, 100);
    a.schedule_note(12000, 60, 0);
    b.schedule_note(6000, 67, 100);
    b.schedule_note(18000, 67, 0);
    a.schedule_parameter(100, filter_cutoff_id, 2000);
    b.schedule_parameter(100, filter_cutoff_id, 500);
    const auto av = synth.host->diagnostic_audio(a.output_address());
    const auto bv = synth.host->diagnostic_audio(b.output_address());
    PanicProcessor emergency(synth);
    Meter meter(emergency);
    RuntimeSession<NullDriver> session(*synth.host,
        std::make_unique<NullDriver>(meter, 2, block, rate, false));
    session.start();
    constexpr FrameIndex frames = 48000;
    bool first_only = false, both = false, second_only = false;
    for (FrameIndex pos = 0; pos < frames;) {
        const auto n = static_cast<FrameCount>(std::min<FrameIndex>(block, frames - pos));
        session.driver().render(n);
        const auto out = session.driver().output();
        for (ChannelCount ch = 0; ch < out.channels(); ++ch)
            for (FrameCount i = 0; i < n; ++i) {
                const auto x = av(ch, i), y = bv(ch, i);
                if (std::abs(out(ch, i) - (x + y) * 0.5F) > 1e-7F)
                    throw std::runtime_error("Invalid multigraph mixer sample");
                first_only = first_only || (x != 0 && y == 0 && pos + i < 6000);
                both = both || (x != 0 && y != 0 && pos + i < 12000);
                second_only = second_only || (x == 0 && y != 0 && pos + i >= 12000);
            }
        pos += n;
    }
    session.stop();
    const auto check = [&](InstrumentRuntime& resource, double cutoff) {
        const auto& state = resource.state();
        const auto m = resource.midi_stats(), p = resource.parameter_stats();
        return state.frame_end == frames &&
            std::all_of(state.voices.begin(), state.voices.end(),
                        [](const auto& v) { return v.phase == dsp::VoicePhase::idle; }) &&
            std::any_of(state.parameters.begin(), state.parameters.end(),
                        [&](const auto& x) { return x.id == filter_cutoff_id && x.target == cutoff; }) &&
            !state.active_tails && !state.pending_transitions &&
            m.delivered == 2 && p.delivered == 1 && !m.late && !m.dropped &&
            !p.late && !p.dropped;
    };
    if (synth.host->graph_count() != 3 ||
        synth.host->stopped_frame_position() != frames ||
        !first_only || !both || !second_only || !check(a, 2000) ||
        !check(b, 500) || meter.nonfinite || !meter.sum)
        throw std::runtime_error("grafite_synth multigraph self-test failed");
    std::cout << "grafite_synth multigraph self-test PASS instruments=2 graphs=3 frames="
              << frames << " midi_delivered=4 parameter_delivered=2 peak="
              << meter.peak << " mixer_verified=1 final_idle=1\n";
    return 0;
}

}  // namespace grafite::app::synth
