// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_SESSION_FILE_HPP
#define GRAFITE_SESSION_SESSION_FILE_HPP

#include <array>
#include <filesystem>
#include <fstream>
#include <random>
#include <system_error>

#include "grafite/session/session_json.hpp"

namespace grafite::session {

class SessionFileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

namespace detail {

namespace fs = std::filesystem;

inline void check_file_target(const fs::path& path, bool allow_missing)
{
    if (path.empty() || path.filename().empty())
        throw SessionFileError("expected a file path");
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if (allow_missing && (status.type() == fs::file_type::not_found ||
                          error == std::errc::no_such_file_or_directory)) return;
    if (error) throw SessionFileError(error.message());
    if (!fs::is_regular_file(status))
        throw SessionFileError("expected a regular file (not a symlink)");
}

/// Reserve a unique staging directory in the same parent filesystem.
/// Trusted parent directory required; never remove a directory we did
/// not create. Destructor is best-effort cleanup, including failures.
class StagingDirectory {
public:
    explicit StagingDirectory(const fs::path& parent)
    {
        std::random_device random;
        for (unsigned attempt = 0; attempt < 64; ++attempt) {
            auto path = parent / (".grafite-save-" + std::to_string(random()) +
                                  "-" + std::to_string(random()));
            std::error_code error;
            if (fs::create_directory(path, error)) {
                path_ = std::move(path);
                return;
            }
            if (error && error != std::errc::file_exists)
                throw SessionFileError("cannot create staging directory: " +
                                       error.message());
        }
        throw SessionFileError("cannot reserve staging directory");
    }

    ~StagingDirectory()
    {
        std::error_code error;
        fs::remove_all(path_, error);
    }

    StagingDirectory(const StagingDirectory&) = delete;
    StagingDirectory& operator=(const StagingDirectory&) = delete;

    fs::path file() const { return path_ / "session.json"; }

private:
    fs::path path_;
};

}  // namespace detail

namespace detail {

template<class Decode>
auto load_document(const std::filesystem::path& path, Decode decode)
{
    try {
        detail::check_file_target(path, false);
        std::ifstream input(path, std::ios::binary);
        if (!input) throw SessionFileError("cannot open file");
        std::string text;
        std::array<char, 8192> chunk{};
        while (input) {
            input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
            const auto size = static_cast<std::size_t>(input.gcount());
            if (size > detail::max_document_bytes - text.size())
                throw SessionFileError("document size limit");
            text.append(chunk.data(), size);
        }
        if (input.bad() || !input.eof()) throw SessionFileError("cannot read file");
        return decode(text);
    } catch (const SessionFormatError& e) {
        throw SessionFormatError(path.string() + ": " + e.what());
    } catch (const std::exception& e) {
        throw SessionFileError(path.string() + ": " + e.what());
    }
}

}  // namespace detail

/// Read at most the document limit, even if a file grows after opening.
/// Registry-independent structural decoding; no graph construction.
[[nodiscard]] inline SessionDefinition load_session(const std::filesystem::path& path)
{
    return detail::load_document(path,
        [](std::string_view text) { return deserialize_session(text); });
}

/// Preferred for user-edited files. Normalize options using descriptors.
[[nodiscard]] inline SessionDefinition load_session(const std::filesystem::path& path,
                                                     const ModuleRegistry& registry)
{
    return detail::load_document(path,
        [&](std::string_view text) { return deserialize_session(text, registry); });
}

namespace detail {

/// Serialize first; then write and close a sibling staging file before
/// renaming over the destination. Never truncate the original in place.
/// On normal local filesystems the rename is atomic. No fsync/power-loss
/// durability, preservation of old metadata, writer locking, or safety
/// against concurrent hostile directory modifications is promised.
template<class Encode>
void save_document(const std::filesystem::path& path, Encode encode)
{
    try {
        const auto text = encode();
        detail::check_file_target(path, true);
        const auto parent = path.has_parent_path() ? path.parent_path() :
                            std::filesystem::path(".");
        detail::StagingDirectory staging(parent);
        const auto temporary = staging.file();
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output) throw SessionFileError("cannot open staging file");
            output.write(text.data(), static_cast<std::streamsize>(text.size()));
            output.flush();
            if (!output) throw SessionFileError("cannot write staging file");
            output.close();
            if (!output) throw SessionFileError("cannot close staging file");
        }
        detail::check_file_target(path, true);
        std::error_code error;
        std::filesystem::rename(temporary, path, error);
        if (error) throw SessionFileError("cannot replace file: " + error.message());
    } catch (const SessionFormatError& e) {
        throw SessionFormatError(path.string() + ": " + e.what());
    } catch (const std::exception& e) {
        throw SessionFileError(path.string() + ": " + e.what());
    }
}

}  // namespace detail

/// Stage a complete serialized session before replacing an existing file.
inline void save_session(const std::filesystem::path& path,
                         const SessionDefinition& definition,
                         JsonStyle style = JsonStyle::readable)
{
    detail::save_document(path,
        [&] { return serialize_session(definition, style); });
}

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_SESSION_FILE_HPP
