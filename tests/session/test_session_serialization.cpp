// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <locale>
#include <random>
#include <string>
#include <string_view>

#include "grafite/session/session_file.hpp"
#include "grafite/dsp/builtin_modules.hpp"

namespace sess = grafite::session;
namespace fs = std::filesystem;

namespace {

template<class Exception, class F>
void reject(F f, std::string_view expected = {})
{
    bool rejected = false;
    try {
        f();
    } catch (const Exception& e) {
        rejected = true;
        const auto actual = std::string_view(e.what());
        const auto diagnostic = "Expected diagnostic substring: " +
            std::string(expected) + "\nActual diagnostic: " + e.what();
        GRAFITE_CHECK_MSG(actual.find(expected) != std::string_view::npos,
                          diagnostic.c_str());
    }
    GRAFITE_CHECK(rejected);
}

std::string replace_one(std::string text, const std::string& before,
                        const std::string& after)
{
    const auto position = text.find(before);
    GRAFITE_CHECK(position != std::string::npos);
    text.replace(position, before.size(), after);
    return text;
}

// Exercise every schema field; graph semantics are tested separately in
// session_definition. The codec deliberately does not instantiate modules.
sess::SessionDefinition definition()
{
    sess::SessionDefinition d;
    d.identity = {"session_a", "Caf\xc3\xa9 \xf0\x9f\x8e\xb5 \"\\\n\t"};
    d.processing = {44100, 256, 64};
    sess::GraphDefinition g;
    g.identity = {"graph_a", "Graph A"};
    g.modules = {{{"module_a", "Module"}, "test.module", 7,
                  {{"count", std::int64_t{9007199254740993LL}},
                   {"min", std::numeric_limits<std::int64_t>::min()},
                   {"max", std::numeric_limits<std::int64_t>::max()},
                   {"level", 1.0}, {"negative_zero", -0.0},
                   {"small", std::numeric_limits<double>::min()},
                   {"subnormal", std::numeric_limits<double>::denorm_min()},
                   {"large", std::numeric_limits<double>::max()},
                   {"fraction", 0.12345678901234567},
                   {"label", std::string("A\0B", 3)}}}};
    g.audio_inputs = {{{"in", ""}, 2}};
    g.audio_outputs = {{{"out", ""}, 2}};
    g.event_inputs = {{"control", ""}};
    g.event_outputs = {{"events_out", ""}};
    g.audio_connections = {{{"module_a", "audio"}, {"module_b", "audio"}}};
    g.event_connections = {{{"module_a", "event"}, {"module_b", "event"}}};
    g.audio_input_connections = {{"in", {"module_a", "audio"}}};
    g.audio_output_connections = {{{"module_b", "audio"}, "out"}};
    g.event_input_connections = {{"control", {"module_a", "params"}}};
    g.event_output_connections = {{{"module_b", "event"}, "events_out"}};
    g.parameters = {{"control", {"module_a", "params"}, "gain"}};
    g.parameter_buses = {{"control", {"module_a", "params"}}};
    d.graphs.push_back(g);
    auto second = g;
    second.identity.id = "graph_b";
    d.graphs.push_back(second);
    d.audio_connections = {{{"graph_a", "out"}, {"graph_b", "in"}}};
    d.audio_inputs = {{{"input", ""}, {"graph_a", "in"}}};
    d.audio_outputs = {{{"monitor", ""}, {"graph_a", "out"}},
                       {{"main", ""}, {"graph_b", "out"}}};
    d.event_inputs = {{{"control", ""}, {"graph_a", "control"}, 128}};
    d.parameter_state = {{"graph_a", "control", "gain", 0.75}};
    return d;
}

struct CommaDecimal : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
};

void round_trip()
{
    const auto d = definition();
    const auto old_locale = std::locale();
    std::locale::global(std::locale(old_locale, new CommaDecimal));
    const auto text = sess::serialize_session(d);
    const auto compact = sess::serialize_session(d, sess::JsonStyle::compact);
    const auto decoded = sess::deserialize_session(text);
    std::locale::global(old_locale);
    GRAFITE_CHECK(text.size() > compact.size());
    GRAFITE_CHECK(text.back() == '\n');
    GRAFITE_CHECK(sess::serialize_session(decoded) == text);
    GRAFITE_CHECK(sess::serialize_session(sess::deserialize_session(compact),
                                         sess::JsonStyle::compact) == compact);
    GRAFITE_CHECK(decoded.identity.label == d.identity.label);
    GRAFITE_CHECK(decoded.processing.sample_rate == 44100);
    GRAFITE_CHECK(decoded.graphs[0].identity.id == "graph_a");
    GRAFITE_CHECK(decoded.graphs[1].identity.id == "graph_b");
    GRAFITE_CHECK(decoded.audio_outputs[0].identity.id == "monitor");
    GRAFITE_CHECK(decoded.audio_outputs[1].identity.id == "main");
    const auto& config = decoded.graphs[0].modules[0].config;
    GRAFITE_CHECK(config == d.graphs[0].modules[0].config);
    GRAFITE_CHECK(std::signbit(std::get<double>(config.at("negative_zero"))));
    GRAFITE_CHECK(std::holds_alternative<double>(config.at("level")));
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("count")) == 9007199254740993LL);
    GRAFITE_CHECK(std::get<std::string>(config.at("label")).size() == 3);

    auto newer = d;
    newer.graphs[0].modules[0].contract_version = {1, 10};
    const auto versioned = sess::serialize_session(newer, sess::JsonStyle::compact);
    GRAFITE_CHECK(versioned.find("\"contract_version\":\"1.10\"") != std::string::npos);
    GRAFITE_CHECK((sess::deserialize_session(versioned).graphs[0].modules[0]
                   .contract_version == sess::ContractVersion{1, 10}));
    newer.graphs[0].modules[0].contract_version = {4294967295U, 4294967295U};
    const auto max_version = sess::deserialize_session(sess::serialize_session(newer));
    GRAFITE_CHECK((max_version.graphs[0].modules[0].contract_version ==
                   sess::ContractVersion{4294967295U, 4294967295U}));
    newer.graphs[0].modules[0].contract_version = {0, 0};
    reject<sess::SessionFormatError>([&] {
        (void)sess::serialize_session(newer);
    }, "contract");
    auto bad_endpoint = d;
    bad_endpoint.graphs[0].audio_connections[0].source.port = "audio:extra";
    reject<sess::SessionFormatError>([&] {
        (void)sess::serialize_session(bad_endpoint);
    }, "endpoint");
    GRAFITE_CHECK(compact.find("\"identity\"") == std::string::npos);
    GRAFITE_CHECK(compact.find("\"module_a:audio\"") != std::string::npos);
    GRAFITE_CHECK(compact.find("\"graph_a:out\"") != std::string::npos);
    GRAFITE_CHECK((decoded.graphs[0].modules[0].contract_version ==
                  sess::ContractVersion{7, 0}));

    // Empty optional collections and labels normalize to omitted fields.
    sess::SessionDefinition empty;
    empty.identity = {"minimal", ""};
    const auto minimal = sess::serialize_session(empty, sess::JsonStyle::compact);
    GRAFITE_CHECK(minimal.find("\"audio_inputs\"") == std::string::npos);
    GRAFITE_CHECK(sess::deserialize_session(minimal).graphs.empty());
}

void malformed()
{
    sess::SessionDefinition d;
    d.identity = {"test", "ASCII"};
    const auto valid = sess::serialize_session(d, sess::JsonStyle::compact);
    const auto parse_bad = [](const std::string& text, std::string_view message = {}) {
        reject<sess::SessionFormatError>([&] {
            (void)sess::deserialize_session(text);
        }, message);
    };
    parse_bad("");
    parse_bad(valid + "{}");
    parse_bad("[" + valid + "]");
    parse_bad(replace_one(valid, "\"schema_version\":2", "\"schema_version\":1"),
              "unsupported session schema");
    parse_bad(replace_one(valid, "\"schema_version\":2", "\"schema_version\":0"));
    parse_bad(replace_one(valid, "\"schema_version\":2",
                          "\"schema_version\":4294967296"));
    parse_bad(replace_one(valid, "\"schema_version\":2", "\"schema_version\":2.0"));
    parse_bad(replace_one(valid, "\"schema_version\":2", "\"schema_version\":01"));
    parse_bad(replace_one(valid, "\"schema_version\":2", "\"schema_version\":-1"));
    parse_bad(replace_one(valid, "\"schema_version\":2",
                          "\"schema_version\":2,\"schema_version\":2"), "duplicate");
    parse_bad(replace_one(valid, "\"schema_version\":2",
                          "\"schema_version\":2,\"unexpected\":null"), "unknown");
    parse_bad(replace_one(valid, "\"graphs\":[]", "\"graphs\":{}"), "graphs");
    parse_bad(replace_one(valid, "\"graphs\":[]", "\"graphs\":[{}]"), "[0]");
    parse_bad(replace_one(valid, "\"graphs\":[],", ""), "graphs");
    parse_bad(replace_one(valid, "grafite.session", "other.session"), "format");
    parse_bad(replace_one(valid, "\"label\":\"ASCII\"", "\"label\":false"), "label");
    parse_bad(replace_one(valid, "\"label\":\"ASCII\"",
                          "\"label\":\"\\uD800\""), "unexpected");
    parse_bad(replace_one(valid, "\"label\":\"ASCII\"",
                          "\"label\":\"\\uDC00\""), "surrogate");
    parse_bad(replace_one(valid, "\"label\":\"ASCII\"",
                          "\"label\":\"\\uD800\\u0000\""), "surrogate");
    parse_bad(replace_one(valid, "ASCII", "\xc0\xaf"), "UTF-8");
    parse_bad(replace_one(valid, "ASCII", "\xed\xa0\x80"), "UTF-8");
    parse_bad(replace_one(valid, "ASCII", "a\nb"), "control");
    parse_bad(replace_one(valid, "ASCII", "\\q"), "escape");
    parse_bad(replace_one(valid, "\"sample_rate\":48000",
                          "\"sample_rate\":1e9999"), "real");
    parse_bad(replace_one(valid, "\"sample_rate\":48000",
                          "\"sample_rate\":1e-9999"), "real");
    parse_bad(replace_one(valid, "\"sample_rate\":48000",
                          "\"sample_rate\":1e"), "exponent");
    parse_bad(replace_one(valid, "\"max_block_size\":512",
                          "\"max_block_size\":-2"), "integer");
    parse_bad(replace_one(valid, "\"graphs\":[]", "\"graphs\":[{},]"));
    GRAFITE_CHECK(sess::deserialize_session(replace_one(valid, "ASCII",
        "\\u00e9\\uD83C\\uDFB5")).identity.label == "\xc3\xa9\xf0\x9f\x8e\xb5");
    GRAFITE_CHECK(sess::deserialize_session(replace_one(valid, "ASCII",
        "\\b\\f\\r\\/")).identity.label == "\b\f\r/");

    const auto complete = sess::serialize_session(definition(), sess::JsonStyle::compact);
    parse_bad(replace_one(complete, "\"count\":9007199254740993",
                          "\"count\":9223372036854775808"), "integer");
    parse_bad(replace_one(complete, "\"level\":1.0", "\"level\":true"), "option");
    parse_bad(replace_one(complete, "\"level\":1.0", "\"level\":null"), "option");
    parse_bad(replace_one(complete, "\"level\":1.0", "\"level\":[]"), "option");
    parse_bad(replace_one(complete, "\"level\":1.0",
                          "\"level\":{\"real\":1}"), "option");

    for (const auto* bad : {"1", "0.0", "01.0", "1.01", "1.", ".1",
                            "1.0.0", "+1.0", "1.-1", "1. 0",
                            "4294967296.0", "1.4294967296"})
        parse_bad(replace_one(complete, "\"contract_version\":\"7.0\"",
                    std::string("\"contract_version\":\"") + bad + "\""),
                  "contract version");
    parse_bad(replace_one(complete, "\"contract_version\":\"7.0\"",
                          "\"contract_version\":7"), "contract version");
    for (const auto* bad : {"module_a", ":audio", "module_a:",
                            "module_a:audio:extra", "bad/id:audio", "a: b"})
        parse_bad(replace_one(complete, "\"module_a:audio\"",
                    std::string("\"") + bad + "\""), "endpoint");
    parse_bad(replace_one(complete, "\"module_a:audio\"",
                          "{\"module\":\"module_a\",\"port\":\"audio\"}"),
              "endpoint");
    parse_bad(replace_one(valid, "\"id\":\"test\"",
                          "\"identity\":{\"id\":\"test\"}"), "id");

    // Exhaustion bounds are enforced before schema decoding.
    parse_bad(std::string(49, '[') + "0" + std::string(49, ']'), "structure limit");
    parse_bad(std::string(8 * 1024 * 1024 + 1, ' '), "document size");
    parse_bad("\"" + std::string(1024 * 1024 + 1, 'a') + "\"", "string size");
    std::string many = "[";
    for (unsigned i = 0; i < 250000; ++i) many += "0,";
    many += "0]";
    parse_bad(many, "structure limit");
    parse_bad(std::string(129, '1'), "number size");

    d.schema_version = 1;
    reject<sess::SessionFormatError>([&] { (void)sess::serialize_session(d); }, "schema");
    d.schema_version = 2;
    d.identity.label = "\xc0\xaf";
    reject<sess::SessionFormatError>([&] { (void)sess::serialize_session(d); }, "UTF-8");
    d.identity.label = "";
    d.processing.sample_rate = std::numeric_limits<double>::infinity();
    reject<sess::SessionFormatError>([&] { (void)sess::serialize_session(d); }, "nonfinite");
}

void numeric_regression()
{
    auto d = definition();
    auto& config = d.graphs[0].modules[0].config;
    std::mt19937_64 random(0x47524146495445ULL);
    for (unsigned i = 0; i < 512; ++i) {
        const auto bits = random();
        const auto x = std::bit_cast<double>(bits);
        if (!std::isfinite(x)) continue;
        config["random"] = x;
        const auto restored = sess::deserialize_session(
            sess::serialize_session(d, sess::JsonStyle::compact));
        const auto y = std::get<double>(
            restored.graphs[0].modules[0].config.at("random"));
        GRAFITE_CHECK(std::bit_cast<std::uint64_t>(y) == bits);
    }
}

// Deterministic mutations of real serialized documents. Accepted inputs
// must re-serialize and re-parse to the same canonical representation.
void mutation_regression()
{
    std::mt19937 random(17);
    const auto original = sess::serialize_session(definition(),
                                                  sess::JsonStyle::compact);
    for (unsigned i = 0; i < 1000; ++i) {
        auto text = original;
        const auto position = random() % text.size();
        switch (i % 3) {
        case 0: text.erase(position, 1); break;
        case 1: text[position] = static_cast<char>(random() & 255); break;
        default: text.insert(position, 1, static_cast<char>(random() & 255)); break;
        }
        try {
            const auto decoded = sess::deserialize_session(text);
            const auto canonical = sess::serialize_session(decoded);
            GRAFITE_CHECK(sess::serialize_session(
                sess::deserialize_session(canonical)) == canonical);
        } catch (const sess::SessionFormatError&) {
            // Invalid input is the expected result for most mutations.
        }
    }
}

// A custom descriptor allows testing both numerical boundaries without
// allocating audio buffers for extreme channel counts.
void registered_options()
{
    using namespace grafite;
    ModuleRegistry registry;
    dsp::register_builtin_modules(registry);
    registry.register_module({"test.numeric", "Numeric", {
        {"count", std::int64_t{0}, {}}, {"level", 0.0, {}},
        {"name", std::string("a"), {"a", "b"}}}},
        [](const ModuleConfig&) { return std::make_unique<dsp::GainNode>(1); });

    sess::SessionDefinition d;
    d.identity = {"typed", ""};
    sess::GraphDefinition g;
    g.identity = {"graph", ""};
    g.modules = {{{"m", ""}, "test.numeric", 1,
                  {{"count", std::int64_t{2}}, {"level", 1.0},
                   {"name", std::string("a")}}}};
    d.graphs.push_back(g);
    const auto original = sess::serialize_session(d, sess::JsonStyle::compact);
    const auto input = [&](const std::string& count, const std::string& level) {
        return replace_one(replace_one(original, "\"count\":2",
                                       "\"count\":" + count),
                           "\"level\":1.0", "\"level\":" + level);
    };
    const auto normalize = [&](const std::string& count, const std::string& level) {
        const auto parsed = sess::deserialize_session(input(count, level), registry);
        return parsed.graphs[0].modules[0].config;
    };
    auto config = normalize("2.0", "1");
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("count")) == 2);
    GRAFITE_CHECK(std::get<double>(config.at("level")) == 1.0);
    config = normalize("2e2", "9007199254740992");
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("count")) == 200);
    GRAFITE_CHECK(std::get<double>(config.at("level")) == 9007199254740992.0);
    config = normalize("9007199254740993.0", "-9223372036854775808");
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("count")) == 9007199254740993LL);
    GRAFITE_CHECK(std::get<double>(config.at("level")) == -0x1p63);
    config = normalize("9223372036854775807.0", "-0");
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("count")) ==
                  std::numeric_limits<std::int64_t>::max());
    GRAFITE_CHECK(std::signbit(std::get<double>(config.at("level"))));
    config = normalize("-92233720368547758080e-1", "1e-3");
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("count")) ==
                  std::numeric_limits<std::int64_t>::min());
    GRAFITE_CHECK(std::get<double>(config.at("level")) == 0.001);
    config = normalize("0.000e999999", "1");
    GRAFITE_CHECK(std::get<std::int64_t>(config.at("count")) == 0);

    const auto bad = [&](const std::string& count, const std::string& level) {
        reject<sess::SessionFormatError>([&] { (void)normalize(count, level); });
    };
    bad("2.0000000000000001", "1");
    bad("2.5", "1");
    bad("2e-999999", "1");
    bad("2e999999", "1");
    bad("9223372036854775808.0", "1");
    bad("-9223372036854775809.0", "1");
    bad("\"2\"", "1");
    bad("true", "1");
    bad("2", "9007199254740993");
    bad("2", "9223372036854775807");
    bad("2", "9223372036854775808");
    bad("2", "\"1\"");
    bad("2", "null");

    reject<sess::SessionFormatError>([&] {
        (void)sess::deserialize_session(replace_one(original,
            "\"name\":\"a\"", "\"name\":\"c\""), registry);
    }, "option");
    reject<sess::SessionFormatError>([&] {
        (void)sess::deserialize_session(replace_one(original,
            "\"count\":2", "\"other\":2"), registry);
    }, "unknown module option");
    reject<sess::SessionFormatError>([&] {
        (void)sess::deserialize_session(replace_one(original,
            "test.numeric", "test.unknown"), registry);
    }, "unknown module type");

    // Registry-independent decoding and strict C++ registry behavior.
    const auto raw = sess::deserialize_session(input("2.0", "1"));
    const auto& raw_config = raw.graphs[0].modules[0].config;
    GRAFITE_CHECK(std::holds_alternative<double>(raw_config.at("count")));
    GRAFITE_CHECK(std::holds_alternative<std::int64_t>(raw_config.at("level")));
    reject<std::invalid_argument>([&] {
        (void)registry.resolve("test.numeric", raw_config);
    });
    const auto normalized = sess::deserialize_session(input("2.0", "1"), registry);
    const auto canonical = sess::serialize_session(normalized, sess::JsonStyle::compact);
    GRAFITE_CHECK(canonical == original);
}

struct TestDirectory {
    fs::path path;
    TestDirectory()
    {
        std::random_device random;
        for (unsigned i = 0; i < 64; ++i) {
            auto candidate = fs::temp_directory_path() /
                ("grafite-session-test-" + std::to_string(random()) +
                 "-" + std::to_string(random()));
            if (fs::create_directory(candidate)) {
                path = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("cannot create test directory");
    }
    ~TestDirectory()
    {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

void file_round_trip()
{
    TestDirectory directory;
    const auto file = directory.path / "session.json";
    auto d = definition();
    sess::save_session(file, d);
    const auto old = sess::serialize_session(sess::load_session(file));
    GRAFITE_CHECK(old == sess::serialize_session(d));
    d.identity.label = "Updated";
    sess::save_session(file, d, sess::JsonStyle::compact);
    GRAFITE_CHECK(sess::load_session(file).identity.label == "Updated");
    const auto saved = sess::serialize_session(sess::load_session(file));
    d.processing.sample_rate = std::numeric_limits<double>::quiet_NaN();
    reject<sess::SessionFormatError>([&] { sess::save_session(file, d); }, "session.json");
    GRAFITE_CHECK(sess::serialize_session(sess::load_session(file)) == saved);
    d.processing.sample_rate = 44100;
    reject<sess::SessionFileError>([&] {
        sess::save_session(directory.path, d);
    }, "regular file");
    reject<sess::SessionFileError>([&] {
        sess::save_session(directory.path / "missing" / "session.json", d);
    });
    GRAFITE_CHECK(std::distance(fs::directory_iterator(directory.path),
                                fs::directory_iterator()) == 1);
    reject<sess::SessionFileError>([&] {
        (void)sess::load_session(directory.path / "absent.json");
    }, "absent.json");

    std::error_code error;
    const auto symlink = directory.path / "link.json";
    fs::create_symlink(file, symlink, error);
    if (!error) {
        reject<sess::SessionFileError>([&] { sess::save_session(symlink, d); });
        reject<sess::SessionFileError>([&] { (void)sess::load_session(symlink); });
        GRAFITE_CHECK(sess::serialize_session(sess::load_session(file)) == saved);
    }
    const auto broken = directory.path / "broken.json";
    { std::ofstream out(broken); out << "{"; }
    reject<sess::SessionFormatError>([&] { (void)sess::load_session(broken); }, "broken.json");
    const auto large = directory.path / "large.json";
    { std::ofstream out(large, std::ios::binary);
      out.seekp(8 * 1024 * 1024); out.put(' '); }
    reject<sess::SessionFileError>([&] { (void)sess::load_session(large); }, "size limit");
}

}  // namespace

int main()
{
    round_trip();
    malformed();
    numeric_regression();
    mutation_regression();
    registered_options();
    file_round_trip();
}
