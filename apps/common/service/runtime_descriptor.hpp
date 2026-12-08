// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <array>
#include <cerrno>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace grafite::app::service {

namespace discovery {

[[noreturn]] inline void fail(const char* operation)
{
    throw std::system_error(errno, std::generic_category(), operation);
}

class Fd {
public:
    explicit Fd(int fd = -1) noexcept : fd_(fd) {}
    ~Fd() { if (fd_ >= 0) ::close(fd_); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    int get() const noexcept { return fd_; }
    void reset(int fd) noexcept
    {
        if (fd_ >= 0) ::close(fd_);
        fd_ = fd;
    }
private:
    int fd_;
};

inline std::string random_hex(std::size_t count)
{
    std::array<unsigned char, 32> bytes{};
    if (count > bytes.size())
        throw std::invalid_argument("Invalid random byte count");
    Fd source(::open("/dev/urandom", O_RDONLY | O_CLOEXEC));
    if (source.get() < 0) fail("Open OS random source");
    for (std::size_t offset = 0; offset < count;) {
        const auto n = ::read(source.get(), bytes.data() + offset,
                              count - offset);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) fail("Read OS random source");
        if (!n) throw std::runtime_error("OS random source ended");
        offset += static_cast<std::size_t>(n);
    }
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(count * 2);
    for (std::size_t i = 0; i < count; ++i) {
        result += digits[bytes[i] >> 4];
        result += digits[bytes[i] & 15];
    }
    return result;
}

inline std::string directory()
{
    const char* configured = std::getenv("GRAFITE_RUNTIME_DIR");
    if (configured) {
        const std::string path(configured);
        // Reject trailing slash: O_NOFOLLOW must apply to the final name.
        if (path.size() < 2 || path.front() != '/' || path.back() == '/')
            throw std::invalid_argument(
                "GRAFITE_RUNTIME_DIR must be an absolute directory path");
        return path;
    }
    return "/tmp/grafite-" + std::to_string(::geteuid());
}

inline void write_all(int fd, std::string_view text)
{
    while (!text.empty()) {
        const auto n = ::write(fd, text.data(), text.size());
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) fail("Write runtime descriptor");
        if (!n) throw std::runtime_error("Short runtime descriptor write");
        text.remove_prefix(static_cast<std::size_t>(n));
    }
}

} // namespace discovery

/// Private, immutable per-instance descriptor. Hold an exclusive advisory
/// lock on its inode until the listener closes. Client probes identify
/// abandoned descriptors without PID-reuse assumptions. No secret in
/// logs, argv, persistent session data or environment by default.
/// POSIX local filesystem and same-UID trust model; not a sandbox.
class RuntimeDescriptor {
public:
    RuntimeDescriptor(std::string_view service, unsigned port,
                      const std::string& token)
    {
        if (service != "grafited" && service != "grafite_synth")
            throw std::invalid_argument("Invalid discovery service");
        const auto path = discovery::directory();
        if (::mkdir(path.c_str(), 0700) < 0 && errno != EEXIST)
            discovery::fail("Create runtime directory");
        dir_.reset(::open(path.c_str(), O_RDONLY | O_DIRECTORY |
                         O_NOFOLLOW | O_CLOEXEC));
        if (dir_.get() < 0) discovery::fail("Open runtime directory");
        struct stat info{};
        if (::fstat(dir_.get(), &info) < 0)
            discovery::fail("Inspect runtime directory");
        if (!S_ISDIR(info.st_mode) || info.st_uid != ::geteuid() ||
            (info.st_mode & 07777) != 0700)
            throw std::runtime_error(
                "Runtime directory must be owned by this user with mode 0700");

        const auto id = discovery::random_hex(16);
        name_ = std::string(service) + "-" + id + ".json";
        const auto temporary = "." + name_ + ".tmp";
        const std::string data = "{\"version\":1,\"service\":\"" +
            std::string(service) + "\",\"instance\":\"" + id +
            "\",\"pid\":" + std::to_string(::getpid()) +
            ",\"port\":" + std::to_string(port) +
            ",\"token\":\"" + token + "\"}\n";
        // O_EXCL creates a fresh inode, never opens a pre-existing path.
        file_.reset(::openat(dir_.get(), temporary.c_str(),
                            O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW |
                            O_CLOEXEC, 0600));
        if (file_.get() < 0) discovery::fail("Create runtime descriptor");
        bool linked = false;
        try {
            if (::fchmod(file_.get(), 0600) < 0)
                discovery::fail("Set runtime descriptor permissions");
            if (::flock(file_.get(), LOCK_EX | LOCK_NB) < 0)
                discovery::fail("Lock runtime descriptor");
            discovery::write_all(file_.get(), data);
            // Publish complete content atomically without replacing
            // any existing instance name. Lock follows the same inode.
            if (::linkat(dir_.get(), temporary.c_str(),
                         dir_.get(), name_.c_str(), 0) < 0)
                discovery::fail("Publish runtime descriptor");
            linked = true;
            if (::unlinkat(dir_.get(), temporary.c_str(), 0) < 0)
                discovery::fail("Remove temporary runtime descriptor");
        } catch (...) {
            if (linked) ::unlinkat(dir_.get(), name_.c_str(), 0);
            ::unlinkat(dir_.get(), temporary.c_str(), 0);
            throw;
        }
    }

    ~RuntimeDescriptor()
    {
        // Remove the published name before releasing the liveness lock.
        // A crash leaves an unlocked record, ignored by discovery.
        ::unlinkat(dir_.get(), name_.c_str(), 0);
    }
    RuntimeDescriptor(const RuntimeDescriptor&) = delete;
    RuntimeDescriptor& operator=(const RuntimeDescriptor&) = delete;

private:
    discovery::Fd dir_, file_;
    std::string name_;
};

} // namespace grafite::app::service
