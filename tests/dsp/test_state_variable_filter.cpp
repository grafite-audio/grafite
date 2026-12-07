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

#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

#include "grafite/core/engine.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/state_variable_filter.hpp"

using namespace grafite;
using namespace grafite::dsp;
using namespace grafite::event;

namespace {
constexpr double pi = std::numbers::pi_v<double>;

struct Harness {
    Engine engine;
    GraphAudioInputId signal, cv, qcv;
    GraphAudioOutputId output;
    GraphEventInputId control;

    static Engine build(GraphAudioInputId& signal, GraphAudioInputId& cv,
        GraphAudioInputId& qcv, GraphAudioOutputId& output,
        GraphEventInputId& control, SvfSpec spec)
    {
        Graph g;
        signal = g.add_audio_input("Signal", 2);
        cv = g.add_audio_input("Cutoff CV", 1);
        qcv = g.add_audio_input("Q CV", 1);
        output = g.add_audio_output("Filtered", 2);
        control = g.add_event_input("Parameters");
        auto& filter = g.add_node<StateVariableFilterNode>(2, spec);
        g.connect(signal, filter, AudioInputIndex{0});
        g.connect(cv, filter, AudioInputIndex{1});
        g.connect(qcv, filter, AudioInputIndex{2});
        g.connect(control, filter, EventInputIndex{0});
        g.connect(filter, AudioOutputIndex{0}, output);
        for (const auto& d : filter.parameter_descriptors(EventInputIndex{0})) {
            g.expose_parameter(control, d);
        }
        return Engine(std::move(g).compile({48000, 64, 16}));
    }

    // IDs must be initialized before build() writes them.
    Harness(Engine&& e, GraphAudioInputId s, GraphAudioInputId c,
        GraphAudioInputId q, GraphAudioOutputId o, GraphEventInputId p)
        : engine(std::move(e)), signal(s), cv(c), qcv(q), output(o), control(p)
    {}

    static Harness make(SvfSpec spec)
    {
        GraphAudioInputId s{}, c{}, q{};
        GraphAudioOutputId o{};
        GraphEventInputId p{};
        auto e = build(s, c, q, o, p, spec);
        return Harness(std::move(e), s, c, q, o, p);
    }
};

double response(FilterMode mode, double hz, double q)
{
    auto h = Harness::make({mode, 1000, q});
    auto in = h.engine.audio_input_buffer(h.signal);
    auto out = h.engine.audio_output_buffer(h.output);
    double sum = 0;
    for (unsigned block = 0; block < 750; ++block) {
        for (unsigned i = 0; i < 64; ++i) {
            in(0, i) = static_cast<Sample>(
                std::sin(2 * pi * hz * (block * 64 + i) / 48000));
            in(1, i) = 0;
        }
        h.engine.process(64);
        for (unsigned i = 0; i < 64; ++i) {
            GRAFITE_CHECK(out(1, i) == 0);
            GRAFITE_CHECK(std::isfinite(out(0, i)));
            if (block >= 375) sum += out(0, i) * out(0, i);
        }
    }
    return std::sqrt(2 * sum / (375 * 64));
}

std::vector<Sample> render(const std::vector<FrameCount>& blocks,
                           bool event_control)
{
    auto h = Harness::make({FilterMode::lowpass, 1000, 0.5});
    auto in = h.engine.audio_input_buffer(h.signal);
    auto cv = h.engine.audio_input_buffer(h.cv);
    auto qcv = h.engine.audio_input_buffer(h.qcv);
    auto out = h.engine.audio_output_buffer(h.output);
    std::vector<Sample> result;
    for (auto n : blocks) {
        h.engine.clear_event_inputs();
        auto events = h.engine.event_input_buffer(h.control);
        for (FrameCount i = 0; i < n; ++i) {
            const auto t = result.size() + i;
            in(0, i) = t == 0 ? 1 : 0;
            in(1, i) = 0;
            cv(0, i) = event_control ? 0 : (t < 17 ? 0 : 2000);
            qcv(0, i) = event_control ? 0 : (t < 31 ? 0 : 0.5F);
            if (event_control && t == 17) {
                const bool ok = events.push(ParameterEvent::make(
                    i, StateVariableFilterNode::cutoff_id, 3000));
                GRAFITE_CHECK(ok); (void)ok;
            }
            if (event_control && t == 31) {
                const bool ok = events.push(ParameterEvent::make(
                    i, StateVariableFilterNode::q_id, 1));
                GRAFITE_CHECK(ok); (void)ok;
            }
        }
        h.engine.process(n);
        for (FrameCount i = 0; i < n; ++i) {
            GRAFITE_CHECK(out(1, i) == 0);
            result.push_back(out(0, i));
        }
    }
    return result;
}

void test_modulation()
{
    const auto a = render({64, 64}, true);
    GRAFITE_CHECK(a == render({1, 16, 0, 14, 33, 64}, true));
    GRAFITE_CHECK(a == render({32, 32, 64}, false));
    GRAFITE_CHECK(a[0] != 0 && a[17] != 0); // preserved impulse state
}

void test_limits_reset()
{
    auto h = Harness::make({FilterMode::lowpass, 1000, 1});
    auto in = h.engine.audio_input_buffer(h.signal);
    auto cv = h.engine.audio_input_buffer(h.cv);
    auto qcv = h.engine.audio_input_buffer(h.qcv);
    auto out = h.engine.audio_output_buffer(h.output);
    auto run = [&] {
        for (FrameCount i = 0; i < 64; ++i) {
            in(0, i) = i == 0 ? 1 : 0;
            in(1, i) = 0;
            cv(0, i) = i % 2 ? 1e8F : -1e8F;
            qcv(0, i) = i % 2 ? 1e8F : -1e8F;
        }
        cv(0, 3) = std::numeric_limits<Sample>::quiet_NaN();
        qcv(0, 5) = std::numeric_limits<Sample>::infinity();
        in(1, 7) = std::numeric_limits<Sample>::infinity();
        h.engine.process(64);
        std::vector<Sample> result;
        for (FrameCount i = 0; i < 64; ++i) {
            GRAFITE_CHECK(std::isfinite(out(0, i)) && out(1, i) == 0);
            result.push_back(out(0, i));
        }
        return result;
    };
    const auto a = run();
    h.engine.reset();
    GRAFITE_CHECK(a == run());
}

}  // namespace

int main()
{
    const double q = std::sqrt(0.5);
    GRAFITE_CHECK(response(FilterMode::lowpass, 100, q) > 0.99);
    GRAFITE_CHECK(response(FilterMode::lowpass, 8000, q) < 0.02);
    GRAFITE_CHECK(response(FilterMode::highpass, 100, q) < 0.02);
    GRAFITE_CHECK(response(FilterMode::highpass, 8000, q) > 0.99);
    for (auto mode : {FilterMode::lowpass, FilterMode::highpass,
                      FilterMode::bandpass}) {
        GRAFITE_CHECK(std::abs(response(mode, 1000, q) - q) < 0.001);
    }
    GRAFITE_CHECK(response(FilterMode::notch, 1000, q) < 0.001);
    GRAFITE_CHECK(std::abs(response(FilterMode::bandpass, 1000, 4) - 4) < 0.002);
    test_modulation();
    test_limits_reset();
}
