// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <array>
#include <filesystem>
#include <limits>
#include <random>
#include <string>

#include "grafite/control/parameter_bank.hpp"
#include "grafite/dsp/builtin_modules.hpp"
#include "grafite/session/builtin_contracts.hpp"
#include "grafite/session/preset_file.hpp"

using namespace grafite;
namespace sess = grafite::session;
namespace fs = std::filesystem;

namespace {

template<class E = std::invalid_argument, class F>
void reject(F f, const std::string& message = {})
{
    bool rejected = false;
    try {
        f();
    } catch (const E& error) {
        rejected = true;
        GRAFITE_CHECK(std::string(error.what()).find(message) != std::string::npos);
    }
    GRAFITE_CHECK(rejected);
}

sess::GraphDefinition gain_graph(const std::string& id)
{
    sess::GraphDefinition g;
    g.identity = {id, "Gain graph"};
    g.modules = {{{"gain", "Gain"}, "grafite.gain", 1,
        {{"initial_gain", 0.5}, {"smoothing_seconds", 0.1}}}};
    g.audio_inputs = {{{"in", ""}, 1}};
    g.audio_outputs = {{{"out", ""}, 1}};
    g.event_inputs = {{"params", ""}};
    g.audio_input_connections = {{"in", {"gain", "audio"}}};
    g.audio_output_connections = {{{"gain", "audio"}, "out"}};
    g.event_input_connections = {{"params", {"gain", "parameters"}}};
    g.parameter_buses = {{"params", {"gain", "parameters"}}};
    return g;
}

sess::SessionDefinition definition()
{
    sess::SessionDefinition d;
    d.identity = {"session", "Session"};
    d.processing = {48000, 8, 8};
    d.graphs = {gain_graph("first"), gain_graph("second")};
    for (const auto* id : {"first", "second"}) {
        const std::string name(id);
        d.audio_inputs.push_back({{name, ""}, {name, "in"}});
        d.audio_outputs.push_back({{name, ""}, {name, "out"}});
        d.event_inputs.push_back({{name, ""}, {name, "params"}, 8});
    }
    d.parameter_state = {{"first", "params", "gain", 0.25}};
    return d;
}

struct Driver {
    explicit Driver(io::AudioProcessor& inner) : inner(inner) {}
    void start() {}
    void stop() {}
    io::AudioProcessor& inner;
    AudioBuffer input{1, 8}, first{1, 8}, second{1, 8};

    void render(FrameCount frames = 8)
    {
        for (FrameCount i = 0; i < frames; ++i) input.view()(0, i) = 1;
        const std::array<ConstAudioBufferView, 2> in{input.view(), input.view()};
        std::array<AudioBufferView, 2> out{first.view(), second.view()};
        inner.process(in, out, frames);
    }
};

double target(const std::vector<sess::ParameterValue>& state,
              const std::string& graph)
{
    for (const auto& value : state)
        if (value.graph == graph && value.parameter == "gain")
            return value.value;
    GRAFITE_CHECK(false);
    return 0;
}

void actual_targets(const sess::SessionBuilder& builder)
{
    const auto d = definition();
    auto built = builder.build(d);
    // Initial events are queued but have not yet been applied.
    GRAFITE_CHECK(target(sess::capture_applied_state(built), "first") == 0.5);
    const auto id = built.resolved.parameter({"first", "params", "gain"}).id;
    auto& queue = *built.runtime.event_queues.at("first");
    GRAFITE_CHECK(queue.submit(2, event::ParameterEvent::make(0, id, 0.75)) ==
                  event::SubmitResult::accepted);
    GRAFITE_CHECK(queue.submit(1000, event::ParameterEvent::make(0, id, 1.5)) ==
                  event::SubmitResult::accepted);
    auto& host = *built.runtime.host;
    runtime::RuntimeSession<Driver> run(host,
        std::make_unique<Driver>(host.processor()));
    run.start();
    reject<std::logic_error>([&] { (void)sess::capture_applied_state(built); },
                             "running");
    run.driver().render(0);
    run.driver().render();
    GRAFITE_CHECK(run.driver().first.view()(0, 0) == 0.25F);
    GRAFITE_CHECK(run.driver().first.view()(0, 1) == 0.25F);
    // A normal update is smoothed, but its applied target is 0.75.
    GRAFITE_CHECK(run.driver().first.view()(0, 2) < 0.75F);
    GRAFITE_CHECK(run.driver().second.view()(0, 0) == 0.5F);
    run.stop();
    const auto state = sess::capture_applied_state(built);
    GRAFITE_CHECK(state.size() == 2 && target(state, "first") == 0.75);
    GRAFITE_CHECK(target(state, "second") == 0.5);
    GRAFITE_CHECK(queue.stats().delivered == 2);
    // The future target 1.5 is still pending, not persisted as applied.
    auto snapshot = d;
    snapshot.parameter_state = state;
    const auto decoded = sess::deserialize_session(sess::serialize_session(snapshot));
    auto restored = builder.build(decoded);
    runtime::RuntimeSession<Driver> second(*restored.runtime.host,
        std::make_unique<Driver>(restored.runtime.host->processor()));
    second.start();
    second.driver().render();
    for (FrameCount i = 0; i < 8; ++i) {
        GRAFITE_CHECK(second.driver().first.view()(0, i) == 0.75F);
        GRAFITE_CHECK(second.driver().second.view()(0, i) == 0.5F);
    }
    second.stop();

    const auto preset = sess::capture_applied_preset(built, "first",
                                                     {"lead", "Lead"});
    GRAFITE_CHECK(preset.parameters.size() == 1);
    GRAFITE_CHECK(preset.parameters[0].value == 0.75);
    GRAFITE_CHECK(preset.parameters[0].unit == "ratio");
    const auto recalled = sess::with_preset(d, builder, "second", preset);
    GRAFITE_CHECK(recalled.parameter_state.size() == 2);
    GRAFITE_CHECK(target(recalled.parameter_state, "first") == 0.25);
    GRAFITE_CHECK(target(recalled.parameter_state, "second") == 0.75);
    GRAFITE_CHECK(d.parameter_state.size() == 1);
    auto candidate = builder.build(recalled);
    runtime::RuntimeSession<Driver> third(*candidate.runtime.host,
        std::make_unique<Driver>(candidate.runtime.host->processor()));
    third.start();
    third.driver().render();
    GRAFITE_CHECK(third.driver().first.view()(0, 0) == 0.25F);
    GRAFITE_CHECK(third.driver().second.view()(0, 0) == 0.75F);
    third.stop();

    // Explicit controller snapshot is permitted, but not inferred from DSP.
    auto requested = sess::make_preset(built.resolved, "first", {"req", ""},
        {{"first", "params", "gain", 1.5}});
    GRAFITE_CHECK(requested.parameters[0].value == 1.5);
    const auto invalid = [&](auto mutate) {
        auto wrong = preset;
        mutate(wrong);
        reject([&] { (void)sess::with_preset(d, builder, "second", wrong); });
    };
    invalid([](auto& p) { p.parameters[0].type = "other.gain"; });
    invalid([](auto& p) { p.parameters[0].module = "other"; });
    invalid([](auto& p) { p.parameters[0].port = "other"; });
    invalid([](auto& p) { p.parameters[0].unit = "dB"; });
    invalid([](auto& p) { p.parameters[0].contract_version = 2; });
    invalid([](auto& p) { p.parameters[0].value = 10; });
    invalid([](auto& p) { p.parameters.push_back(p.parameters[0]); });
    invalid([](auto& p) { p.parameters[0].parameter = "missing"; });
    reject([&] { (void)sess::with_preset(d, builder, "missing", preset); });
    // Original runtime remains intact after invalid candidate operations.
    GRAFITE_CHECK(target(sess::capture_applied_state(built), "first") == 0.75);

    const auto text = sess::serialize_preset(preset);
    const auto roundtrip = sess::deserialize_preset(text);
    GRAFITE_CHECK(sess::serialize_preset(roundtrip) == text);
    const auto compact = sess::serialize_preset(preset, sess::JsonStyle::compact);
    const auto reject_json = [&](const std::string& before,
                                 const std::string& after) {
        auto bad = compact;
        const auto pos = bad.find(before);
        GRAFITE_CHECK(pos != std::string::npos);
        bad.replace(pos, before.size(), after);
        reject<sess::SessionFormatError>([&] {
            (void)sess::deserialize_preset(bad);
        });
    };
    reject_json("\"receiver\":\"gain:parameters\"",
                "\"module\":\"gain\",\"port\":\"parameters\"");
    reject_json("\"gain:parameters\"", "\"gain:parameters:extra\"");
    reject_json("\"contract_version\":\"1.0\"", "\"contract_version\":1");
    reject_json("\"contract_version\":\"1.0\"", "\"contract_version\":\"01.0\"");
    reject<sess::SessionFormatError>([&] {
        (void)sess::deserialize_preset(sess::serialize_session(d));
    });
    reject<sess::SessionFormatError>([&] {
        (void)sess::deserialize_session(text);
    });
    auto malformed = text;
    auto pos = malformed.find("\"schema_version\": 2");
    GRAFITE_CHECK(pos != std::string::npos);
    malformed.replace(pos, std::string("\"schema_version\": 2").size(),
                      "\"schema_version\": 1");
    reject<sess::SessionFormatError>([&] { (void)sess::deserialize_preset(malformed); });
}

void versioned_presets(const ModuleRegistry& registry)
{
    sess::ModuleContracts contracts;
    contracts.add({"grafite.gain", {1, 2}, {"audio"}, {"audio"},
                   {"parameters"}, {}, 0});
    const sess::SessionBuilder builder(registry, contracts);
    auto d = definition();
    auto old = sess::make_preset(builder.resolve(d), "first", {"old", ""},
                                 {{"first", "params", "gain", 0.75}});
    GRAFITE_CHECK((old.parameters[0].contract_version == sess::ContractVersion{1, 0}));
    const auto resolved = builder.resolve(d);
    const auto& binding = resolved.parameter_bindings.at(
        {"first", "params", "gain"});
    GRAFITE_CHECK((binding.provided_contract_version == sess::ContractVersion{1, 2}));
    d.graphs[1].modules[0].contract_version = {1, 1};
    const auto recalled = sess::with_preset(d, builder, "second", old);
    GRAFITE_CHECK(target(recalled.parameter_state, "second") == 0.75);
    auto newer = old;
    newer.parameters[0].contract_version = {1, 2};
    reject([&] { (void)sess::with_preset(d, builder, "second", newer); });
    const auto encoded = sess::serialize_preset(newer);
    const auto decoded = sess::deserialize_preset(encoded);
    GRAFITE_CHECK((decoded.parameters[0].contract_version ==
                   sess::ContractVersion{1, 2}));
    GRAFITE_CHECK(encoded.find("\"receiver\": \"gain:parameters\"") != std::string::npos);
    GRAFITE_CHECK(sess::serialize_preset(decoded) == encoded);
    sess::ModuleContracts exact;
    exact.add({"grafite.gain", {1, 2}, {"audio"}, {"audio"}, {"parameters"}, {}});
    const sess::SessionBuilder exact_builder(registry, exact);
    for (auto& graph : d.graphs)
        graph.modules[0].contract_version = {1, 2};
    reject([&] { (void)sess::with_preset(d, exact_builder, "second", old); });
}

void validation(const sess::SessionBuilder& builder)
{
    const auto invalid = [&](auto mutate, const char* message) {
        auto d = definition();
        mutate(d);
        reject([&] { (void)builder.build(d); }, message);
    };
    invalid([](auto& d) { d.parameter_state.push_back(d.parameter_state[0]); },
            "Duplicate");
    invalid([](auto& d) { d.parameter_state[0].parameter = "missing"; },
            "Unknown exposed");
    invalid([](auto& d) { d.parameter_state[0].value = 5; }, "range");
    invalid([](auto& d) { d.parameter_state[0].value =
        std::numeric_limits<double>::quiet_NaN(); }, "range");
    invalid([](auto& d) { d.event_inputs.erase(d.event_inputs.begin()); },
            "requires event queue");

    // Two filter controls share an input, so both capacity constraints
    // must be checked before either startup event is published.
    auto d = definition();
    auto& g = d.graphs[0];
    g.modules[0].type = "grafite.svf";
    g.modules[0].config.clear();
    d.parameter_state = {{"first", "params", "cutoff", 500},
                         {"first", "params", "q", 0.7}};
    (void)builder.resolve(d);
    d.event_inputs[0].capacity = 1;
    reject([&] { (void)builder.build(d); }, "capacity");
    d.event_inputs[0].capacity = 8;
    d.processing.max_events_per_port = 1;
    reject([&] { (void)builder.build(d); }, "capacity");
}

// A third-party node can expose parameters without implementing the
// optional authoritative target accessor. Capture must not guess.
class OpaqueGain final : public Node {
public:
    OpaqueGain()
    {
        (void)add_audio_input(1);
        (void)add_audio_output(1);
        (void)add_event_input();
    }

    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index) const noexcept override
    {
        if (index.value == 0) return schema_;
        return {};
    }

    void process(const ProcessContext&) noexcept override {}

private:
    const std::array<ParameterDescriptor, 1> schema_{{
        {{1}, "gain", "Gain", "ratio", 0, 4, 0.5}
    }};
};

void unsupported_capture(ModuleRegistry& registry, sess::ModuleContracts& contracts)
{
    registry.register_module({"test.opaque_gain", "Opaque gain", {}},
        [](const ModuleConfig&) { return std::make_unique<OpaqueGain>(); });
    contracts.add({"test.opaque_gain", 1, {"audio"}, {"audio"},
                   {"parameters"}, {}});
    const sess::SessionBuilder builder(registry, contracts);
    auto d = definition();
    d.graphs[0].modules[0].type = "test.opaque_gain";
    d.graphs[0].modules[0].config.clear();
    auto built = builder.build(d);
    reject([&] { (void)sess::capture_applied_state(built); }, "unavailable");
    const auto supported = sess::capture_applied_state(built, std::string("second"));
    GRAFITE_CHECK(supported.size() == 1 && supported[0].value == 0.5);
}

// Test-only receiver: no musical module or new session format is needed.
class DiscreteGain final : public Node {
public:
    DiscreteGain()
        : bank_({{{1}, "gain", "Gain", "ratio", 0, 4, 2,
                  {{0, "off"}, {2, "medium"}, {4, "high"}}}})
    {
        (void)add_audio_input(1);
        (void)add_audio_output(1);
        (void)add_event_input();
    }

    std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index) const noexcept override
    {
        return index.value == 0 ? bank_.descriptors() :
            std::span<const ParameterDescriptor>{};
    }

    std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        return index.value == 0 ? bank_.target(id) : std::nullopt;
    }

    void reset() noexcept override { bank_.reset(); }

    void process(const ProcessContext& context) noexcept override
    {
        auto out = context.audio_output(AudioOutputIndex{0});
        const auto in = context.audio_input(AudioInputIndex{0});
        const auto events = context.event_input(EventInputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() && events[cursor].frame_offset() == i)
                (void)bank_.apply(events[cursor++]);
            out(0, i) = in(0, i) * static_cast<Sample>(bank_.value(0));
        }
    }

private:
    ParameterBank bank_;
};

void discrete_presets(ModuleRegistry& registry, sess::ModuleContracts& contracts)
{
    registry.register_module({"test.discrete_gain", "Discrete gain", {}},
        [](const ModuleConfig&) { return std::make_unique<DiscreteGain>(); });
    contracts.add({"test.discrete_gain", 1, {"audio"}, {"audio"},
                   {"parameters"}, {}});
    const sess::SessionBuilder builder(registry, contracts);
    auto d = definition();
    for (auto& g : d.graphs) {
        g.modules[0].type = "test.discrete_gain";
        g.modules[0].config.clear();
    }
    d.parameter_state[0].value = 4;
    auto wrong = d;
    wrong.parameter_state[0].value = 1;
    reject([&] { (void)builder.build(wrong); }, "range");
    auto built = builder.build(sess::deserialize_session(sess::serialize_session(d)));
    const auto id = built.resolved.parameter({"first", "params", "gain"}).id;
    GRAFITE_CHECK(built.resolved.parameter({"first", "params", "gain"}).discrete());
    auto& queue = *built.runtime.event_queues.at("first");
    GRAFITE_CHECK(queue.submit(2, event::ParameterEvent::make(0, id, 1)) ==
                  event::SubmitResult::accepted);
    GRAFITE_CHECK(queue.submit(4, event::ParameterEvent::make(0, id, 0)) ==
                  event::SubmitResult::accepted);
    auto& host = *built.runtime.host;
    runtime::RuntimeSession<Driver> run(host,
        std::make_unique<Driver>(host.processor()));
    run.start();
    run.driver().render();
    for (FrameCount i = 0; i < 8; ++i) {
        GRAFITE_CHECK(run.driver().first.view()(0, i) == (i < 4 ? 4 : 0));
        GRAFITE_CHECK(run.driver().second.view()(0, i) == 2);
    }
    run.stop();
    auto preset = sess::capture_applied_preset(built, "first", {"mode", ""});
    GRAFITE_CHECK(preset.parameters[0].value == 0);
    preset = sess::deserialize_preset(sess::serialize_preset(preset));
    const auto recalled = sess::with_preset(d, builder, "second", preset);
    GRAFITE_CHECK(target(recalled.parameter_state, "second") == 0);
    preset.parameters[0].value = 1;
    reject([&] { (void)sess::with_preset(d, builder, "second", preset); });
    reject([&] {
        (void)sess::make_preset(built.resolved, "first", {"bad", ""},
                               {{"first", "params", "gain", 1}});
    });
}

void noise_preset(const sess::SessionBuilder& builder)
{
    auto d = definition();
    d.audio_inputs.clear();
    for (auto& g : d.graphs) {
        g.modules[0].type = "grafite.noise";
        g.modules[0].config = {{"seed", std::int64_t{42}}};
        g.audio_inputs.clear();
        g.audio_input_connections.clear();
        g.audio_output_connections[0].source.port = "signal";
    }
    d.parameter_state = {{"first", "params", "color", 1}};
    d = sess::deserialize_session(sess::serialize_session(d));
    const auto resolved = builder.resolve(d);
    const auto& desc = resolved.parameter({"first", "params", "color"});
    GRAFITE_CHECK(desc.discrete() && desc.choices.size() == 2);
    auto preset = sess::make_preset(resolved, "first", {"noise", ""}, d.parameter_state);
    preset = sess::deserialize_preset(sess::serialize_preset(preset));
    auto recalled = sess::with_preset(d, builder, "second", preset);
    auto built = builder.build(recalled);
    GRAFITE_CHECK(built.resolved.parameter({"second", "params", "color"}).discrete());
    preset.parameters[0].value = 0.5;
    reject([&] { (void)sess::with_preset(d, builder, "second", preset); });
}

void files(const sess::SessionBuilder& builder)
{
    struct Directory {
        fs::path path;
        ~Directory() { if (!path.empty()) {
            std::error_code error; fs::remove_all(path, error);
        } }
    } dir;
    std::random_device random;
    for (unsigned i = 0; i < 64; ++i) {
        auto p = fs::temp_directory_path() /
            ("grafite-preset-test-" + std::to_string(random()) +
             "-" + std::to_string(random()));
        if (fs::create_directory(p)) { dir.path = std::move(p); break; }
    }
    GRAFITE_CHECK(!dir.path.empty());
    const auto path = dir.path / "lead.preset.json";
    const auto d = definition();
    auto preset = sess::make_preset(builder.resolve(d), "first",
                                    {"lead", "Lead"}, d.parameter_state);
    sess::save_preset(path, preset);
    const auto previous = sess::serialize_preset(sess::load_preset(path));
    GRAFITE_CHECK(previous == sess::serialize_preset(preset));
    preset.parameters[0].value = std::numeric_limits<double>::infinity();
    reject<sess::SessionFormatError>([&] { sess::save_preset(path, preset); });
    GRAFITE_CHECK(sess::serialize_preset(sess::load_preset(path)) == previous);
    preset.parameters[0].value = 0.75;
    sess::save_preset(path, preset);
    GRAFITE_CHECK(sess::load_preset(path).parameters[0].value == 0.75);
}

}  // namespace

int main()
{
    ModuleRegistry registry;
    dsp::register_builtin_modules(registry);
    sess::ModuleContracts contracts;
    sess::register_builtin_contracts(contracts);
    const sess::SessionBuilder builder(registry, contracts);
    actual_targets(builder);
    validation(builder);
    files(builder);
    const auto example = sess::load_session("examples/session/gain.session.json",
                                            registry);
    const auto quiet = sess::load_preset("examples/session/quiet.preset.json");
    const auto candidate = sess::with_preset(example, builder, "processor", quiet);
    const auto built = builder.build(candidate);
    GRAFITE_CHECK(built.resolved.initial_parameters.size() == 1);
    GRAFITE_CHECK(built.resolved.initial_parameters[0].value == 0.25);
    versioned_presets(registry);
    unsupported_capture(registry, contracts);
    noise_preset(builder);
    discrete_presets(registry, contracts);
}
