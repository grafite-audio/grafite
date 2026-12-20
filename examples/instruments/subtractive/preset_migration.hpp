// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_SUBTRACTIVE_PRESET_MIGRATION_HPP
#define GRAFITE_SUBTRACTIVE_PRESET_MIGRATION_HPP

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "grafite/session/preset.hpp"

namespace grafite::example::subtractive {

struct LadderMigration {
    double resonance_percent;
    double drive;
};

// Application-only semantic migration. No mapping is inferred from Q.
// Keep the original preset and validate the resulting sparse overlay
// with the ordinary session builder before returning it.
inline session::PresetDefinition migrate_preset(
    const session::PresetDefinition& original,
    const session::SessionDefinition& target,
    const session::SessionBuilder& builder,
    std::optional<LadderMigration> ladder = {})
{
    using namespace session;
    validate_preset(original);
    if (target.identity.id != "subtractive")
        throw std::invalid_argument("Expected the subtractive session");

    PresetDefinition result = original;
    result.parameters.clear();
    std::optional<std::string> old_filter;
    bool new_filter = false, old_envelope = false, mode_present = false;
    for (auto v : original.parameters) {
        const bool filter = v.input == "filter" || v.module == "filter";
        const bool envelope = v.input == "amp_env" || v.input == "filter_env" ||
            v.module == "amp_env" || v.module == "filter_env";
        const bool legacy_filter = v.type == "grafite.svf" ||
            v.type == "grafite.modulated_svf";
        const bool legacy_envelope = v.type == "grafite.adsr" ||
            v.type == "grafite.retrigger_adsr";
        if (filter && legacy_filter) {
            if (v.input != "filter" || v.module != "filter" ||
                v.port != "parameters" ||
                v.contract_version != ContractVersion{1, 0} ||
                (old_filter && *old_filter != v.type))
                throw std::invalid_argument("Incompatible legacy filter receiver");
            old_filter = v.type;
            if (v.parameter == "q") {
                if (v.unit != "ratio" || v.value < 0.1 || v.value > 10)
                    throw std::invalid_argument("Invalid legacy Q");
                continue; // Deliberately discard; never reinterpret as k.
            }
            if (v.parameter != "cutoff" || v.unit != "Hz" ||
                v.value < 5 || v.value > 20000)
                throw std::invalid_argument("Invalid legacy cutoff");
            v.type = "grafite.oversampled_ladder";
        } else if (filter) {
            new_filter = true;
        }
        if (envelope && legacy_envelope) {
            if (v.input != v.module ||
                (v.input != "amp_env" && v.input != "filter_env") ||
                v.port != "parameters" ||
                v.contract_version != ContractVersion{1, 0})
                throw std::invalid_argument("Incompatible legacy envelope receiver");
            if (!((v.parameter == "sustain" && v.unit == "ratio") ||
                  ((v.parameter == "attack" || v.parameter == "decay" ||
                    v.parameter == "release") && v.unit == "s")))
                throw std::invalid_argument("Invalid legacy envelope parameter");
            old_envelope = true;
            v.type = "grafite.switchable_adsr";
        }
        if (v.input == "release_mode" || v.module == "release_mode")
            mode_present = true;
        result.parameters.push_back(std::move(v));
    }

    if (old_filter && new_filter)
        throw std::invalid_argument("Mixed legacy and current filter entries");
    if (old_filter.has_value() != ladder.has_value())
        throw std::invalid_argument(old_filter
            ? "SVF migration requires explicit resonance percent and drive"
            : "No legacy SVF entries: do not supply ladder settings");
    const auto resolved = builder.resolve(target);
    const auto require_receiver = [&](const std::string& input,
                                      const std::string& key,
                                      const std::string& type) {
        const auto address = ParameterAddress{"voice", input, key};
        const auto it = resolved.parameter_bindings.find(address);
        if (it == resolved.parameter_bindings.end())
            throw std::invalid_argument("Missing target receiver: " + input);
        const auto& binding = it->second;
        if (!resolved.parameter_queue(address) || binding.module != input ||
            binding.port != "parameters" || binding.type != type ||
            binding.contract_version != ContractVersion{1, 0})
            throw std::invalid_argument("Unexpected target receiver: " + input);
    };
    // Check the expected destinations even for a Q-only sparse input;
    // the session id alone is not proof of the receiver contract.
    require_receiver("filter", "resonance", "grafite.oversampled_ladder");
    require_receiver("filter", "drive", "grafite.oversampled_ladder");
    require_receiver("amp_env", "release", "grafite.switchable_adsr");
    require_receiver("filter_env", "release", "grafite.switchable_adsr");
    require_receiver("release_mode", "mode", "grafite.release_mode");
    std::vector<ParameterValue> additions;
    if (ladder) {
        const auto [resonance, drive] = *ladder;
        if (!(resonance >= 0 && resonance <= 100 && drive >= 0.25 && drive <= 8))
            throw std::invalid_argument("Invalid ladder migration settings");
        additions.push_back({"voice", "filter", "resonance", 6 * (resonance / 100)});
        additions.push_back({"voice", "filter", "drive", drive});
    }
    if (old_envelope) {
        if (mode_present)
            throw std::invalid_argument("Mixed legacy envelopes and release mode");
        additions.push_back({"voice", "release_mode", "mode", 0});
    }
    if (!additions.empty()) {
        auto extra = make_preset(resolved, "voice", original.identity, additions);
        for (auto& v : extra.parameters)
            result.parameters.push_back(std::move(v));
    }
    (void)with_preset(target, builder, "voice", result);
    return result;
}

} // namespace grafite::example::subtractive

#endif // GRAFITE_SUBTRACTIVE_PRESET_MIGRATION_HPP
