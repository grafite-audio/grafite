// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#include <grafite/client/client.hpp>
#include "../common/bounded_json.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace grafite::client {
namespace {

using grafite::detail::json::Json;
using grafite::detail::json::Number;

class File {
public:
    explicit File(int fd) noexcept : fd_(fd) {}
    ~File() { if (fd_ >= 0) ::close(fd_); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    int get() const noexcept { return fd_; }
    int release() noexcept { return std::exchange(fd_, -1); }
private:
    int fd_;
};

struct DirectoryCloser {
    void operator()(DIR* d) const noexcept { if (d) ::closedir(d); }
};

bool hex(std::string_view s, std::size_t n)
{
    return s.size() == n && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

std::string directory_path()
{
    const char* configured = std::getenv("GRAFITE_RUNTIME_DIR");
    if (!configured) return "/tmp/grafite-" + std::to_string(::geteuid());
    std::string path(configured);
    if (path.size() < 2 || path.front() != '/' || path.back() == '/')
        throw std::invalid_argument("GRAFITE_RUNTIME_DIR must be an absolute directory path");
    return path;
}

[[noreturn]] void malformed()
{ throw ProtocolError("invalid runtime descriptor"); }

template<class T>
const T& field(const Json::Object& o, const char* k)
{
    const auto p = o.find(k);
    if (p == o.end()) malformed();
    if (const auto* v = std::get_if<T>(&p->second.data)) return *v;
    malformed();
}

std::uint64_t integer(const Json::Object& o, const char* k)
{
    const auto& s = field<Number>(o, k).text;
    if (s.empty() || (s.size() > 1 && s.front() == '0')) malformed();
    std::uint64_t n{};
    const auto p = std::from_chars(s.data(), s.data() + s.size(), n);
    if (p.ec != std::errc{} || p.ptr != s.data() + s.size()) malformed();
    return n;
}

struct Record {
    LocalInstance info;
    std::string token;
};

Record parse(std::string_view bytes, std::string_view instance)
{
    try {
        const auto json = grafite::detail::json::Parser<ProtocolError>(
            bytes, {4096, 128, 32, 4, 32}).parse();
        const auto* o = std::get_if<Json::Object>(&json.data);
        if (!o || integer(*o, "version") != 1 ||
            field<std::string>(*o, "service") != "grafited" ||
            field<std::string>(*o, "instance") != instance) malformed();
        const auto pid = integer(*o, "pid"), port = integer(*o, "port");
        const auto& token = field<std::string>(*o, "token");
        if (!pid || !port || port > 65535 || !hex(token, 64)) malformed();
        return {{std::string(instance), pid, static_cast<unsigned>(port)}, token};
    } catch (const ProtocolError&) {
        // Never propagate descriptor contents or bearer credentials.
        malformed();
    }
}

bool live(int fd)
{
    for (;;) {
        if (::flock(fd, LOCK_SH | LOCK_NB) == 0) return false;
        if (errno == EINTR) continue;
        if (errno == EWOULDBLOCK || errno == EAGAIN || errno == EACCES) return true;
        throw TransportError("runtime descriptor lock failed");
    }
}

std::string read_record(int fd)
{
    std::string bytes;
    std::array<char, 1024> buffer{};
    while (bytes.size() <= 4096) {
        const auto n = ::read(fd, buffer.data(),
                             std::min(buffer.size(), 4097 - bytes.size()));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) throw TransportError("runtime descriptor read failed");
        if (!n) return bytes;
        bytes.append(buffer.data(), static_cast<std::size_t>(n));
    }
    throw ProtocolError("oversized runtime descriptor");
}

std::vector<Record> records()
{
    File root(::open(directory_path().c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (root.get() < 0) {
        if (errno == ENOENT) return {};
        throw TransportError("cannot open runtime directory");
    }
    struct stat s{};
    if (::fstat(root.get(), &s) < 0 || !S_ISDIR(s.st_mode) ||
        s.st_uid != ::geteuid() || (s.st_mode & 07777) != 0700)
        throw ProtocolError("unsafe runtime directory");

    // fdopendir owns a duplicate of the validated directory; all
    // descriptor opens remain relative to the original validated fd.
    File duplicate(::fcntl(root.get(), F_DUPFD_CLOEXEC, 0));
    if (duplicate.get() < 0) throw TransportError("cannot duplicate runtime directory");
    std::unique_ptr<DIR, DirectoryCloser> dir(::fdopendir(duplicate.get()));
    if (!dir) throw TransportError("cannot enumerate runtime directory");
    (void)duplicate.release();

    std::vector<Record> found;
    constexpr std::string_view prefix = "grafited-", suffix = ".json";
    for (;;) {
        errno = 0;
        const auto* entry = ::readdir(dir.get());
        if (!entry) {
            if (errno) throw TransportError("runtime directory enumeration failed");
            break;
        }
        const std::string_view name(entry->d_name);
        if (name.size() != prefix.size() + 32 + suffix.size() ||
            !name.starts_with(prefix) || !name.ends_with(suffix)) continue;
        const auto id = name.substr(prefix.size(), 32);
        if (!hex(id, 32)) continue;
        File fd(::openat(root.get(), entry->d_name,
                         O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
        if (fd.get() < 0) {
            if (errno == ENOENT) continue;
            throw TransportError("cannot open runtime descriptor");
        }
        if (::fstat(fd.get(), &s) < 0 || !S_ISREG(s.st_mode) ||
            s.st_uid != ::geteuid() || (s.st_mode & 07777) != 0600)
            throw ProtocolError("unsafe runtime descriptor");
        if (live(fd.get())) found.push_back(parse(read_record(fd.get()), id));
    }
    std::sort(found.begin(), found.end(), [](const Record& a, const Record& b) {
        return a.info.instance < b.info.instance;
    });
    return found;
}
} // namespace

std::vector<LocalInstance> discover()
{
    std::vector<LocalInstance> result;
    for (auto& r : records()) result.push_back(std::move(r.info));
    return result;
}

Client Client::connect_local(std::optional<unsigned> port,
                             std::optional<std::string> instance,
                             std::chrono::milliseconds timeout)
{
    if (port && (!*port || *port > 65535))
        throw std::invalid_argument("invalid discovery port");
    if (instance && !hex(*instance, 32))
        throw std::invalid_argument("invalid instance ID");
    auto found = records();
    const Record* selected = nullptr;
    for (const auto& r : found) {
        if ((port && r.info.port != *port) || (instance && r.info.instance != *instance))
            continue;
        if (selected) throw ClientError("multiple matching local services");
        selected = &r;
    }
    if (!selected) throw ClientError("no matching local service");
    return Client(selected->info.port, selected->token, timeout);
}
} // namespace grafite::client
