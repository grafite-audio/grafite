// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/common/service/host_config.hpp"

using namespace grafite::app::service;
namespace hc = grafite::app::service::host_config;

namespace {
template<class F> void reject(F action)
{
    bool rejected = false;
    try { action(); } catch (const std::exception&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

hc::Json parse(const char* text)
{
    return grafite::session::detail::Parser(text).parse();
}

struct Source {
    std::string name;
    std::optional<std::int32_t> unique_id;
};
struct Unstable { std::string name; };

void check_config()
{
    auto object = hc::as<hc::Json::Object>(parse(
        R"({"backend":"null","listen":0,"output_protection":false})"),
        "object");
    ServiceOptions o;
    hc::apply_common(o, object);
    hc::require_empty(object);
    GRAFITE_CHECK(o.backend == "null" && o.listen == 0 && !o.protect_output);
    GRAFITE_CHECK(parse_common(o, "--no-listen", "--no-listen", ""));
    GRAFITE_CHECK(!o.listen);
    GRAFITE_CHECK(parse_common(o, "--output-protection=on",
                              "--output-protection", "on"));
    GRAFITE_CHECK(o.protect_output);
    const auto defaults = alsa_sizes(o, 512);
    GRAFITE_CHECK(defaults.first == 512 && defaults.second == 2048);
    o.period_frames = 256;
    GRAFITE_CHECK(alsa_sizes(o, 512).second == 1024);
    o.buffer_frames = 128;
    reject([&] { (void)alsa_sizes(o, 512); });
    object = hc::as<hc::Json::Object>(parse(R"({"token":"secret"})"), "object");
    hc::apply_common(o, object);
    reject([&] { hc::require_empty(object); });
    reject([] { (void)hc::selector(parse(R"({"name":"A","index":1})")); });
    reject([] { (void)hc::selector(parse(R"({"uid":0})")); });
    reject([] { (void)hc::selector(parse(R"({"index":-1})")); });

    const std::vector<Source> sources{{"A", 101}, {"B", -55}, {"A", 102}};
    const auto uid = hc::selector(parse(R"({"uid":-55})"));
    const auto name = hc::selector(parse(R"({"name":"B"})"));
    GRAFITE_CHECK(hc::resolve(uid, sources) == 1);
    GRAFITE_CHECK(hc::resolve(name, sources) == 1);
    GRAFITE_CHECK(hc::resolve(hc::selector(parse(R"({"index":0})")), sources) == 0);
    reject([&] { (void)hc::resolve(hc::selector(parse(R"({"name":"A"})")), sources); });
    reject([&] { (void)hc::resolve(hc::selector(parse(R"({"uid":999})")), sources); });
    reject([&] { (void)hc::resolve(hc::selector(parse(R"({"index":3})")), sources); });
    const std::vector<Source> ambiguous_uid{{"A", 101}, {"B", 101}};
    reject([&] { (void)hc::resolve(hc::selector(parse(R"({"uid":101})")), ambiguous_uid); });
    const std::vector<Unstable> alsa{{"B"}};
    GRAFITE_CHECK(hc::resolve(name, alsa) == 0);
    reject([&] { (void)hc::resolve(uid, alsa); });
    const auto plan = hc::bindings(parse(
        R"([{"queue":"keyboard","mode":"merged","source":{"name":"B"}}])"));
    GRAFITE_CHECK(plan.size() == 1 && plan[0].merged && plan[0].queue == "keyboard");
    reject([] { (void)hc::bindings(parse(
        R"([{"queue":"keyboard","mode":"unknown","source":{"index":0}}])")); });
}
} // namespace

int main() { check_config(); }
