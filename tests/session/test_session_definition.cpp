// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include "grafite/core/engine.hpp"
#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/event/midi_event.hpp"
#include "grafite/event/parameter_event.hpp"
#include "grafite/session/builtin_contracts.hpp"
#include "grafite/session/session_definition.hpp"
#include "grafite/session/session_file.hpp"

using namespace grafite;
namespace sess = grafite::session;

namespace {

template<class F>
void reject(F f, const std::string& expected = {})
{
    bool rejected = false;
    try {
        f();
    } catch (const std::invalid_argument& error) {
        rejected = true;
        GRAFITE_CHECK(std::string(error.what()).find(expected) != std::string::npos);
    }
    GRAFITE_CHECK(rejected);
}

sess::GraphDefinition gain_graph(const char* id, double value)
{
    sess::GraphDefinition graph;
    graph.identity = {id, "Display label"};
    graph.modules = {
        {{"gain_a", "Gain A"}, "grafite.gain", 1, {{"initial_gain", value}}},
        {{"gain_b", "Gain B"}, "grafite.gain", 1, {{"initial_gain", 2.0}}}
    };
    graph.audio_inputs = {{{"in", "Input"}, 1}};
    graph.audio_outputs = {{{"out", "Output"}, 1}};
    graph.event_inputs = {{"control", "Control"}};
    graph.audio_input_connections = {{"in", {"gain_a", "audio"}}};
    graph.audio_connections = {{{"gain_a", "audio"}, {"gain_b", "audio"}}};
    graph.audio_output_connections = {{{"gain_b", "audio"}, "out"}};
    graph.event_input_connections = {{"control", {"gain_a", "parameters"}}};
    graph.parameters = {{"control", {"gain_a", "parameters"}, "gain"}};
    return graph;
}

sess::SessionDefinition definition()
{
    sess::SessionDefinition session;
    session.identity = {"session_demo", "Session demo"};
    session.processing = {48000, 8, 8};
    session.graphs = {gain_graph("first", 0.5), gain_graph("second", 0.25)};
    session.audio_connections = {{{"first", "out"}, {"second", "in"}}};
    session.audio_inputs = {{{"input", "Input"}, {"first", "in"}}};
    session.audio_outputs = {
        {{"monitor", "Monitor"}, {"first", "out"}},
        {{"main", "Main"}, {"second", "out"}}
    };
    session.event_inputs = {{{"control_first", "Control"}, {"first", "control"}, 8}};
    return session;
}

struct Driver {
    explicit Driver(io::AudioProcessor& inner) : inner(inner) {}
    void start() {}
    void stop() {}
    io::AudioProcessor& inner;
    AudioBuffer input{1, 8}, monitor{1, 8}, main{1, 8};

    void render()
    {
        for (FrameCount i = 0; i < 8; ++i) input.view()(0, i) = 1;
        const std::array<ConstAudioBufferView, 1> in{input.view()};
        std::array<AudioBufferView, 2> out{monitor.view(), main.view()};
        inner.process(in, out, 8);
    }
};

void render(sess::BuiltSession& built, bool update)
{
    const auto& parameter = built.resolved.parameter({"first", "control", "gain"});
    if (update)
        GRAFITE_CHECK(built.runtime.event_queues.at("control_first")->submit(
            4, event::ParameterEvent::make(0, parameter.id, 0.25)) ==
            event::SubmitResult::accepted);
    auto& host = *built.runtime.host;
    runtime::RuntimeSession<Driver> session(host,
        std::make_unique<Driver>(host.processor()));
    session.start();
    session.driver().render();
    for (FrameCount i = 0; i < 8; ++i) {
        const auto expected = update && i >= 4 ? 0.5F : 1.0F;
        GRAFITE_CHECK(session.driver().monitor.view()(0, i) == expected);
        GRAFITE_CHECK(session.driver().main.view()(0, i) == expected * 0.5F);
    }
    session.stop();
    GRAFITE_CHECK(host.stopped_frame_position() == 8);
}

// Custom event-only node exercises the two event-link directions that
// the first nine built-in contracts do not expose as event outputs.
class Relay final : public Node {
public:
    Relay()
    {
        (void)add_event_input();
        (void)add_event_output();
    }
    void prepare(const ProcessSpec&) override {}
    void process(const ProcessContext& context) noexcept override
    {
        auto out = context.event_output(EventOutputIndex{0});
        for (const auto& e : context.event_input(EventInputIndex{0}))
            (void)out.push(e);
    }
};

void event_routes(ModuleRegistry& registry, sess::ModuleContracts& contracts)
{
    registry.register_module({"test.relay", "Relay", {}},
        [](const ModuleConfig&) { return std::make_unique<Relay>(); });
    contracts.add({"test.relay", 1, {}, {}, {"in"}, {"out"}});
    sess::SessionDefinition d;
    d.identity = {"event_session", ""};
    sess::GraphDefinition graph;
    graph.identity = {"events", ""};
    graph.modules = {
        {{"a", ""}, "test.relay", 1, {}},
        {{"b", ""}, "test.relay", 1, {}}
    };
    graph.event_inputs = {{"in", ""}};
    graph.event_outputs = {{"out", ""}};
    graph.event_input_connections = {{"in", {"a", "in"}}};
    graph.event_connections = {{{"a", "out"}, {"b", "in"}}};
    graph.event_output_connections = {{{"b", "out"}, "out"}};
    d.graphs.push_back(graph);
    d.event_inputs = {{{"events_in", ""}, {"events", "in"}, 8}};
    sess::SessionBuilder builder(registry, contracts);
    auto built = builder.build(sess::deserialize_session(sess::serialize_session(d)));
    GRAFITE_CHECK(built.runtime.host->graph_count() == 1);
    // A provider can accept opaque raw events without advertising a
    // public MIDI or scalar control protocol.
    GRAFITE_CHECK((built.resolved.event_input_capabilities({"events", "in"})
                   == event::InputCapabilities{}));
    const auto& resolved = built.resolved.runtime.domain.graphs.at(0).definition;
    GRAFITE_CHECK(resolved.event_connections.size() == 1 &&
                  resolved.event_output_connections.size() == 1);
    auto compiled = GraphBuilder(registry).compile(resolved, d.processing);
    Engine engine(std::move(compiled.graph));
    auto input = engine.event_input_buffer(compiled.bindings.event_inputs.at("in"));
    GRAFITE_CHECK(input.push(event::ParameterEvent::make(3, {7}, 0.25)));
    engine.process(8);
    const auto& output = engine.event_output_buffer(
        compiled.bindings.event_outputs.at("out"));
    const auto view = output.view();
    GRAFITE_CHECK(view.size() == 1 && view[0].frame_offset() == 3);
    const auto decoded = event::ParameterEvent::decode(view[0]);
    GRAFITE_CHECK(decoded && decoded->id.value == 7 && decoded->value == 0.25);
}

// Source-linked provider test receiver with a real mixed control input.
// A malformed variant advertises scalar control without descriptors.
class MixedReceiver final : public Node {
public:
    explicit MixedReceiver(bool valid) : valid_(valid) { (void)add_event_input(); }

    event::InputCapabilities event_input_capabilities(
        EventInputIndex index
    ) const noexcept override
    {
        return {has_port(index), has_port(index)};
    }

    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index
    ) const noexcept override
    {
        if (!valid_ || !has_port(index)) return {};
        return schema_;
    }

    void process(const ProcessContext& context) noexcept override
    {
        for (const auto& e : context.event_input(EventInputIndex{0})) {
            if (const auto p = event::ParameterEvent::decode(e)) {
                if (p->id == schema_[0].id && schema_[0].accepts(p->value))
                    target_ = p->value;
            } else if (event::MidiEvent::size(e) == 3 &&
                       event::MidiEvent::byte(e, 0) == 0xb0 &&
                       event::MidiEvent::byte(e, 1) == 7) {
                target_ = event::MidiEvent::byte(e, 2) / 127.0;
            }
        }
    }

    std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id
    ) const noexcept override
    {
        if (has_port(index) && id == schema_[0].id) return target_;
        return std::nullopt;
    }

private:
    bool valid_;
    const std::array<ParameterDescriptor, 1> schema_{{
        {{1}, "value", "Value", "", 0, 1, 0}
    }};
    double target_ = 0;
};

void mixed_capabilities_test(ModuleRegistry& registry,
                             sess::ModuleContracts& contracts)
{
    registry.register_module({"test.mixed", "Mixed",
                              {{"valid", std::int64_t{1}, {}}}},
        [](const ModuleConfig& c) {
            return std::make_unique<MixedReceiver>(
                std::get<std::int64_t>(c.at("valid")) != 0);
        });
    contracts.add({"test.mixed", 1, {}, {}, {"control"}, {}});
    const auto resolved = contracts.resolve(registry, "test.mixed", 1, {});
    GRAFITE_CHECK((resolved.event_inputs.at("control") ==
                   event::InputCapabilities{true, true}));
    reject([&] { (void)contracts.resolve(registry, "test.mixed", 1,
                                        {{"valid", std::int64_t{0}}}); },
           "Event capability disagrees");

    sess::SessionDefinition d;
    d.identity = {"mixed", ""};
    sess::GraphDefinition g;
    g.identity = {"graph", ""};
    g.modules = {{{"receiver", ""}, "test.mixed", 1, {}}};
    g.event_inputs = {{"input", ""}};
    g.event_input_connections = {{"input", {"receiver", "control"}}};
    g.parameter_buses = {{"input", {"receiver", "control"}}};
    d.graphs = {g};
    d.event_inputs = {{{"queue", ""}, {"graph", "input"}, 8}};
    const sess::SessionBuilder builder(registry, contracts);
    auto built = builder.build(d);
    GRAFITE_CHECK((built.resolved.event_input_capabilities({"graph", "input"})
                   == event::InputCapabilities{true, true}));
    d.graphs[0].parameter_buses.clear();
    GRAFITE_CHECK((builder.resolve(d).event_input_capabilities({"graph", "input"})
                   == event::InputCapabilities{true, false}));
}

void contracts_test(ModuleRegistry& registry, sess::ModuleContracts& contracts)
{
    for (const auto& descriptor : registry.descriptors()) {
        auto resolved = contracts.resolve(registry, descriptor.type, 1, {});
        GRAFITE_CHECK(resolved.config.size() == descriptor.options.size());
    }
    auto gain = contracts.resolve(registry, "grafite.gain", 1,
                                 {{"channels", std::int64_t{2}}});
    GRAFITE_CHECK(gain.index(sess::PortKind::audio_output, "audio") == 0);
    GRAFITE_CHECK(gain.parameter("parameters", "gain").id.value == 1);
    GRAFITE_CHECK((gain.event_inputs.at("parameters") ==
                   event::InputCapabilities{false, true}));
    auto midi = contracts.resolve(registry, "grafite.midi_note_controller", 1, {});
    GRAFITE_CHECK((midi.event_inputs.at("midi") ==
                   event::InputCapabilities{true, false}));
    auto svf = contracts.resolve(registry, "grafite.svf", 1, {});
    GRAFITE_CHECK(svf.index(sess::PortKind::audio_input, "cutoff_cv") == 1);
    GRAFITE_CHECK(svf.index(sess::PortKind::audio_input, "q_cv") == 2);
    GRAFITE_CHECK(svf.parameter("parameters", "cutoff").key == "cutoff");
    GRAFITE_CHECK(svf.parameter("parameters", "q").key == "q");
    reject([&] { (void)contracts.resolve(registry, "grafite.gain", 2, {}); },
           "version");
    reject([&] { contracts.add({"grafite.gain", 1, {}, {}, {}, {}}); },
           "duplicate");
    reject([&] { contracts.add({"test.bad", 1, {"x", "x"}, {}, {}, {}}); },
           "Duplicate");
    sess::ModuleContracts mismatched;
    mismatched.add({"grafite.gain", 1, {}, {"audio"}, {"parameters"}, {}});
    reject([&] { (void)mismatched.resolve(registry, "grafite.gain", 1, {}); },
           "count mismatch");
}

void session_test(const ModuleRegistry& registry,
                  const sess::ModuleContracts& contracts)
{
    sess::SessionBuilder builder(registry, contracts);
    auto d = definition();
    auto first = builder.build(d);
    GRAFITE_CHECK(first.resolved.audio_inputs.at("input") == 0);
    GRAFITE_CHECK((first.resolved.event_input_capabilities({"first", "control"})
                   == event::InputCapabilities{false, true}));
    GRAFITE_CHECK(first.resolved.audio_outputs.at("main") == 1);
    GRAFITE_CHECK(first.resolved.parameter({"first", "control", "gain"}).key ==
                  "gain");
    GRAFITE_CHECK(first.resolved.parameter({"first", "control", "gain"})
                      .default_value == 0.5);
    GRAFITE_CHECK(first.resolved.parameter({"second", "control", "gain"})
                      .default_value == 0.25);
    GRAFITE_CHECK(first.resolved.runtime.domain.graphs[0].definition.nodes[0]
                      .config.count("channels") == 1);
    const auto graph_id = first.runtime.bindings.graph("first").id.value;
    const auto node_id = first.runtime.bindings.graph("first").ports.nodes.at("gain_a");

    // Same topology, different declaration order, editable labels.
    std::reverse(d.graphs.begin(), d.graphs.end());
    std::reverse(d.graphs[1].modules.begin(), d.graphs[1].modules.end());
    d.graphs[1].identity.label = "Renamed";
    d.graphs[1].modules[1].identity.label = "Renamed too";
    d.graphs[1].parameters.clear();
    d.graphs[1].parameter_buses = {{"control", {"gain_a", "parameters"}}};
    auto second = builder.build(sess::deserialize_session(sess::serialize_session(d)));
    GRAFITE_CHECK(second.runtime.bindings.graph("first").id.value != graph_id);
    GRAFITE_CHECK(second.runtime.bindings.graph("first").ports.nodes.at("gain_a") !=
                  node_id);
    GRAFITE_CHECK(second.resolved.audio_outputs.at("main") == 1);
    render(first, true);
    render(second, true);

    // Independent construction and failed candidate leave other hosts intact.
    auto independent = builder.build(d);
    auto bad = d;
    bad.graphs[1].audio_connections[0].destination.port = "unknown";
    reject([&] { (void)builder.build(bad); }, "Graph first");
    render(independent, false);

    const auto invalid = [&](auto mutate, const char* expected = "") {
        auto candidate = definition();
        mutate(candidate);
        reject([&] { (void)builder.build(candidate); }, expected);
    };
    invalid([](auto& x) { x.schema_version = 1; }, "schema");
    invalid([](auto& x) { x.identity.id = "bad/id"; }, "invalid key");
    invalid([](auto& x) { x.processing.sample_rate =
        std::numeric_limits<double>::quiet_NaN(); }, "processing");
    invalid([](auto& x) { x.processing.max_block_size = 0; }, "processing");
    invalid([](auto& x) { x.graphs.clear(); }, "at least one");
    invalid([](auto& x) { x.graphs[1].identity.id = "first"; }, "Duplicate graph");
    invalid([](auto& x) { x.graphs[0].modules[1].identity.id = "gain_a"; },
            "Duplicate module");
    invalid([](auto& x) { x.graphs[0].modules[0].contract_version = 2; }, "version");
    invalid([](auto& x) { x.graphs[0].modules[0].type = "missing"; }, "contract");
    invalid([](auto& x) { x.graphs[0].modules[0].config["initial_gain"] =
        std::int64_t{1}; }, "option");
    invalid([](auto& x) { x.graphs[0].audio_inputs[0].channels = 0; }, "Zero");
    invalid([](auto& x) { x.graphs[0].parameters[0].parameter = "missing"; },
            "Unknown parameter");
    invalid([](auto& x) { x.graphs[0].parameters[0].destination.port = "audio"; },
            "wrong-kind");
    invalid([](auto& x) { x.graphs[0].event_inputs.push_back({"control", ""}); },
            "Duplicate");
    invalid([](auto& x) { x.graphs[0].parameter_buses.push_back(
        {"control", {"gain_a", "parameters"}}); }, "Duplicate exposed");
    invalid([](auto& x) { x.graphs[0].parameters[0].destination.module = "gain_b"; });
    invalid([](auto& x) { x.event_inputs[0].input.port = "out"; }, "wrong-kind");
    invalid([](auto& x) { x.event_inputs[0].capacity = 0; }, "queue");
    invalid([](auto& x) { x.event_inputs.push_back(
        {{"another", ""}, {"first", "control"}, 8}); }, "queue");
    invalid([](auto& x) { x.audio_outputs[1].identity.id = "monitor"; }, "Duplicate");
    invalid([](auto& x) { x.audio_outputs[0].endpoint.port = "missing"; }, "boundary");
    // Existing compiler remains authoritative for illegal connections.
    invalid([](auto& x) { x.graphs[0].audio_outputs[0].channels = 2; });
    invalid([](auto& x) { x.audio_connections.push_back(
        {{"second", "out"}, {"first", "in"}}); });
}

}  // namespace

int main()
{
    ModuleRegistry registry;
    dsp::register_builtin_modules(registry);
    sess::ModuleContracts contracts;
    sess::register_builtin_contracts(contracts);
    contracts_test(registry, contracts);
    session_test(registry, contracts);
    event_routes(registry, contracts);
    mixed_capabilities_test(registry, contracts);
    const auto example = sess::load_session("examples/session/gain.session.json",
                                            registry);
    const auto built = sess::SessionBuilder(registry, contracts).build(example);
    GRAFITE_CHECK(built.runtime.host->graph_count() == 1);
    GRAFITE_CHECK(built.resolved.parameter({"processor", "parameters", "gain"})
                      .default_value == 0.5);
}
