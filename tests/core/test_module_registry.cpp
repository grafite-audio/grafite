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

#include "../support/check.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

#include "grafite/core/engine.hpp"
#include "grafite/core/graph.hpp"
#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/event/parameter_event.hpp"

namespace {
using namespace grafite;

template <typename F>
void rejects(F&& operation)
{
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("Expected invalid_argument");
}

class CustomNode final : public Node {
public:
    CustomNode()
    {
        (void)add_event_input();
        (void)add_audio_output(1);
        (void)add_event_input();
    }

    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index) const noexcept override
    {
        return index.value == 1 ?
            std::span<const ParameterDescriptor>(parameters_) :
            std::span<const ParameterDescriptor>{};
    }

    void process(const ProcessContext&) noexcept override {}

private:
    const std::vector<ParameterDescriptor> parameters_{
        {{1}, "custom", "Custom", "", 0, 1, 0.5}};
};

void test_registry()
{
    ModuleRegistry registry;
    GRAFITE_CHECK_MSG(registry.descriptors().empty(), "Empty registry");
    dsp::register_builtin_modules(registry);
    GRAFITE_CHECK_MSG(registry.descriptors().size() == 27, "Built-in count");
    for (const auto& descriptor : registry.descriptors()) {
        auto a = registry.create(descriptor.type);
        auto b = registry.create(descriptor.type);
        GRAFITE_CHECK_MSG(a.get() != b.get() && a->id() == invalid_node_id,
              "Independent fresh instances");
        GRAFITE_CHECK_MSG(!registry.inspect(descriptor.type).empty(), "Port metadata");
    }
    const auto* gain = registry.find("grafite.gain");
    GRAFITE_CHECK_MSG(gain && gain->options.size() == 3, "Gain options");
    GRAFITE_CHECK_MSG(!registry.find("missing"), "Unknown type lookup");
    const auto config = registry.resolve("grafite.gain", {
        {"channels", std::int64_t{2}}});
    GRAFITE_CHECK_MSG(std::get<double>(config.at("initial_gain")) == 1.0,
          "Default resolution");
    const auto ports = registry.inspect("grafite.gain", {
        {"channels", std::int64_t{2}}, {"initial_gain", 0.5}});
    GRAFITE_CHECK_MSG(ports.size() == 3 && ports[0].port.channels() == 2 &&
          ports[1].port.channels() == 2 && ports[2].port.is_event() &&
          ports[2].parameters.size() == 1 &&
          ports[2].parameters[0].default_value == 0.5, "Configured metadata");
    rejects([&] { (void)registry.create("missing"); });
    rejects([&] { (void)registry.create("grafite.gain", {{"wrong", 1.0}}); });
    rejects([&] { (void)registry.create("grafite.gain", {{"channels", 2.0}}); });
    rejects([&] { (void)registry.create("grafite.gain",
        {{"channels", std::int64_t{-1}}}); });
    rejects([&] { (void)registry.create("grafite.gain",
        {{"initial_gain", 5.0}}); });
    rejects([&] { (void)registry.create("grafite.gain",
        {{"initial_gain", std::numeric_limits<double>::quiet_NaN()}}); });
    rejects([&] { (void)registry.create("grafite.oscillator",
        {{"waveform", std::string("invalid")}}); });
    const auto fixed = registry.inspect("grafite.oscillator");
    GRAFITE_CHECK(fixed.size() == 2);
    const auto dynamic = registry.inspect("grafite.dynamic_oscillator",
        {{"waveform", std::string("wide_pulse")}});
    GRAFITE_CHECK(dynamic.size() == 3 && dynamic[2].parameters.size() == 1);
    const auto& wave = dynamic[2].parameters[0];
    GRAFITE_CHECK(wave.discrete() && wave.default_value == 5 &&
                  wave.choices.size() == 8 && wave.choices[5].key == "wide_pulse");
    rejects([&] { (void)registry.create("grafite.dynamic_oscillator",
        {{"waveform", std::string("invalid")}}); });
    rejects([&] { (void)registry.create("grafite.dynamic_oscillator",
        {{"transition_seconds", -0.01}}); });
    const auto noise = registry.inspect("grafite.noise",
        {{"color", std::string("pink")}, {"seed", std::int64_t{0}}});
    GRAFITE_CHECK(noise.size() == 2 && noise[0].port.is_audio() &&
                  noise[0].port.is_output() && noise[0].port.channels() == 1 &&
                  noise[1].port.is_event() && noise[1].parameters.size() == 1);
    const auto& color = noise[1].parameters[0];
    GRAFITE_CHECK(color.key == "color" && color.default_value == 1 &&
                  color.choices.size() == 2 && color.choices[0].key == "white" &&
                  color.choices[1].key == "pink");
    rejects([&] { (void)registry.create("grafite.noise",
        {{"color", std::string("invalid")}}); });
    rejects([&] { (void)registry.create("grafite.noise",
        {{"seed", std::int64_t{-1}}}); });
    rejects([&] { (void)registry.create("grafite.noise",
        {{"seed", std::int64_t{4294967296LL}}}); });
    rejects([&] { (void)registry.create("grafite.noise", {{"seed", 1.0}}); });
    rejects([&] { (void)registry.create("grafite.noise",
        {{"transition_seconds", 1.01}}); });
    const auto clamp = registry.inspect("grafite.signal_clamp",
        {{"channels", std::int64_t{2}}});
    GRAFITE_CHECK(clamp.size() == 2 && clamp[0].port.channels() == 2 &&
                  clamp[1].port.channels() == 2);
    rejects([&] { (void)registry.create("grafite.signal_clamp",
        {{"channels", std::int64_t{0}}}); });
    const auto enable = registry.inspect("grafite.signal_enable",
        {{"channels", std::int64_t{2}}, {"enabled", 0.0}});
    GRAFITE_CHECK(enable.size() == 3 && enable[0].port.channels() == 2 &&
                  enable[1].port.channels() == 2 && enable[2].parameters.size() == 1);
    const auto& enabled = enable[2].parameters[0];
    GRAFITE_CHECK(enabled.key == "enabled" && enabled.default_value == 0 &&
                  enabled.choices.size() == 2 && enabled.choices[0].key == "off" &&
                  enabled.choices[1].key == "on");
    rejects([&] { (void)registry.create("grafite.signal_enable", {{"enabled", 0.5}}); });
    rejects([&] { (void)registry.create("grafite.signal_enable",
        {{"channels", std::int64_t{0}}}); });
    rejects([&] { (void)registry.create("grafite.signal_enable",
        {{"transition_seconds", -0.01}}); });
    rejects([&] { (void)registry.create("grafite.signal_enable",
        {{"transition_seconds", 1.01}}); });
    const auto source = registry.inspect("grafite.frequency_source",
        {{"mode", 1.0}, {"frequency", 320.0}, {"range", 1.0}});
    GRAFITE_CHECK(source.size() == 3 && source[2].parameters.size() == 3);
    const auto& params = source[2].parameters;
    GRAFITE_CHECK(params[0].key == "mode" && params[0].default_value == 1 &&
                  params[0].choices[0].key == "follow" && params[0].choices[1].key == "fixed");
    GRAFITE_CHECK(params[1].key == "frequency" && params[1].default_value == 320 &&
                  params[1].unit == "Hz" && !params[1].discrete());
    GRAFITE_CHECK(params[2].key == "range" && params[2].default_value == 1 &&
                  params[2].choices[0].key == "normal" && params[2].choices[1].key == "low");
    for (const auto* key : {"mode", "range"})
        rejects([&] { (void)registry.create("grafite.frequency_source", {{key, 0.5}}); });
    for (double hz : {0.0, 20001.0, std::numeric_limits<double>::infinity()})
        rejects([&] { (void)registry.create("grafite.frequency_source", {{"frequency", hz}}); });
    for (double ratio : {0.0, 1.01, std::numeric_limits<double>::quiet_NaN()})
        rejects([&] { (void)registry.create("grafite.frequency_source", {{"low_ratio", ratio}}); });
    const auto blend = registry.inspect("grafite.crossfade", {{"mix", 0.5}});
    GRAFITE_CHECK(blend.size() == 4 && blend[3].parameters.size() == 1);
    GRAFITE_CHECK(blend[3].parameters[0].key == "mix" &&
                  blend[3].parameters[0].default_value == 0.5 &&
                  blend[3].parameters[0].unit == "ratio");
    for (double mix : {-0.1, 1.1, std::numeric_limits<double>::quiet_NaN()})
        rejects([&] { (void)registry.create("grafite.crossfade", {{"mix", mix}}); });
    const auto modulation = registry.inspect("grafite.pitch_modulation");
    GRAFITE_CHECK(modulation.size() == 3);
    const auto tracking = registry.inspect("grafite.frequency_tracking", {{"depth", 0.5}});
    GRAFITE_CHECK(tracking.size() == 3 && tracking[2].parameters.size() == 1);
    GRAFITE_CHECK(tracking[2].parameters[0].key == "depth" &&
                  tracking[2].parameters[0].unit == "ratio" &&
                  tracking[2].parameters[0].default_value == 0.5);
    for (double hz : {0.0, 20001.0, std::numeric_limits<double>::quiet_NaN()})
        rejects([&] { (void)registry.create("grafite.frequency_tracking", {{"reference_hz", hz}}); });
    rejects([&] { (void)registry.create("grafite.frequency_tracking", {{"depth", 1.1}}); });
    const auto svf = registry.inspect("grafite.svf");
    const auto mod_svf = registry.inspect("grafite.modulated_svf");
    GRAFITE_CHECK(svf.size() == 5 && mod_svf.size() == 6);
    GRAFITE_CHECK(svf[4].parameters.size() == 2 && mod_svf[5].parameters.size() == 2);
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& a = svf[4].parameters[i];
        const auto& b = mod_svf[5].parameters[i];
        GRAFITE_CHECK(a.id == b.id && a.key == b.key && a.unit == b.unit &&
            a.minimum == b.minimum && a.maximum == b.maximum &&
            a.default_value == b.default_value);
    }
    const auto ladder = registry.inspect("grafite.linear_ladder",
        {{"channels", std::int64_t{2}}, {"cutoff", 800.0}, {"resonance", 2.0}});
    GRAFITE_CHECK(ladder.size() == 6 && ladder[5].parameters.size() == 2);
    GRAFITE_CHECK(ladder[0].port.channels() == 2 && ladder[4].port.channels() == 2);
    for (std::size_t i = 1; i < 4; ++i)
        GRAFITE_CHECK(ladder[i].port.channels() == 1);
    const auto& lc = ladder[5].parameters[0];
    const auto& lr = ladder[5].parameters[1];
    GRAFITE_CHECK(lc.key == "cutoff" && lc.unit == "Hz" &&
        lc.minimum == 5 && lc.maximum == 20000 && lc.default_value == 800);
    GRAFITE_CHECK(lr.key == "resonance" && lr.unit == "ratio" &&
        lr.minimum == 0 && lr.maximum == 3.8 && lr.default_value == 2);
    for (double k : {-0.1, 4.0, std::numeric_limits<double>::quiet_NaN()})
        rejects([&] { (void)registry.create("grafite.linear_ladder", {{"resonance", k}}); });
    rejects([&] { (void)registry.create("grafite.linear_ladder", {{"cutoff", 0.0}}); });
    rejects([&] { (void)registry.create("grafite.linear_ladder",
        {{"channels", std::int64_t{0}}}); });
    rejects([&] { (void)registry.create("grafite.linear_ladder",
        {{"smoothing_seconds", -0.01}}); });
    const auto nonlinear = registry.inspect("grafite.nonlinear_ladder",
        {{"channels", std::int64_t{2}}, {"resonance", 5.0}, {"drive", 2.0}});
    GRAFITE_CHECK(nonlinear.size() == 6 && nonlinear[5].parameters.size() == 3);
    GRAFITE_CHECK(nonlinear[0].port.channels() == 2 &&
                  nonlinear[4].port.channels() == 2);
    for (std::size_t i = 1; i < 4; ++i)
        GRAFITE_CHECK(nonlinear[i].port.channels() == 1);
    const auto& nr = nonlinear[5].parameters[1];
    const auto& nd = nonlinear[5].parameters[2];
    GRAFITE_CHECK(nr.key == "resonance" && nr.unit == "ratio" &&
        nr.minimum == 0 && nr.maximum == 6 && nr.default_value == 5);
    GRAFITE_CHECK(nd.key == "drive" && nd.unit == "ratio" &&
        nd.minimum == 0.25 && nd.maximum == 8 && nd.default_value == 2);
    for (double d : {0.0, 9.0, std::numeric_limits<double>::quiet_NaN()})
        rejects([&] { (void)registry.create("grafite.nonlinear_ladder", {{"drive", d}}); });
    for (double k : {-1.0, 6.01, std::numeric_limits<double>::quiet_NaN()})
        rejects([&] { (void)registry.create("grafite.nonlinear_ladder", {{"resonance", k}}); });
    rejects([&] { (void)registry.create("grafite.nonlinear_ladder", {{"cutoff", 0.0}}); });
    rejects([&] { (void)registry.create("grafite.nonlinear_ladder",
        {{"channels", std::int64_t{0}}}); });
    rejects([&] { (void)registry.create("grafite.nonlinear_ladder",
        {{"smoothing_seconds", -0.01}}); });
    const auto os = registry.inspect("grafite.oversampled_ladder",
        {{"channels", std::int64_t{2}}, {"resonance", 5.0}, {"drive", 2.0},
         {"factor", std::int64_t{4}}});
    GRAFITE_CHECK(os.size() == nonlinear.size());
    GRAFITE_CHECK(os[0].port.channels() == 2 && os[4].port.channels() == 2);
    for (std::size_t i = 1; i < 4; ++i)
        GRAFITE_CHECK(os[i].port.channels() == 1);
    GRAFITE_CHECK(os[5].parameters.size() == nonlinear[5].parameters.size());
    for (std::size_t i = 0; i < 3; ++i) {
        const auto& a = os[5].parameters[i];
        const auto& b = nonlinear[5].parameters[i];
        GRAFITE_CHECK(a.id == b.id && a.key == b.key && a.unit == b.unit &&
            a.minimum == b.minimum && a.maximum == b.maximum &&
            a.default_value == b.default_value);
    }
    const auto os_default = registry.resolve("grafite.oversampled_ladder", {});
    GRAFITE_CHECK(std::get<std::int64_t>(os_default.at("factor")) == 2);
    for (std::int64_t f : {-1, 0, 1, 3, 5, 8})
        rejects([&] { (void)registry.create("grafite.oversampled_ladder", {{"factor", f}}); });
    rejects([&] { (void)registry.create("grafite.oversampled_ladder", {{"factor", 4.0}}); });
    rejects([&] { (void)registry.create("grafite.oversampled_ladder", {{"drive", 0.0}}); });
    rejects([&] { (void)registry.create("grafite.oversampled_ladder", {{"resonance", 7.0}}); });
    const auto release_policy = registry.inspect("grafite.release_mode", {{"mode", 2.0}});
    GRAFITE_CHECK(release_policy.size() == 2 && release_policy[0].port.is_output() &&
                  release_policy[0].port.channels() == 1);
    const auto& policy_param = release_policy[1].parameters.at(0);
    GRAFITE_CHECK(policy_param.key == "mode" && policy_param.default_value == 2 &&
                  policy_param.choices.size() == 3 &&
                  policy_param.choices[0].key == "independent" &&
                  policy_param.choices[1].key == "off" &&
                  policy_param.choices[2].key == "decay");
    for (double v : {-1.0, 0.5, 3.0})
        rejects([&] { (void)registry.create("grafite.release_mode", {{"mode", v}}); });
    const auto original_env = registry.inspect("grafite.retrigger_adsr");
    const auto switchable = registry.inspect("grafite.switchable_adsr");
    GRAFITE_CHECK(original_env.size() == 6 && switchable.size() == 7 &&
                  switchable[3].port.is_input() &&
                  switchable[3].port.channels() == 1);
    GRAFITE_CHECK(switchable[6].parameters.size() == 4);
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& a = original_env[5].parameters[i];
        const auto& b = switchable[6].parameters[i];
        GRAFITE_CHECK(a.id == b.id && a.key == b.key && a.unit == b.unit &&
            a.minimum == b.minimum && a.maximum == b.maximum &&
            a.default_value == b.default_value);
    }
    const auto pitch = registry.inspect("grafite.pitch_scale");
    GRAFITE_CHECK(pitch.size() == 3 && pitch[2].parameters.size() == 2);
    GRAFITE_CHECK(pitch[2].parameters[0].choices.size() == 6);
    rejects([&] { (void)registry.create("grafite.pitch_scale", {{"range", 2.5}}); });
    rejects([&] { (void)registry.create("grafite.pitch_scale", {{"cents", 101.0}}); });
    const auto articulation = registry.inspect(
        "grafite.articulated_midi_note_controller");
    GRAFITE_CHECK(articulation.size() == 9);
    // Declaration order: MIDI input, parameter input, seven audio outputs.
    const auto& midi = articulation[0];
    GRAFITE_CHECK(midi.port.is_event() && midi.port.is_input());
    GRAFITE_CHECK(midi.event_capabilities.midi &&
                  !midi.event_capabilities.parameter && midi.parameters.empty());
    const auto& control = articulation[1];
    GRAFITE_CHECK(control.port.is_event() && control.port.is_input());
    GRAFITE_CHECK(!control.event_capabilities.midi &&
                  control.event_capabilities.parameter);
    GRAFITE_CHECK(control.parameters.size() == 3);
    GRAFITE_CHECK(control.parameters[0].key == "glide" &&
                  control.parameters[0].default_value == 0 &&
                  control.parameters[0].minimum == 0 &&
                  control.parameters[0].maximum == 5 &&
                  !control.parameters[0].discrete());
    GRAFITE_CHECK(control.parameters[1].key == "priority" &&
                  control.parameters[1].default_value == 0 &&
                  control.parameters[1].choices.size() == 3 &&
                  control.parameters[1].choices[0].key == "last" &&
                  control.parameters[1].choices[1].key == "low" &&
                  control.parameters[1].choices[2].key == "high");
    GRAFITE_CHECK(control.parameters[2].key == "glide_mode" &&
                  control.parameters[2].default_value == 0 &&
                  control.parameters[2].choices.size() == 2 &&
                  control.parameters[2].choices[0].key == "legato" &&
                  control.parameters[2].choices[1].key == "always");
    for (std::size_t i = 2; i < articulation.size(); ++i) {
        const auto& port = articulation[i];
        GRAFITE_CHECK(port.port.is_audio() && port.port.is_output() &&
                      port.port.channels() == 1 && port.parameters.empty() &&
                      !port.event_capabilities.midi &&
                      !port.event_capabilities.parameter);
    }
    const auto retrigger = registry.inspect("grafite.retrigger_midi_note_controller");
    GRAFITE_CHECK(retrigger.size() == 10);
    GRAFITE_CHECK(retrigger[0].port.is_event() && retrigger[0].port.is_input() &&
                  retrigger[0].event_capabilities.midi &&
                  !retrigger[0].event_capabilities.parameter);
    GRAFITE_CHECK(retrigger[1].port.is_event() && retrigger[1].port.is_input() &&
                  retrigger[1].event_capabilities.parameter &&
                  !retrigger[1].event_capabilities.midi);
    GRAFITE_CHECK(retrigger[1].parameters.size() == 4);
    const auto& policy = retrigger[1].parameters[3];
    GRAFITE_CHECK(policy.key == "retrigger" && policy.default_value == 0 &&
                  policy.choices.size() == 3 &&
                  policy.choices[0].key == "legato" &&
                  policy.choices[1].key == "note_on" &&
                  policy.choices[2].key == "selection");
    for (std::size_t i = 2; i < retrigger.size(); ++i)
        GRAFITE_CHECK(retrigger[i].port.is_audio() && retrigger[i].port.is_output() &&
                      retrigger[i].port.channels() == 1 && retrigger[i].parameters.empty());
    const auto old_adsr = registry.inspect("grafite.adsr");
    const auto new_adsr = registry.inspect("grafite.retrigger_adsr");
    GRAFITE_CHECK(old_adsr.size() == 5 && new_adsr.size() == 6);
    GRAFITE_CHECK(new_adsr[2].port.is_audio() && new_adsr[2].port.is_input() &&
                  new_adsr[2].port.channels() == 1);
    GRAFITE_CHECK(new_adsr[5].port.is_event() && new_adsr[5].port.is_input() &&
                  new_adsr[5].parameters.size() == 4);
    rejects([&] { (void)registry.create("grafite.retrigger_midi_note_controller",
        {{"retrigger", 1.5}}); });
    const auto legacy_midi = registry.inspect("grafite.midi_note_controller");
    GRAFITE_CHECK(legacy_midi.size() == 8);
    GRAFITE_CHECK(legacy_midi[0].port.is_event() &&
                  legacy_midi[0].port.is_input() &&
                  legacy_midi[0].event_capabilities.midi &&
                  !legacy_midi[0].event_capabilities.parameter &&
                  legacy_midi[0].parameters.empty());
    for (std::size_t i = 1; i < legacy_midi.size(); ++i) {
        GRAFITE_CHECK(legacy_midi[i].port.is_audio() &&
                      legacy_midi[i].port.is_output() &&
                      legacy_midi[i].port.channels() == 1 &&
                      legacy_midi[i].parameters.empty());
    }
    rejects([&] { (void)registry.create("grafite.articulated_midi_note_controller",
        {{"priority", 0.5}}); });
    rejects([&] { (void)registry.create("grafite.articulated_midi_note_controller",
        {{"glide_seconds", 5.1}}); });
    rejects([&] { (void)registry.create("grafite.midi_note_controller",
        {{"channel", std::int64_t{16}}}); });
    rejects([&] { (void)registry.create("grafite.modulation_depth",
        {{"shape", std::string("attenuation")}}); });
    rejects([&] { dsp::register_builtin_modules(registry); });
    rejects([&] { registry.register_module({"bad", "Bad",
        {{"a", 1.0, {}}, {"a", 2.0, {}}}},
        [](const ModuleConfig&) { return std::make_unique<CustomNode>(); }); });

    registry.register_module({"custom", "Custom", {}},
        [](const ModuleConfig&) { return std::make_unique<CustomNode>(); });
    const auto custom = registry.inspect("custom");
    GRAFITE_CHECK_MSG(custom.size() == 3 && custom[0].parameters.empty() &&
          custom[1].parameters.empty() && custom[2].parameters.size() == 1 &&
          custom[2].parameters[0].key == "custom",
          "Parameter metadata scoped by event input index");
    registry.register_module({"null", "Null", {}},
        [](const ModuleConfig&) -> std::unique_ptr<Node> { return nullptr; });
    rejects([&] { (void)registry.create("null"); });
}

void test_graph()
{
    ModuleRegistry registry;
    dsp::register_builtin_modules(registry);
    Graph graph;
    rejects([&] { graph.adopt_node(nullptr); });
    auto& a = graph.adopt_node(registry.create("grafite.gain", {
        {"channels", std::int64_t{2}}, {"initial_gain", 0.5}}));
    auto& b = graph.add_node<dsp::GainNode>(2, 0.5);
    GRAFITE_CHECK_MSG(a.id() == 1 && b.id() == 2 && graph.node(a.id()) == &a,
          "Graph owns both construction styles");
    const auto input = graph.add_audio_input("in", 2);
    const auto output = graph.add_audio_output("out", 2);
    const auto control = graph.add_event_input("control");
    graph.connect(input, a, AudioInputIndex{0});
    graph.connect(a, AudioOutputIndex{0}, b, AudioInputIndex{0});
    graph.connect(b, AudioOutputIndex{0}, output);
    graph.connect(control, a, EventInputIndex{0});
    for (const auto& d : a.parameter_descriptors(EventInputIndex{0})) {
        graph.expose_parameter(control, d);
    }
    Engine engine(std::move(graph).compile({48000, 8, 8}));
    auto samples = engine.audio_input_buffer(input);
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        for (FrameCount i = 0; i < 8; ++i) samples(ch, i) = 1;
    }
    engine.process(8);
    auto result = engine.audio_output_buffer(output);
    for (ChannelCount ch = 0; ch < 2; ++ch) {
        for (FrameCount i = 0; i < 8; ++i) {
            GRAFITE_CHECK_MSG(std::abs(result(ch, i) - 0.25f) < 1e-6f,
                  "Factory-created node in compiled graph");
        }
    }
}

}  // namespace

int main()
{
    try {
        test_registry();
        test_graph();
        std::cout << "Module registry PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
