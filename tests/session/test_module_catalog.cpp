// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <memory>
#include <stdexcept>
#include <string>

#include "grafite/session/builtin_catalog.hpp"

using namespace grafite;
using namespace grafite::session;

namespace {

ModuleRegistration recipe(std::string type)
{
    return {{type, "External gain", {{"gain", 0.5, {}}}},
            [](const ModuleConfig& c) {
                return std::make_unique<dsp::GainNode>(
                    1, std::get<double>(c.at("gain")));
            },
            {type, 1, {"input"}, {"output"}, {"control"}, {}}};
}

template<class F>
void reject(F f)
{
    bool rejected = false;
    try {
        f();
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
}

void test_contract_versions()
{
    ModuleCatalog catalog;
    auto exact = recipe("versions.exact");
    exact.contract.version = {1, 2};
    auto compatible = recipe("versions.compatible");
    compatible.contract.version = {1, 2};
    compatible.contract.compatible_since_minor = 1;
    auto invalid = recipe("versions.invalid");
    invalid.contract.compatible_since_minor = 1;
    reject([&] { catalog.register_provider({"versions", 1}, {invalid}); });
    GRAFITE_CHECK(!catalog.find_provider("versions"));
    invalid.contract.version = {0, 0};
    reject([&] { catalog.register_provider({"versions", 1}, {invalid}); });
    catalog.register_provider({"versions", 7}, {exact, compatible});
    const auto& contracts = catalog.contracts();
    (void)contracts.require("versions.exact", {1, 2});
    reject([&] { (void)contracts.require("versions.exact", {1, 1}); });
    (void)contracts.require("versions.compatible", {1, 1});
    (void)contracts.require("versions.compatible", {1, 2});
    reject([&] { (void)contracts.require("versions.compatible", {1, 0}); });
    reject([&] { (void)contracts.require("versions.compatible", {1, 3}); });
    reject([&] { (void)contracts.require("versions.compatible", {2, 1}); });
    reject([&] { (void)contracts.require("versions.compatible", {0, 1}); });
    const auto resolved = contracts.resolve(
        catalog.registry(), "versions.compatible", {1, 1}, {});
    GRAFITE_CHECK((resolved.provided_version == ContractVersion{1, 2}));
    GRAFITE_CHECK(resolved.compatible_since_minor == 1);
    GRAFITE_CHECK(resolved.parameter("control", "gain").default_value == 0.5);
    GRAFITE_CHECK(catalog.provider_for("versions.compatible")->version == 7);
    GRAFITE_CHECK(version_string({1, 10}) == "1.10");
}

void test_catalog()
{
    ModuleCatalog catalog;
    register_builtin_provider(catalog);
    GRAFITE_CHECK(catalog.registry().descriptors().size() == 27);
    GRAFITE_CHECK(catalog.contracts().size() == 27);
    for (const auto& descriptor : catalog.registry().descriptors()) {
        const auto* provider = catalog.provider_for(descriptor.type);
        GRAFITE_CHECK(provider && provider->id == "grafite");
        (void)catalog.contracts().resolve(catalog.registry(), descriptor.type,
                                          1, {});
    }
    const auto ladder = catalog.contracts().resolve(
        catalog.registry(), "grafite.linear_ladder", {1, 0},
        {{"cutoff", 800.0}, {"resonance", 2.0}});
    GRAFITE_CHECK(ladder.index(PortKind::audio_input, "audio") == 0);
    GRAFITE_CHECK(ladder.index(PortKind::audio_input, "cutoff_cv") == 1);
    GRAFITE_CHECK(ladder.index(PortKind::audio_input, "resonance_cv") == 2);
    GRAFITE_CHECK(ladder.index(PortKind::audio_input, "cutoff_octaves") == 3);
    GRAFITE_CHECK(ladder.index(PortKind::audio_output, "audio") == 0);
    GRAFITE_CHECK(ladder.parameter("parameters", "cutoff").default_value == 800);
    GRAFITE_CHECK(ladder.parameter("parameters", "resonance").default_value == 2);
    reject([&] { (void)ladder.parameter("parameters", "q"); });
    reject([&] { (void)catalog.contracts().require("grafite.linear_ladder", {1, 1}); });
    const auto nonlinear = catalog.contracts().resolve(
        catalog.registry(), "grafite.nonlinear_ladder", {1, 0},
        {{"resonance", 5.0}, {"drive", 4.0}});
    GRAFITE_CHECK(nonlinear.index(PortKind::audio_input, "cutoff_octaves") == 3);
    GRAFITE_CHECK(nonlinear.index(PortKind::audio_input, "resonance_cv") == 2);
    GRAFITE_CHECK(nonlinear.parameter("parameters", "resonance").default_value == 5);
    GRAFITE_CHECK(nonlinear.parameter("parameters", "drive").default_value == 4);
    reject([&] { (void)catalog.contracts().require("grafite.nonlinear_ladder", {1, 1}); });
    const auto os = catalog.contracts().resolve(
        catalog.registry(), "grafite.oversampled_ladder", {1, 0},
        {{"factor", std::int64_t{4}}, {"resonance", 5.0}, {"drive", 4.0}});
    GRAFITE_CHECK(os.index(PortKind::audio_input, "cutoff_octaves") == 3);
    GRAFITE_CHECK(os.index(PortKind::audio_input, "resonance_cv") == 2);
    GRAFITE_CHECK(os.parameter("parameters", "resonance").default_value == 5);
    GRAFITE_CHECK(os.parameter("parameters", "drive").default_value == 4);
    GRAFITE_CHECK(std::get<std::int64_t>(os.config.at("factor")) == 4);
    reject([&] { (void)catalog.contracts().require("grafite.oversampled_ladder", {1, 1}); });
    const auto envelope = catalog.contracts().resolve(
        catalog.registry(), "grafite.switchable_adsr", {1, 0}, {});
    GRAFITE_CHECK(envelope.index(PortKind::audio_input, "release_mode") == 3);
    GRAFITE_CHECK(envelope.index(PortKind::audio_output, "complete") == 1);
    const auto policy = catalog.contracts().resolve(
        catalog.registry(), "grafite.release_mode", {1, 0}, {{"mode", 2.0}});
    GRAFITE_CHECK(policy.index(PortKind::audio_output, "mode") == 0);
    GRAFITE_CHECK(policy.parameter("parameters", "mode").default_value == 2);
    reject([&] { (void)catalog.contracts().require("grafite.switchable_adsr", {1, 1}); });
    reject([&] { register_builtin_provider(catalog); });

    const auto* original = catalog.registry().find("grafite.gain");
    const auto* owner = catalog.find_provider("grafite");
    auto bad = recipe("example.bad");
    bad.contract.audio_outputs.clear();
    reject([&] {
        catalog.register_provider({"example", 2},
            {recipe("example.good"), bad});
    });
    GRAFITE_CHECK(catalog.registry().find("grafite.gain") == original);
    GRAFITE_CHECK(catalog.find_provider("grafite") == owner);
    GRAFITE_CHECK(!catalog.registry().find("example.good"));
    GRAFITE_CHECK(!catalog.find_provider("example"));
    GRAFITE_CHECK(!catalog.provider_for("example.good"));
    reject([&] { (void)catalog.contracts().require("example.good", 1); });

    reject([&] { catalog.register_provider({"example", 0},
                                           {recipe("example.good")}); });
    reject([&] { catalog.register_provider({"example", 1}, {}); });
    reject([&] { catalog.register_provider({"example", 1},
                                           {recipe("grafite.gain")}); });
    reject([&] { catalog.register_provider({"example", 1},
        {recipe("example.good"), recipe("example.good")}); });
    bad = recipe("example.bad");
    bad.contract.type = "example.other";
    reject([&] { catalog.register_provider({"example", 1}, {bad}); });
    bad = recipe("example.bad");
    bad.factory = [](const ModuleConfig&) -> std::unique_ptr<Node> {
        return nullptr;
    };
    reject([&] { catalog.register_provider({"example", 1}, {bad}); });
    GRAFITE_CHECK(catalog.registry().descriptors().size() == 27);
    GRAFITE_CHECK(catalog.contracts().size() == 27);

    auto external = recipe("example.good");
    auto value = std::make_shared<double>(0.5);
    std::weak_ptr<double> weak = value;
    external.factory = [value](const ModuleConfig&) {
        return std::make_unique<dsp::GainNode>(1, *value);
    };
    catalog.register_provider({"example", 2}, {std::move(external)});
    value.reset();
    GRAFITE_CHECK(!weak.expired());
    GRAFITE_CHECK(catalog.provider_for("example.good")->version == 2);
    const auto resolved = catalog.contracts().resolve(
        catalog.registry(), "example.good", 1, {});
    GRAFITE_CHECK(resolved.parameter("control", "gain").default_value == 0.5);
    auto first = catalog.registry().create("example.good");
    auto second = catalog.registry().create("example.good");
    GRAFITE_CHECK(first.get() != second.get());

    reject([&] { catalog.register_provider({"example", 3},
                                           {recipe("example.other")}); });
    GRAFITE_CHECK(!catalog.registry().find("example.other"));

    // Configured instances must still satisfy the registered contract.
    auto variant = recipe("other.variable");
    variant.factory = [](const ModuleConfig& c) -> std::unique_ptr<Node> {
        if (std::get<double>(c.at("gain")) == 0.5)
            return std::make_unique<dsp::GainNode>(1, 0.5);
        return std::make_unique<dsp::OscillatorNode>(1, dsp::Waveform::sine);
    };
    catalog.register_provider({"other", 1}, {variant});
    reject([&] { (void)catalog.contracts().resolve(
        catalog.registry(), "other.variable", 1, {{"gain", 0.25}}); });
    GRAFITE_CHECK(catalog.registry().descriptors().size() == 29);
    GRAFITE_CHECK(catalog.contracts().size() == 29);
}

}  // namespace

int main()
{
    test_catalog();
    test_contract_versions();
    return 0;
}
