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

#include "../support/check.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/core/composite_node.hpp"
#include "grafite/dsp/adsr.hpp"
#include "grafite/dsp/control_math.hpp"
#include "grafite/dsp/oscillator.hpp"
#include "grafite/dsp/polyphonic_voice.hpp"
#include "grafite/dsp/state_variable_filter.hpp"
#include "grafite/dsp/vca.hpp"

using namespace grafite;
using namespace grafite::dsp;
using event::MidiEvent;

namespace {

void test_allocator()
{
    VoiceAllocator a(2);
    GRAFITE_CHECK(a.note_on(60, 100) == 0);
    GRAFITE_CHECK(a.note_on(64, 100) == 1);
    GRAFITE_CHECK(a.note_on(60, 110) == 0); // steal oldest pressed occurrence
    a.note_off(60); // stale
    GRAFITE_CHECK(a.voice(0).pressed && a.voice(0).velocity == 110);
    a.note_off(60);
    GRAFITE_CHECK(a.voice(0).phase == VoicePhase::releasing);
    GRAFITE_CHECK(a.note_on(67, 100) == 0); // prefer releasing
    GRAFITE_CHECK(a.take_reset(0) && !a.take_reset(0));
    a.set_sustain(true);
    a.note_off(67);
    GRAFITE_CHECK(a.voice(0).phase == VoicePhase::active && !a.voice(0).pressed);
    a.set_sustain(false);
    GRAFITE_CHECK(a.voice(0).phase == VoicePhase::releasing);
    a.complete_release(0);
    GRAFITE_CHECK(a.voice(0).phase == VoicePhase::idle);
    GRAFITE_CHECK(a.note_on(64, 127) == 0); // repeated without stealing
    a.note_off(64);
    GRAFITE_CHECK(a.voice(1).phase == VoicePhase::releasing && a.voice(0).pressed);
    a.set_sustain(true);
    a.all_notes_off();
    GRAFITE_CHECK(a.voice(0).phase == VoicePhase::active && !a.voice(0).pressed);
    a.all_sound_off();
    GRAFITE_CHECK(a.sustain() && a.voice(0).phase == VoicePhase::idle);
    a.reset();
    GRAFITE_CHECK(!a.sustain());
    VoiceAllocator one(1);
    for (unsigned i = 0; i < VoiceAllocator::max_pending_per_note; ++i) {
        GRAFITE_CHECK(one.note_on(60, 127) == 0);
    }
    GRAFITE_CHECK(!one.note_on(60, 127));
    one.note_off(60);
    GRAFITE_CHECK(one.note_on(60, 127) == 0);
}

// A deliberately simple voice, distinct from the oscillator/filter graph:
// output = envelope * velocity, so allocation and exact release are visible.
void amplitude_voice(Graph& g, const VoiceGraphPorts& p)
{
    auto& env = g.add_node<AdsrNode>(AdsrSpec{0, 0, 1, 0.004});
    auto& amp = g.add_node<ControlMathNode>(ControlOperation::multiply);
    g.connect(p.gate, env, AudioInputIndex{0});
    g.connect(env, AudioOutputIndex{0}, amp, AudioInputIndex{0});
    g.connect(p.velocity, amp, AudioInputIndex{1});
    g.connect(amp, AudioOutputIndex{0}, p.audio);
    g.connect(env, AudioOutputIndex{1}, p.complete);
}

void test_exact_lifecycle()
{
    Graph g;
    const auto midi = g.add_event_input("MIDI");
    const auto output = g.add_audio_output("Audio", 1);
    auto& poly = g.add_node<PolyphonicVoiceNode>(amplitude_voice, 2, 1, 0, 1);
    g.connect(midi, poly, EventInputIndex{0});
    g.connect(poly, AudioOutputIndex{0}, output);
    Engine engine(std::move(g).compile({1000, 16, 16}));
    auto events = engine.event_input_buffer(midi);
    auto push = [&](FrameCount f, unsigned s, unsigned a, unsigned b) {
        const bool ok = events.push(MidiEvent::make(f, s, a, b));
        GRAFITE_CHECK(ok); (void)ok;
    };
    push(0, 0x90, 60, 127);
    push(1, 0x90, 64, 127);
    push(2, 0x80, 60, 0); // release reaches zero at sample 5
    push(6, 0x90, 67, 127); // must reuse completed idle slot
    push(7, 0xb0, 64, 127);
    push(8, 0x90, 67, 0);
    push(9, 0xb0, 121, 0);
    push(10, 0xb0, 120, 0);
    push(10, 0x90, 69, 127); // same-sample restart
    push(11, 0x91, 80, 127); // wrong channel
    engine.process(12);
    auto out = engine.audio_output_buffer(output);
    const Sample expected[]{0.5F, 1, 0.875F, 0.75F, 0.625F, 0.5F,
                            1, 1, 1, 0.875F, 0.5F, 0.5F};
    for (FrameCount i = 0; i < 12; ++i) GRAFITE_CHECK(out(0, i) == expected[i]);
    GRAFITE_CHECK(poly.allocator().voice(0).note == 69);
    GRAFITE_CHECK(poly.allocator().voice(1).phase == VoicePhase::idle);
    engine.clear_event_inputs();
    engine.process(0);
    GRAFITE_CHECK(poly.allocator().voice(0).pressed);
    engine.reset();
    engine.process(4);
    for (FrameCount i = 0; i < 4; ++i) GRAFITE_CHECK(out(0, i) == 0);
}

void synth_voice(Graph& g, const VoiceGraphPorts& p)
{
    auto& osc = g.add_node<OscillatorNode>(2, Waveform::saw);
    auto& filter = g.add_node<StateVariableFilterNode>(
        2, SvfSpec{FilterMode::lowpass, 1000, 0.707});
    auto& env = g.add_node<AdsrNode>(AdsrSpec{0.002, 0.003, 0.8, 0.004});
    auto& amp = g.add_node<ControlMathNode>(ControlOperation::multiply);
    auto& vca = g.add_node<VcaNode>(2);
    auto& cutoff = g.add_node<ControlMathNode>(ControlOperation::add, 800);
    g.connect(p.frequency, osc, AudioInputIndex{0});
    g.connect(osc, AudioOutputIndex{0}, filter, AudioInputIndex{0});
    g.connect(p.wheel, cutoff, AudioInputIndex{0});
    g.connect(cutoff, AudioOutputIndex{0}, filter, AudioInputIndex{1});
    g.connect(p.gate, env, AudioInputIndex{0});
    g.connect(env, AudioOutputIndex{0}, amp, AudioInputIndex{0});
    g.connect(p.velocity, amp, AudioInputIndex{1});
    g.connect(filter, AudioOutputIndex{0}, vca, AudioInputIndex{0});
    g.connect(amp, AudioOutputIndex{0}, vca, AudioInputIndex{1});
    g.connect(vca, AudioOutputIndex{0}, p.audio);
    g.connect(env, AudioOutputIndex{1}, p.complete);
}

std::vector<Sample> render(FrameCount block, double steal_seconds = 0,
                           VoiceOverlapSpec overlap = {})
{
    Graph g;
    const auto midi = g.add_event_input("MIDI");
    const auto output = g.add_audio_output("Stereo", 2);
    auto& poly = g.add_node<PolyphonicVoiceNode>(synth_voice, 2, 2, 0, 0.2,
        2, std::vector<VoiceParameterBus>{}, 0, VoiceMix::capacity, steal_seconds, overlap);
    g.connect(midi, poly, EventInputIndex{0});
    g.connect(poly, AudioOutputIndex{0}, output);
    Engine engine(std::move(g).compile({8000, 64, 16}));
    const auto out = engine.audio_output_buffer(output);
    const std::vector<event::Event> score{
        MidiEvent::make(0, 0x90, 60, 127),
        MidiEvent::make(19, 0x90, 64, 100),
        MidiEvent::make(33, 0xb0, 1, 127),
        MidiEvent::make(41, 0xe0, 127, 127),
        MidiEvent::make(65, 0x90, 60, 100),
        MidiEvent::make(68, 0x80, 60, 0),
        MidiEvent::make(81, 0xb0, 64, 127),
        MidiEvent::make(96, 0x80, 64, 0),
        MidiEvent::make(103, 0x80, 60, 0),
        MidiEvent::make(111, 0xb0, 121, 0),
        MidiEvent::make(143, 0x90, 67, 90),
        MidiEvent::make(170, 0xb0, 123, 0)
    };
    std::vector<Sample> samples;
    for (FrameIndex pos = 0; pos < 256;) {
        const auto n = std::min<FrameCount>(block, 256 - pos);
        engine.clear_event_inputs();
        auto events = engine.event_input_buffer(midi);
        for (const auto& e : score) {
            if (e.frame_offset() >= pos && e.frame_offset() < pos + n) {
                const bool ok = events.push(e.with_frame_offset(e.frame_offset()-pos));
                GRAFITE_CHECK(ok); (void)ok;
            }
        }
        engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            GRAFITE_CHECK(std::isfinite(out(0, i)) && out(0, i) == out(1, i));
            samples.push_back(out(0, i));
        }
        pos += n;
    }
    GRAFITE_CHECK(poly.allocator().voice(0).phase == VoicePhase::idle);
    GRAFITE_CHECK(poly.allocator().voice(1).phase == VoicePhase::idle);
    double energy = 0;
    for (auto x : samples) energy += x*x;
    GRAFITE_CHECK(energy > 0.001 && samples.back() == 0);
    return samples;
}

// Keep these quantitative checks active in Release too.
void near(double actual, double expected)
{
    GRAFITE_CHECK(std::isfinite(actual) && std::abs(actual - expected) < 1e-6);
}

struct TransitionResult {
    std::vector<Sample> samples;
    std::uint64_t transitions = 0;
};

TransitionResult transition_render(FrameCount block, double seconds,
                                   const std::vector<event::Event>& score)
{
    Graph g;
    auto midi = g.add_event_input("MIDI");
    auto output = g.add_audio_output("Audio", 1);
    auto& poly = g.add_node<PolyphonicVoiceNode>(amplitude_voice, 1, 1, 0, 1,
        2, std::vector<VoiceParameterBus>{}, 0, VoiceMix::capacity, seconds);
    g.connect(midi, poly, PolyphonicVoiceNode::midi_input);
    g.connect(poly, AudioOutputIndex{0}, output);
    Engine engine(std::move(g).compile({1000, 32, 32}));
    const auto out = engine.audio_output_buffer(output);
    TransitionResult result;
    for (FrameCount pos = 0; pos < 32;) {
        const auto n = std::min(block, 32 - pos);
        engine.clear_event_inputs();
        for (const auto& e : score)
            if (e.frame_offset() >= pos && e.frame_offset() < pos + n)
                GRAFITE_CHECK(engine.event_input_buffer(midi).push(
                    e.with_frame_offset(e.frame_offset() - pos)));
        engine.process(n);
        for (FrameCount j = 0; j < n; ++j) {
            GRAFITE_CHECK(std::isfinite(out(0,j)));
            result.samples.push_back(out(0,j));
        }
        pos += n;
    }
    GRAFITE_CHECK(poly.allocator().voice(0).phase == VoicePhase::idle);
    GRAFITE_CHECK(!poly.allocator().pending_stolen_notes());
    GRAFITE_CHECK(!poly.pending_transitions());
    result.transitions = poly.steal_transitions();
    engine.clear_event_inputs();
    engine.reset();
    GRAFITE_CHECK(!poly.steal_transitions() && !poly.pending_transitions());
    engine.process(1);
    near(out(0,0), 0);
    return result;
}

void test_transitions()
{
    const std::vector<event::Event> score{
        MidiEvent::make(0, 0x90, 60, 127),
        MidiEvent::make(2, 0x90, 64, 63),
        MidiEvent::make(3, 0x80, 60, 0),
        MidiEvent::make(4, 0x90, 67, 127),
        MidiEvent::make(4, 0x90, 69, 31),
        MidiEvent::make(5, 0x80, 64, 0),
        MidiEvent::make(5, 0x80, 67, 0),
        MidiEvent::make(6, 0xb0, 64, 127),
        MidiEvent::make(6, 0x80, 69, 0),
        MidiEvent::make(9, 0xb0, 64, 0),
        MidiEvent::make(10, 0x90, 72, 63),
        MidiEvent::make(11, 0xb0, 120, 0),
        MidiEvent::make(12, 0x90, 74, 127),
        MidiEvent::make(13, 0x80, 74, 0)
    };
    const auto hard = transition_render(32, 0, score);
    const auto soft = transition_render(32, 0.004, score);
    const auto& a = soft.samples;
    const double v = 63.0 / 127;
    const double q = 31.0 / 127;
    near(a[0], 1);
    near(a[1], 1);
    near(a[2], a[1]); // no step at the stealing boundary
    near(hard.samples[2], v);
    GRAFITE_CHECK(std::abs(a[2] - a[1]) < std::abs(hard.samples[2] - hard.samples[1]));
    near(a[3], (2 + v) / 3);
    near(a[4], a[3]); // restart from the actual blended sample
    near(a[5], (2 * a[4] + q) / 3);
    near(a[7], q);
    near(a[8], q); // sustain
    near(a[9], 0.75 * q);
    near(a[10], a[9]); // stealing a releasing voice
    near(a[11], 0); // kill also clears the transition
    near(a[12], 1);
    near(a[13], 0.75);
    near(a[16], 0);
    near(a.back(), 0);
    GRAFITE_CHECK(soft.transitions == 3 && hard.transitions == 0);
    GRAFITE_CHECK(a == transition_render(3, 0.004, score).samples);
    GRAFITE_CHECK(a == transition_render(1, 0.004, score).samples);

    // A release can finish before the blend. The bounded residual must
    // drain even while the allocator reports idle, without a new graph.
    const std::vector<event::Event> tail{
        MidiEvent::make(0, 0x90, 60, 127),
        MidiEvent::make(2, 0x90, 64, 63),
        MidiEvent::make(3, 0x80, 60, 0),
        MidiEvent::make(3, 0x80, 64, 0)
    };
    const auto t = transition_render(32, 0.008, tail);
    near(t.samples[6], 3.0 / 7);
    near(t.samples[8], 1.0 / 7);
    near(t.samples[9], 0);
    GRAFITE_CHECK(t.samples == transition_render(1, 0.008, tail).samples);

    // Reuse an idle slot while its residual is still audible.
    auto reuse = tail;
    reuse.push_back(MidiEvent::make(7, 0x90, 67, 127));
    reuse.push_back(MidiEvent::make(17, 0x80, 67, 0));
    const auto u = transition_render(32, 0.008, reuse);
    near(u.samples[7], u.samples[6]);
    near(u.samples[14], 1);
    GRAFITE_CHECK(u.transitions == 2);
    GRAFITE_CHECK(u.samples == transition_render(1, 0.008, reuse).samples);

    // Same-offset assignments before any sample must not fade in.
    const std::vector<event::Event> simultaneous{
        MidiEvent::make(0, 0x90, 60, 127),
        MidiEvent::make(0, 0x90, 64, 63),
        MidiEvent::make(1, 0x80, 60, 0),
        MidiEvent::make(2, 0x80, 64, 0)
    };
    const auto z = transition_render(32, 0.004, simultaneous);
    near(z.samples[0], v);
    GRAFITE_CHECK(z.transitions == 0);
}

// A stateful, deterministic voice: each sample proves whether the old
// child continued processing or was reset/held at its previous sample.
class PhaseProbe final : public Node {
public:
    PhaseProbe()
    {
        (void)add_audio_input(1); // gate
        (void)add_audio_input(1); // velocity
        (void)add_audio_output(1); // audio
        (void)add_audio_output(1); // complete
    }
    void prepare(const ProcessSpec&) override { reset(); }
    void reset() noexcept override { phase_ = 0; }
    bool supports_realtime_reset() const noexcept override { return true; }
    void process(const ProcessContext& context) noexcept override
    {
        const auto gate = context.audio_input(AudioInputIndex{0});
        const auto velocity = context.audio_input(AudioInputIndex{1});
        auto out = context.audio_output(AudioOutputIndex{0});
        auto complete = context.audio_output(AudioOutputIndex{1});
        for (FrameCount i = 0; i < context.frames(); ++i) {
            const bool active = gate(0,i) > 0;
            phase_ = (phase_ % 16) + 1;
            out(0,i) = active ? velocity(0,i) * phase_ / 16 : 0;
            complete(0,i) = active ? 0 : 1;
        }
    }
private:
    unsigned phase_ = 0;
};

void phase_voice(Graph& child, const VoiceGraphPorts& ports)
{
    auto& node = child.add_node<PhaseProbe>();
    child.connect(ports.gate, node, AudioInputIndex{0});
    child.connect(ports.velocity, node, AudioInputIndex{1});
    child.connect(node, AudioOutputIndex{0}, ports.audio);
    child.connect(node, AudioOutputIndex{1}, ports.complete);
}

struct OverlapResult {
    std::vector<Sample> samples;
    std::uint64_t overlaps = 0, fallbacks = 0;
    std::size_t peak = 0;
};

OverlapResult overlap_render(FrameCount block, std::size_t reserve,
                              const std::vector<event::Event>& score)
{
    Graph g;
    auto midi = g.add_event_input("MIDI");
    auto output = g.add_audio_output("Audio", 1);
    auto& poly = g.add_node<PolyphonicVoiceNode>(phase_voice, 1, 1, 0, 1,
        2, std::vector<VoiceParameterBus>{}, 0, VoiceMix::capacity, 0.003,
        VoiceOverlapSpec{reserve, 0.004});
    g.connect(midi, poly, PolyphonicVoiceNode::midi_input);
    g.connect(poly, AudioOutputIndex{0}, output);
    Engine engine(std::move(g).compile({1000, 32, 32}));
    const auto out = engine.audio_output_buffer(output);
    OverlapResult result;
    for (FrameCount pos = 0; pos < 32;) {
        const auto n = std::min(block, 32 - pos);
        engine.clear_event_inputs();
        for (const auto& e : score)
            if (e.frame_offset() >= pos && e.frame_offset() < pos + n)
                GRAFITE_CHECK(engine.event_input_buffer(midi).push(
                    e.with_frame_offset(e.frame_offset() - pos)));
        engine.process(n);
        for (FrameCount j = 0; j < n; ++j) {
            GRAFITE_CHECK(std::isfinite(out(0,j)));
            result.samples.push_back(out(0,j));
        }
        pos += n;
    }
    GRAFITE_CHECK(poly.allocator().voice(0).phase == VoicePhase::idle);
    GRAFITE_CHECK(!poly.allocator().pending_stolen_notes());
    GRAFITE_CHECK(!poly.active_tails() && !poly.pending_transitions());
    GRAFITE_CHECK(poly.peak_tails() <= reserve);
    result.overlaps = poly.overlap_transitions();
    result.fallbacks = poly.overlap_fallbacks();
    result.peak = poly.peak_tails();
    engine.clear_event_inputs();
    engine.reset();
    GRAFITE_CHECK(!poly.overlap_transitions() && !poly.overlap_fallbacks() &&
            !poly.peak_tails() && !poly.pending_transitions());
    engine.process(1);
    near(out(0,0), 0);
    return result;
}

void test_overlap()
{
    const std::vector<event::Event> score{
        MidiEvent::make(0, 0x90, 60, 127),
        MidiEvent::make(2, 0x90, 64, 127),
        MidiEvent::make(3, 0x80, 60, 0),
        MidiEvent::make(8, 0x80, 64, 0)
    };
    const auto a = overlap_render(32, 1, score);
    near(a.samples[0], 1.0 / 16);
    near(a.samples[1], 2.0 / 16);
    near(a.samples[2], 3.0 / 16); // old phase advances
    near(a.samples[3], (4 * 2.0 / 3 + 2.0 / 3) / 16);
    near(a.samples[4], (5.0 / 3 + 3 * 2.0 / 3) / 16);
    near(a.samples[5], 4.0 / 16); // new graph already advanced four samples
    near(a.samples[8], 0);
    GRAFITE_CHECK(a.overlaps == 1 && a.fallbacks == 0 && a.peak == 1);
    GRAFITE_CHECK(a.samples == overlap_render(1, 1, score).samples);
    GRAFITE_CHECK(a.samples == overlap_render(3, 1, score).samples);
    const auto blend = overlap_render(32, 0, score);
    near(blend.samples[2], 2.0 / 16); // held sample, not the outgoing waveform

    const std::vector<event::Event> burst{
        MidiEvent::make(0, 0x90, 60, 127),
        MidiEvent::make(2, 0x90, 64, 127),
        MidiEvent::make(3, 0x90, 65, 63),
        MidiEvent::make(3, 0x90, 67, 127), // coalesced assignment
        MidiEvent::make(7, 0x90, 69, 127), // reuse freed reserve
        MidiEvent::make(8, 0xb0, 120, 0),
        MidiEvent::make(9, 0x90, 72, 127),
        MidiEvent::make(10, 0xb0, 64, 127),
        MidiEvent::make(11, 0x80, 72, 0),
        MidiEvent::make(12, 0xb0, 64, 0)
    };
    const auto b = overlap_render(32, 1, burst);
    GRAFITE_CHECK(b.overlaps == 2 && b.fallbacks == 1 && b.peak == 1);
    near(b.samples[8], 0); // kill clears all tails and logical assignments
    near(b.samples[9], 1.0 / 16);
    near(b.samples[11], 3.0 / 16); // sustained
    near(b.samples[12], 0);
    GRAFITE_CHECK(b.samples == overlap_render(1, 1, burst).samples);
    GRAFITE_CHECK(b.samples == overlap_render(3, 1, burst).samples);
    const auto c = overlap_render(32, 2, burst);
    GRAFITE_CHECK(c.overlaps == 3 && c.fallbacks == 0 && c.peak == 2);
    GRAFITE_CHECK(c.samples == overlap_render(1, 2, burst).samples);
    GRAFITE_CHECK(c.samples == overlap_render(3, 2, burst).samples);

    // New voice released while the old graph is still fading.
    const std::vector<event::Event> tail{
        MidiEvent::make(0, 0x90, 60, 127),
        MidiEvent::make(2, 0x90, 64, 127),
        MidiEvent::make(3, 0x80, 60, 0),
        MidiEvent::make(3, 0x80, 64, 0)
    };
    const auto d = overlap_render(32, 1, tail);
    near(d.samples[3], 4 * (2.0 / 3) / 16);
    near(d.samples[4], 5.0 / 3 / 16);
    near(d.samples[5], 0);
    GRAFITE_CHECK(d.samples == overlap_render(1, 1, tail).samples);
}

class UnknownReset final : public Node {
public:
    UnknownReset() { (void)add_audio_output(1); }
    void process(const ProcessContext&) noexcept override {}
};

void test_setup()
{
    bool rejected = false;
    try {
        PolyphonicVoiceNode poly([](Graph& g, const VoiceGraphPorts& p) {
            auto& n = g.add_node<UnknownReset>();
            g.connect(n, AudioOutputIndex{0}, p.audio);
            g.connect(n, AudioOutputIndex{0}, p.complete);
        }, 1, 1);
        poly.prepare({1000, 16, 8});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
    CompositeNode nested([] {
        auto g = std::make_unique<Graph>();
        (void)g->add_node<AdsrNode>();
        return g;
    });
    GRAFITE_CHECK(!nested.supports_realtime_reset());
    nested.prepare({1000, 16, 8});
    GRAFITE_CHECK(nested.supports_realtime_reset());
}

}  // namespace

void test_allocator_statistics()
{
    VoiceAllocator a(2);
    (void)a.note_on(60, 100);
    (void)a.note_on(61, 100);
    a.note_off(61);
    (void)a.note_on(62, 100); // steal releasing
    (void)a.note_on(63, 100); // steal pressed 60
    GRAFITE_CHECK(a.pending_stolen_notes() == 1);
    a.note_off(60);
    a.note_off(70);
    const auto s = a.stats();
    GRAFITE_CHECK(s.note_ons == 4 && s.steals == 2);
    GRAFITE_CHECK(s.note_offs == 3 && s.stale_note_offs == 1);
    GRAFITE_CHECK(s.unmatched_note_offs == 1);
    GRAFITE_CHECK(s.peak_active == 2 && s.peak_occupied == 2);
    GRAFITE_CHECK(a.pending_stolen_notes() == 0);
    a.all_sound_off();
    GRAFITE_CHECK(a.stats().steals == 2);
    a.reset();
    GRAFITE_CHECK(a.stats().steals == 0 && a.stats().peak_occupied == 0);
}

int main()
{
    test_allocator_statistics();
    test_allocator();
    test_exact_lifecycle();
    test_setup();
    test_transitions();
    test_overlap();
    const auto overlap = render(64, 0.003, {1, 0.010});
    GRAFITE_CHECK(overlap == render(17, 0.003, {1, 0.010}));
    GRAFITE_CHECK(overlap == render(1, 0.003, {1, 0.010}));
    GRAFITE_CHECK(overlap.back() == 0);
    const auto smooth = render(64, 0.003);
    GRAFITE_CHECK(smooth == render(17, 0.003));
    GRAFITE_CHECK(smooth == render(1, 0.003));
    GRAFITE_CHECK(smooth.back() == 0);
    const auto samples = render(64);
    GRAFITE_CHECK(samples == render(17));
    GRAFITE_CHECK(samples == render(1));
}
