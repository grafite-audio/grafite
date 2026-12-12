// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <grafite/session/schema_migration.hpp>

int main()
{
    namespace sess = grafite::session;
    const auto legacy = R"({
      "format":"grafite.preset","schema_version":1,
      "identity":{"id":"quiet"},
      "parameters":[{"input":"params","parameter":"gain",
                     "module":"gain","port":"parameters",
                     "type":"grafite.gain","contract_version":1,
                     "unit":"ratio","value":0.25}]
    })";
    const auto migrated = sess::migrate_schema1(legacy);
    const auto preset = sess::deserialize_preset(migrated);
    if (preset.schema_version != 2 || preset.identity.id != "quiet" ||
        preset.parameters.size() != 1) return 1;
    const auto& value = preset.parameters.front();
    if (value.module != "gain" || value.port != "parameters" ||
        value.contract_version != sess::ContractVersion{1, 0} ||
        value.value != 0.25) return 1;
    try {
        (void)sess::migrate_schema1(migrated);
    } catch (const sess::SessionFormatError&) {
        return 0;
    }
    return 1;
}
