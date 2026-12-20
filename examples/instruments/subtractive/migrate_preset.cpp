// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "preset_migration.hpp"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>

#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset_file.hpp"
#include "grafite/session/session_file.hpp"

namespace {

double number(const char* text)
{
    std::size_t end = 0;
    const std::string value(text);
    const auto parsed = std::stod(value, &end);
    if (end != value.size() || !std::isfinite(parsed))
        throw std::invalid_argument("Expected a finite number");
    return parsed;
}

} // namespace

int main(int argc, char** argv)
{
    namespace sess = grafite::session;
    namespace app = grafite::example::subtractive;
    namespace fs = std::filesystem;
    if (argc != 4 && argc != 6) {
        std::cerr << "Usage: grafite_subtractive_migrate_preset "
                  << "SESSION OLD_PRESET NEW_PRESET [RESONANCE_PERCENT DRIVE]\n";
        return 2;
    }
    try {
        const fs::path output(argv[3]);
        std::error_code error;
        const auto status = fs::symlink_status(output, error);
        if ((error && error != std::errc::no_such_file_or_directory) ||
            status.type() != fs::file_type::not_found)
            throw std::invalid_argument("Output must be a new file");
        std::optional<app::LadderMigration> settings;
        if (argc == 6) settings = app::LadderMigration{number(argv[4]), number(argv[5])};
        sess::ModuleCatalog catalog;
        sess::register_builtin_provider(catalog);
        const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());
        const auto target = sess::load_session(argv[1], catalog.registry());
        const auto original = sess::load_preset(argv[2]);
        const auto migrated = app::migrate_preset(original, target, builder, settings);
        // Same-directory staged save, for a trusted directory and one
        // writer. No live session changes or automatic recall.
        sess::save_preset(output, migrated);
        std::cout << "Validated migrated preset: " << output.string() << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Preset migration rejected: " << e.what() << '\n';
        return 1;
    }
}
