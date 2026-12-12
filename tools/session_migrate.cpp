// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include <iostream>

#include "grafite/session/schema_migration.hpp"
#include "grafite/session/session_file.hpp"
#include "grafite/session/builtin_catalog.hpp"

namespace sess = grafite::session;
namespace fs = std::filesystem;

namespace {

// Publish a complete new file without replacing an existing name.
// Unlike rename, creating a hard link fails if the destination exists,
// including a symlink or an alias of the source. Trusted parent required.
void write_new(const fs::path& path, const std::string& text)
{
    sess::detail::check_file_target(path, true);
    const auto parent = path.has_parent_path() ? path.parent_path() : fs::path(".");
    sess::detail::StagingDirectory staging(parent);
    const auto temporary = staging.file();
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) throw sess::SessionFileError("cannot open staging file");
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    output.close();
    if (!output) throw sess::SessionFileError("cannot write staging file");
    std::error_code error;
    fs::create_hard_link(temporary, path, error);
    if (error) throw sess::SessionFileError(
        "cannot publish new file " + path.string() + ": " + error.message());
}

}  // namespace

int main(int argc, char** argv)
{
    const bool builtins = argc == 4 && std::string_view(argv[1]) == "--builtins";
    if (argc != 3 && !builtins) {
        std::cerr << "Usage: grafite_session_migrate [--builtins] INPUT OUTPUT\n";
        return 2;
    }
    try {
        const fs::path input(argv[builtins ? 2 : 1]);
        const fs::path output(argv[builtins ? 3 : 2]);
        sess::ModuleCatalog catalog;
        if (builtins) sess::register_builtin_provider(catalog);
        const auto converted = sess::detail::load_document(input,
            [&](std::string_view text) {
                return builtins ? sess::migrate_schema1(text, catalog.registry())
                                : sess::migrate_schema1(text);
            });
        write_new(output, converted);
        std::cout << "Migrated schema 1 to 2: " << output.string() << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Migration failed: " << e.what() << '\n';
        return 1;
    }
}
