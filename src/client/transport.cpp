// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#include "transport.hpp"
#include <grafite/client/client.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <climits>
#include <map>
#include <utility>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace grafite::client::detail {
namespace {
using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;
constexpr std::size_t header_limit = 8192, body_limit = 61440;
constexpr std::size_t message_limit = 65536;

bool alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool token_char(char c) { return alpha(c) || digit(c) || c == '_' || c == '-'; }

class Socket {
public:
    Socket() : fd_(::socket(AF_INET, SOCK_STREAM, 0))
    {
        if (fd_ < 0) throw TransportError("socket failed");
    }
    ~Socket() { ::close(fd_); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    int fd() const { return fd_; }
private:
    int fd_;
};

void check_deadline(Deadline deadline)
{
    if (Clock::now() >= deadline) throw TransportError("request deadline");
}

void wait(int fd, short events, Deadline deadline)
{
    for (;;) {
        const auto left = deadline - Clock::now();
        if (left <= Clock::duration::zero()) throw TransportError("request deadline");
        const auto ms = std::chrono::ceil<std::chrono::milliseconds>(left).count();
        pollfd p{fd, events, 0};
        const int timeout = ms > INT_MAX ? INT_MAX : static_cast<int>(ms);
        const int n = ::poll(&p, 1, timeout);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 || (p.revents & POLLNVAL)) throw TransportError("poll failed");
        if (!n) continue;
        check_deadline(deadline);
        if (p.revents & (events | POLLERR | POLLHUP)) return;
    }
}

void connect_loopback(int fd, unsigned port, Deadline deadline)
{
    if (::fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
        ::fcntl(fd, F_SETFL, O_NONBLOCK) < 0)
        throw TransportError("socket configuration failed");
#ifdef SO_NOSIGPIPE
    const int enabled = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled)) < 0)
        throw TransportError("socket signal configuration failed");
#endif
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        if (errno != EINPROGRESS && errno != EINTR && errno != EALREADY)
            throw TransportError("connect failed");
        wait(fd, POLLOUT, deadline);
        int error = 0;
        socklen_t size = sizeof(error);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0 || error)
            throw TransportError("connect failed");
    }
    check_deadline(deadline);
}

void send_all(int fd, std::string_view bytes, Deadline deadline)
{
    while (!bytes.empty()) {
        wait(fd, POLLOUT, deadline);
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif
        const auto n = ::send(fd, bytes.data(), bytes.size(), flags);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (n <= 0) throw TransportError("send failed");
        bytes.remove_prefix(static_cast<std::size_t>(n));
    }
}

void receive(int fd, std::string& data, std::size_t limit, Deadline deadline)
{
    std::array<char, 4096> buffer{};
    for (;;) {
        wait(fd, POLLIN, deadline);
        const auto n = ::recv(fd, buffer.data(), std::min(buffer.size(), limit), 0);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (n <= 0) throw TransportError("incomplete HTTP response");
        data.append(buffer.data(), static_cast<std::size_t>(n));
        return;
    }
}

std::string lower(std::string_view s)
{
    std::string out(s);
    for (auto& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 'a' - 'A');
    return out;
}

std::string_view trim(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

bool printable(char c) { return c >= 32 && c <= 126; }

Response read_response(int fd, Deadline deadline)
{
    std::string data;
    std::size_t end;
    while ((end = data.find("\r\n\r\n")) == std::string::npos) {
        if (data.size() >= header_limit) throw ProtocolError("response header too large");
        receive(fd, data, header_limit - data.size(), deadline);
    }
    const auto header_size = end + 4;
    std::string_view header(data.data(), end);
    const auto line_end = header.find("\r\n");
    const auto line = header.substr(0, line_end);
    if (!line.starts_with("HTTP/1.1 ") || line.size() < 14 || line[12] != ' ' ||
        line[9] < '1' || line[9] > '5' || !digit(line[10]) || !digit(line[11]) ||
        !std::all_of(line.begin() + 13, line.end(), printable))
        throw ProtocolError("invalid status line");
    const unsigned status = static_cast<unsigned>((line[9] - '0') * 100 +
        (line[10] - '0') * 10 + line[11] - '0');
    if (line_end == header.npos) throw ProtocolError("missing response headers");
    header.remove_prefix(line_end + 2);
    std::map<std::string, std::string> fields;
    while (!header.empty()) {
        const auto next = header.find("\r\n");
        const auto field = header.substr(0, next);
        const auto colon = field.find(':');
        if (colon == field.npos || colon == 0) throw ProtocolError("invalid header");
        const auto name = field.substr(0, colon);
        const auto value = trim(field.substr(colon + 1));
        if (!std::all_of(name.begin(), name.end(), [](char c) {
                return alpha(c) || digit(c) || c == '-';
            }) || !std::all_of(value.begin(), value.end(), printable) ||
            !fields.emplace(lower(name), value).second)
            throw ProtocolError("invalid or duplicate header");
        if (next == header.npos) break;
        header.remove_prefix(next + 2);
    }
    const auto& length = fields["content-length"];
    std::size_t size = 0;
    const auto number = std::from_chars(length.data(), length.data() + length.size(), size);
    if (length.empty() || (length.size() > 1 && length.front() == '0') ||
        number.ec != std::errc{} || number.ptr != length.data() + length.size() ||
        size > body_limit || header_size + size > message_limit ||
        fields["content-type"] != "application/json" || lower(fields["connection"]) != "close" ||
        fields.count("transfer-encoding") || fields.count("content-encoding"))
        throw ProtocolError("invalid response framing");
    data.erase(0, header_size);
    if (data.size() > size) throw ProtocolError("excess response bytes");
    while (data.size() < size) receive(fd, data, size - data.size(), deadline);
    check_deadline(deadline);
    return {status, std::move(data)};
}
} // namespace

Transport::Transport(unsigned port, std::string token, std::chrono::milliseconds timeout)
    : port_(port), token_(std::move(token)), timeout_(timeout)
{
    if (!port || port > 65535 || token_.size() < 32 || token_.size() > 128 ||
        !std::all_of(token_.begin(), token_.end(), token_char) ||
        timeout <= std::chrono::milliseconds::zero() || timeout > std::chrono::hours(24))
        throw std::invalid_argument("invalid endpoint, bearer or timeout");
}

Response Transport::request(std::string_view method, std::string_view path,
                            std::string_view body) const
{
    if ((method != "GET" && method != "POST") || !path.starts_with("/v2/") ||
        path.size() > 512 || !std::all_of(path.begin(), path.end(), [](char c) {
            return c >= 33 && c <= 126 && c != '#' && c != '%' && c != '\\';
        }) || body.size() > 8192 || (!body.empty() && method != "POST"))
        throw std::invalid_argument("invalid local request");
    auto wire = std::string(method) + " " + std::string(path) + " HTTP/1.1\r\nHost: 127.0.0.1:" +
        std::to_string(port_) + "\r\nAuthorization: Bearer " + token_ + "\r\nConnection: close\r\n";
    if (!body.empty()) wire += "Content-Type: application/json\r\nContent-Length: " +
        std::to_string(body.size()) + "\r\n";
    wire += "\r\n";
    wire += body;
    const auto deadline = Clock::now() + timeout_;
    Socket socket;
    connect_loopback(socket.fd(), port_, deadline);
    send_all(socket.fd(), wire, deadline);
    return read_response(socket.fd(), deadline);
}
} // namespace grafite::client::detail
