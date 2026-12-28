// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <array>
#include <cmath>
#include <fstream>
#include <iterator>

#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/schema_migration.hpp"
#include "grafite/session/session_file.hpp"
#include "grafite/session/preset_file.hpp"

namespace sess = grafite::session;
using namespace grafite;

namespace {

std::string fixture(const char* name)
{
    const auto path = std::string("tests/session/fixtures/schema1/") + name;
    std::ifstream in(path, std::ios::binary);
    GRAFITE_CHECK(in.good());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

template<class F>
void reject(F f)
{
    bool rejected = false;
    try { f(); } catch (const sess::SessionFormatError&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

std::string replace_one(std::string text, const std::string& before,
                        const std::string& after)
{
    const auto pos = text.find(before);
    GRAFITE_CHECK(pos != std::string::npos);
    text.replace(pos, before.size(), after);
    return text;
}

struct Driver {
    Driver(io::AudioProcessor& inner, bool gain)
        : inner(inner), gain(gain), output(gain ? 1 : 2, 64) {}
    void start() {}
    void stop() {}
    io::AudioProcessor& inner;
    bool gain;
    AudioBuffer input{1, 64}, output;

    void render()
    {
        for (FrameCount i = 0; i < 64; ++i) input.view()(0, i) = 0.5F;
        const std::array<ConstAudioBufferView, 1> in{input.view()};
        const std::array<ConstAudioBufferView, 0> no_in{};
        std::array<AudioBufferView, 1> out{output.view()};
        if (gain) inner.process(in, out, 64);
        else inner.process(no_in, out, 64);
    }
};

std::vector<Sample> render(const sess::SessionDefinition& d,
                          const sess::SessionBuilder& builder, bool gain)
{
    auto built = builder.build(d);
    if (!gain) {
        auto& queue = *built.runtime.event_queues.at("keyboard");
        GRAFITE_CHECK(queue.submit(4, event::MidiEvent::make(0, 0x90, 69, 100)) ==
                      event::SubmitResult::accepted);
        GRAFITE_CHECK(queue.submit(512, event::MidiEvent::make(0, 0x90, 72, 90)) ==
                      event::SubmitResult::accepted);
        GRAFITE_CHECK(queue.submit(1024, event::MidiEvent::make(0, 0x80, 69, 0)) ==
                      event::SubmitResult::accepted);
        GRAFITE_CHECK(queue.submit(1536, event::MidiEvent::make(0, 0x80, 72, 0)) ==
                      event::SubmitResult::accepted);
    }
    auto& host = *built.runtime.host;
    runtime::RuntimeSession<Driver> run(
        host, std::make_unique<Driver>(host.processor(), gain));
    run.start();
    std::vector<Sample> samples;
    double energy = 0;
    for (int block = 0; block < 32; ++block) {
        run.driver().render();
        const auto out = run.driver().output.view();
        for (unsigned c = 0; c < (gain ? 1U : 2U); ++c)
            for (FrameCount i = 0; i < 64; ++i) {
                const auto x = out(c, i);
                GRAFITE_CHECK(std::isfinite(x));
                energy += std::abs(x);
                samples.push_back(x);
            }
    }
    run.stop();
    GRAFITE_CHECK(energy > 0);
    return samples;
}

void examples(const sess::ModuleCatalog& catalog)
{
    const auto& registry = catalog.registry();
    const sess::SessionBuilder builder(registry, catalog.contracts());
    for (const auto* name : {"gain.session.json", "monophonic.session.json",
                             "polyphonic.session.json"}) {
        const auto legacy = fixture(name);
        reject([&] { (void)sess::deserialize_session(legacy, registry); });
        const auto converted = sess::migrate_schema1(legacy, registry);
        const auto expected = sess::load_session(
            std::string("examples/session/") + name, registry);
        const auto migrated = sess::deserialize_session(converted, registry);
        GRAFITE_CHECK(sess::serialize_session(migrated) ==
                      sess::serialize_session(expected));
        GRAFITE_CHECK(sess::migrate_schema1(legacy, registry) == converted);
        GRAFITE_CHECK(sess::serialize_session(sess::deserialize_session(
            sess::migrate_schema1(legacy), registry)) ==
            sess::serialize_session(expected));
        const bool gain = std::string_view(name) == "gain.session.json";
        GRAFITE_CHECK(render(migrated, builder, gain) ==
                      render(expected, builder, gain));
        reject([&] { (void)sess::migrate_schema1(converted); });
    }
    const auto legacy = fixture("quiet.preset.json");
    const auto migrated = sess::deserialize_preset(sess::migrate_schema1(legacy));
    const auto expected = sess::load_preset("examples/session/quiet.preset.json");
    GRAFITE_CHECK(sess::serialize_preset(migrated) == sess::serialize_preset(expected));
    const auto d = sess::load_session("examples/session/gain.session.json", registry);
    const auto a = sess::with_preset(d, builder, "processor", migrated);
    const auto b = sess::with_preset(d, builder, "processor", expected);
    GRAFITE_CHECK(render(a, builder, true) == render(b, builder, true));
    reject([&] { (void)sess::deserialize_preset(legacy); });
}

void numeric()
{
    const std::string legacy = R"({
      "format":"grafite.session","schema_version":1,
      "identity":{"id":"numeric"},"processing":{"sample_rate":48000,
      "max_block_size":64,"max_events_per_port":32},
      "graphs":[{"identity":{"id":"graph"},"modules":[
        {"identity":{"id":"m"},"type":"test.numeric","contract_version":7,
        "config":{"count":9007199254740993.0,"integer":9223372036854775807,
        "negative":-0.0,"small":4.9406564584124654e-324,
        "text":"identity","contract_version":"literal","source":"literal"}}
      ]}]
    })";
    const auto migrated = sess::migrate_schema1(legacy, sess::JsonStyle::compact);
    for (const auto* token : {"9007199254740993.0", "9223372036854775807",
                              "-0.0", "4.9406564584124654e-324",
                              "\"contract_version\":\"literal\""})
        GRAFITE_CHECK(migrated.find(token) != std::string::npos);
    ModuleRegistry registry;
    registry.register_module({"test.numeric", "Numeric", {
        {"count", std::int64_t{0}, {}}, {"integer", std::int64_t{0}, {}},
        {"negative", 0.0, {}}, {"small", 0.0, {}},
        {"text", std::string(""), {}}, {"contract_version", std::string(""), {}},
        {"source", std::string(""), {}}}},
        [](const ModuleConfig&) { return std::make_unique<dsp::GainNode>(1); });
    const auto typed = sess::deserialize_session(migrated, registry);
    const auto& config = typed.graphs[0].modules[0].config;
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("count")) == 9007199254740993LL);
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("integer")) ==
                  std::numeric_limits<std::int64_t>::max());
    GRAFITE_CHECK(std::signbit(std::get<double>(config.at("negative"))));
    GRAFITE_CHECK(std::get<double>(config.at("small")) ==
                  std::numeric_limits<double>::denorm_min());
    GRAFITE_CHECK((typed.graphs[0].modules[0].contract_version ==
                   sess::ContractVersion{7, 0}));
    GRAFITE_CHECK(sess::migrate_schema1(legacy, registry, sess::JsonStyle::compact) ==
                  migrated);
    const auto exponent = replace_one(legacy, "9007199254740993.0", "0e999999");
    const auto exact = sess::migrate_schema1(exponent, registry);
    GRAFITE_CHECK(exact.find("0e999999") != std::string::npos);
    GRAFITE_CHECK(std::get<std::int64_t>(sess::deserialize_session(exact, registry)
        .graphs[0].modules[0].config.at("count")) == 0);
}

void hierarchy(const sess::ModuleCatalog& catalog)
{
    // A nested, out-of-order local type chain, intergraph audio routing
    // and multiple logical buses. The historical examples exercise voices
    // but not a composite that instantiates another composite.
    const std::string legacy = R"({
      "format":"grafite.session","schema_version":1,
      "identity":{"id":"hierarchy"},
      "processing":{"sample_rate":48000,"max_block_size":64,
                    "max_events_per_port":32},
      "composites":[
        {"type":"local.outer","contract_version":1,"graph":{
          "identity":{"id":"outer"},
          "modules":[{"identity":{"id":"inner"},"type":"local.inner",
                      "contract_version":1}],
          "audio_inputs":[{"identity":{"id":"in"},"channels":1}],
          "audio_outputs":[{"identity":{"id":"out"},"channels":1}],
          "audio_input_connections":[{"source":"in",
                        "destination":{"module":"inner","port":"in"}}],
          "audio_output_connections":[{"source":{"module":"inner","port":"out"},
                                       "destination":"out"}]}},
        {"type":"local.inner","contract_version":1,"graph":{
          "identity":{"id":"inner"},
          "modules":[{"identity":{"id":"gain"},"type":"grafite.gain",
                      "contract_version":1,"config":{"initial_gain":0.5}}],
          "audio_inputs":[{"identity":{"id":"in"},"channels":1}],
          "audio_outputs":[{"identity":{"id":"out"},"channels":1}],
          "audio_input_connections":[{"source":"in",
                         "destination":{"module":"gain","port":"audio"}}],
          "audio_output_connections":[{"source":{"module":"gain","port":"audio"},
                                       "destination":"out"}]}}
      ],
      "graphs":[
        {"identity":{"id":"first"},
         "modules":[{"identity":{"id":"a"},"type":"local.outer",
                     "contract_version":1}],
         "audio_inputs":[{"identity":{"id":"in"},"channels":1}],
         "audio_outputs":[{"identity":{"id":"out"},"channels":1}],
         "audio_input_connections":[{"source":"in",
                          "destination":{"module":"a","port":"in"}}],
         "audio_output_connections":[{"source":{"module":"a","port":"out"},
                                      "destination":"out"}]},
        {"identity":{"id":"second"},
         "modules":[{"identity":{"id":"b"},"type":"local.inner",
                     "contract_version":1}],
         "audio_inputs":[{"identity":{"id":"in"},"channels":1}],
         "audio_outputs":[{"identity":{"id":"out"},"channels":1}],
         "audio_input_connections":[{"source":"in",
                          "destination":{"module":"b","port":"in"}}],
         "audio_output_connections":[{"source":{"module":"b","port":"out"},
                                      "destination":"out"}]}
      ],
      "audio_connections":[{"source":{"graph":"first","port":"out"},
                             "destination":{"graph":"second","port":"in"}}],
      "audio_inputs":[{"identity":{"id":"input"},
                        "endpoint":{"graph":"first","port":"in"}}],
      "audio_outputs":[{"identity":{"id":"output"},
                         "endpoint":{"graph":"second","port":"out"}}]
    })";
    const auto& registry = catalog.registry();
    const auto converted = sess::migrate_schema1(legacy, registry);
    const auto d = sess::deserialize_session(converted, registry);
    GRAFITE_CHECK(d.composites.size() == 2);
    GRAFITE_CHECK(d.composites[0].type == "local.outer");
    GRAFITE_CHECK(d.composites[0].graph.modules[0].type == "local.inner");
    GRAFITE_CHECK(d.audio_connections[0].source.graph == "first");
    GRAFITE_CHECK(d.audio_connections[0].destination.graph == "second");
    GRAFITE_CHECK(d.composites[0].graph.modules[0].config.empty());
    const sess::SessionBuilder builder(registry, catalog.contracts());
    const auto samples = render(d, builder, true);
    for (auto sample : samples)
        GRAFITE_CHECK_NEAR(sample, 0.125F, 1e-6F);
}

void malformed()
{
    const auto legacy = fixture("gain.session.json");
    const auto bad = [&](const std::string& before, const std::string& after) {
        reject([&] { (void)sess::migrate_schema1(replace_one(legacy, before, after)); });
    };
    bad("\"schema_version\": 1", "\"schema_version\": 2");
    bad("\"schema_version\": 1", "\"schema_version\": 0");
    bad("\"schema_version\": 1", "\"schema_version\": 1.0");
    bad("\"schema_version\": 1", "\"schema_version\": 1, \"schema_version\": 1");
    bad("\"identity\": {", "\"id\": \"hybrid\", \"identity\": {");
    bad("\"identity\": {", "\"identity\": {\"extra\": 1,");
    bad("\"contract_version\": 1", "\"contract_version\": \"1.0\"");
    bad("\"contract_version\": 1", "\"contract_version\": 0");
    bad("\"contract_version\": 1", "\"contract_version\": 4294967296");
    bad("\"module\": \"gain\"", "\"module\": \"gain:extra\"");
    bad("\"module\": \"gain\"", "\"module\": \"gain\", \"extra\": 1");
    bad("\"format\": \"grafite.session\"", "\"format\": \"grafite.host\"");
    bad("\"format\": \"grafite.session\"", "\"format\": \"grafite.session\", \"unknown\": 1");
    bad("\"format\": \"grafite.session\"",
        "\"format\": \"grafite.session\", \"delayed_audio_connections\": []");
    const auto poly = fixture("polyphonic.session.json");
    reject([&] { (void)sess::migrate_schema1(replace_one(poly, "\"polyphony\": {",
        "\"polyphony\": {\"voice_interface\": {}, ")); });
    reject([&] { (void)sess::migrate_schema1(replace_one(poly, "\"polyphony\": {",
        "\"polyphony\": {\"parameter_keys\": \"qualified\", ")); });
    const auto preset = fixture("quiet.preset.json");
    reject([&] { (void)sess::migrate_schema1(replace_one(preset, "\"module\":",
        "\"receiver\": \"gain:parameters\", \"module\":")); });
}

}  // namespace

int main()
{
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    examples(catalog);
    numeric();
    hierarchy(catalog);
    malformed();
}
