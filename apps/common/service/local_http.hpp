// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// GRAFITE is designed as a flexible foundation for building modular,
// reusable, and interoperable audio applications and processing components.
//
// Copyright (c) 2026 GRAFITE contributors.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
// This file is part of GRAFITE and is distributed under the terms of the
// GNU Lesser General Public License. See the LICENSE file for details.
// =============================================================================

#ifndef GRAFITED_LOCAL_HTTP_HPP
#define GRAFITED_LOCAL_HTTP_HPP

#include "http_response.hpp"
#include "runtime_descriptor.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace grafite::app::service {

inline const char* reason(unsigned code) noexcept
{
    switch (code) {
    case 200: return "OK";
    case 202: return "Accepted";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Content Too Large";
    case 415: return "Unsupported Media Type";
    case 422: return "Unprocessable Content";
    case 429: return "Too Many Requests";
    case 503: return "Service Unavailable";
    default: return "Internal Server Error";
    }
}

inline constexpr std::size_t http_max_header = 8192;
inline constexpr std::size_t http_max_body = 8192;
inline constexpr std::size_t http_max_response = 65536;

inline std::string encode_response(HttpResponse response)
{
    // Do not construct an oversized encoded message. The route itself
    // must independently bound its response body before serialization.
    if (response.body.size() > http_max_response ||
        response.content_type.size() > 128)
        return encode_response(http_error(500, "response_too_large"));
    auto header = "HTTP/1.1 " + std::to_string(response.code) + " " +
        reason(response.code) + "\r\nContent-Type: " + response.content_type + "\r\n"
        "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
        "Content-Security-Policy: default-src 'none'; script-src 'self'; "
        "style-src 'self'; connect-src 'self'; img-src 'self'; "
        "base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
        "Referrer-Policy: no-referrer\r\n"
        "Connection: close\r\nContent-Length: " +
        std::to_string(response.body.size()) + "\r\n\r\n";
    if (header.size() > http_max_response - response.body.size())
        return encode_response(http_error(500, "response_too_large"));
    header += response.body;
    return header;
}

// Deliberately narrow local HTTP/1.1 subset. One request per connection.
// The legacy default is empty-body only. Opt in to JSON bodies on exact
// POST routes; all other methods/routes keep the empty-body contract.
using PublicAsset = bool (*)(std::string_view) noexcept;
using JsonBodyRoute = bool (*)(std::string_view) noexcept;

struct HttpRequestHead {
    std::string method, target;
    std::size_t header_bytes, body_bytes;
};

using HttpHeadResult = std::variant<HttpRequestHead, HttpResponse>;

inline HttpHeadResult parse_http_head(
    std::string_view head, const std::string& host, const std::string& token,
    PublicAsset public_asset = nullptr, JsonBodyRoute json_body_route = nullptr)
{
    if (head.size() > http_max_header)
        return http_error(413, "header_too_large");
    const auto end = head.find("\r\n\r\n");
    if (end == head.npos || end + 4 != head.size())
        return http_error(400, "invalid_framing");
    const auto line_end = head.find("\r\n");
    const auto line = head.substr(0, line_end);
    const auto a = line.find(' ');
    const auto b = a == line.npos ? line.npos : line.find(' ', a + 1);
    if (a == line.npos || b == line.npos ||
        line.substr(b + 1) != "HTTP/1.1")
        return http_error(400, "invalid_request_line");
    const auto method = line.substr(0, a);
    const auto target = line.substr(a + 1, b - a - 1);
    if (method != "GET" && method != "POST")
        return http_error(405, "method_not_allowed");
    if (target.empty() || target[0] != '/' || target.size() > 512 ||
        target.find_first_of("#%\\") != target.npos ||
        !std::all_of(target.begin(), target.end(), [](unsigned char c) {
            return c >= 33 && c <= 126;
        }))
        return http_error(400, "invalid_target");
    std::map<std::string, std::string> headers;
    for (auto pos = line_end + 2; pos < end;) {
        const auto next = head.find("\r\n", pos);
        if (next == head.npos || next > end)
            return http_error(400, "invalid_header");
        const auto field = head.substr(pos, next - pos);
        const auto colon = field.find(':');
        if (colon == field.npos || !colon)
            return http_error(400, "invalid_header");
        std::string name(field.substr(0, colon));
        for (auto& ch : name) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            else if (!((ch >= 'a' && ch <= 'z') ||
                       (ch >= '0' && ch <= '9') || ch == '-'))
                return http_error(400, "invalid_header_name");
        }
        auto value = field.substr(colon + 1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
            value.remove_prefix(1);
        while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
            value.remove_suffix(1);
        for (unsigned char c : value)
            if (c < 32 || c > 126) return http_error(400, "invalid_header_value");
        if (!headers.emplace(std::move(name), std::string(value)).second)
            return http_error(400, "duplicate_header");
        pos = next + 2;
    }
    const bool body_allowed = method == "POST" && json_body_route &&
                              json_body_route(target);
    if (headers.count("transfer-encoding") || headers.count("expect") ||
        headers.count("upgrade") || headers.count("content-encoding"))
        return http_error(400, "request_body_not_supported");
    const auto length = headers.find("content-length");
    std::size_t body_bytes = 0;
    if (length != headers.end() && length->second != "0") {
        if (!body_allowed)
            return http_error(400, "request_body_not_supported");
        const auto& digits = length->second;
        if (digits.empty() || digits.front() == '0')
            return http_error(400, "invalid_content_length");
        // Validate the entire grammar before checking the numeric bound.
        for (char c : digits)
            if (c < '0' || c > '9')
                return http_error(400, "invalid_content_length");
        for (char c : digits) {
            const auto digit = static_cast<std::size_t>(c - '0');
            if (body_bytes > (http_max_body - digit) / 10)
                return http_error(413, "body_too_large");
            body_bytes = body_bytes * 10 + digit;
        }
    }
    if (!headers.count("host") || headers.at("host") != host)
        return http_error(403, "invalid_host");
    if (headers.count("origin") && headers.at("origin") != "http://" + host)
        return http_error(403, "invalid_origin");
    const bool public_get = method == "GET" && public_asset && public_asset(target);
    if (!public_get && (!headers.count("authorization") ||
        headers.at("authorization") != "Bearer " + token))
        return http_error(401, "unauthorized");
    if (body_bytes && (!headers.count("content-type") ||
        headers.at("content-type") != "application/json"))
        return http_error(415, "unsupported_content_type");
    return HttpRequestHead{std::string(method), std::string(target),
                           head.size(), body_bytes};
}

template <typename Handler>
HttpResponse dispatch_http_body(const HttpRequestHead& head,
                                std::string_view body, Handler&& handler)
{
    if (body.size() != head.body_bytes)
        return http_error(400, "invalid_framing");
    // Preserve the existing two-argument handler interface. Never silently
    // discard a body if a caller accidentally enables a legacy route.
    if constexpr (std::is_invocable_v<Handler&, std::string_view,
                                     std::string_view, std::string_view>)
        return handler(std::string_view(head.method), std::string_view(head.target), body);
    else {
        if (!body.empty()) return http_error(400, "request_body_not_supported");
        return handler(std::string_view(head.method), std::string_view(head.target));
    }
}

template <typename Handler>
HttpResponse dispatch_http(std::string_view request, const std::string& host,
                           const std::string& token, Handler&& handler,
                           PublicAsset public_asset = nullptr,
                           JsonBodyRoute json_body_route = nullptr)
{
    const auto end = request.find("\r\n\r\n");
    if (end == request.npos) return http_error(400, "invalid_framing");
    if (!json_body_route && end + 4 != request.size())
        return http_error(400, "invalid_framing");
    auto parsed = parse_http_head(request.substr(0, end + 4), host, token,
                                  public_asset, json_body_route);
    if (const auto* error = std::get_if<HttpResponse>(&parsed)) return *error;
    const auto& head = std::get<HttpRequestHead>(parsed);
    return dispatch_http_body(head, request.substr(head.header_bytes), handler);
}

inline bool valid_token(const std::string& token)
{
    return token.size() >= 32 && token.size() <= 128 &&
        std::all_of(token.begin(), token.end(), [](unsigned char ch) {
            return (ch >= '0' && ch <= '9') ||
                   (ch >= 'a' && ch <= 'z') ||
                   (ch >= 'A' && ch <= 'Z') || ch == '-' || ch == '_';
        });
}

/// Single control-owner nonblocking loopback listener. No worker thread.
/// Fixed connection slots, absolute deadlines, no keepalive or pipelining.
/// At most one read and one bounded write per slot per poll, with rotating
/// service order. Handlers execute serially on the caller's control thread.
/// Socket I/O never runs in DSP.
class LocalHttp final {
public:
    using Clock = std::chrono::steady_clock;

    // Internal test seam: only peer admission and the monotonic clock.
    struct Operations {
        int (*accept_peer)(int);
        void (*configure_peer)(int);
        Clock::time_point (*now)();
    };

    struct Statistics {
        std::uint64_t accept_errors = 0, resource_backoffs = 0;
        std::uint64_t configure_errors = 0, idle_evictions = 0;
        std::uint64_t header_timeouts = 0, response_timeouts = 0;
    };

    LocalHttp(unsigned port, std::string token, PublicAsset public_asset = nullptr,
              JsonBodyRoute json_body_route = nullptr)
        : LocalHttp(port, std::move(token),
                    Operations{accept_peer, configure, Clock::now},
                    public_asset, json_body_route) {}

    LocalHttp(unsigned port, std::string token, Operations operations,
              PublicAsset public_asset = nullptr,
              JsonBodyRoute json_body_route = nullptr)
        : token_(std::move(token)), operations_(operations),
          public_asset_(public_asset), json_body_route_(json_body_route)
    {
        if (!operations_.accept_peer || !operations_.configure_peer ||
            !operations_.now)
            throw std::invalid_argument("Invalid HTTP operations");
        if (!valid_token(token_) || port > 65535)
            throw std::invalid_argument("Invalid local HTTP configuration");
        listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listener_ < 0) fail("socket");
        try {
            configure(listener_);
            // Permit prompt restart after old TCP connections close. Do not
            // use SO_REUSEPORT: two live services must not share a listener.
            const int reuse = 1;
            if (::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR,
                             &reuse, sizeof(reuse)) < 0)
                fail("setsockopt SO_REUSEADDR");
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = htons(static_cast<std::uint16_t>(port));
            if (::bind(listener_, reinterpret_cast<sockaddr*>(&address),
                       sizeof(address)) < 0) {
                const int error = errno;
                std::string message = "Local HTTP bind 127.0.0.1:" +
                    std::to_string(port) + ": " + std::strerror(error);
                if (error == EADDRINUSE)
                    message += "; stop the existing listener or choose --listen=PORT (0 for automatic)";
                throw std::runtime_error(message);
            }
            if (::listen(listener_, static_cast<int>(slot_count)) < 0) fail("listen");
            socklen_t size = sizeof(address);
            if (::getsockname(listener_, reinterpret_cast<sockaddr*>(&address),
                              &size) < 0) fail("getsockname");
            port_ = ntohs(address.sin_port);
            host_ = "127.0.0.1:" + std::to_string(port_);
        } catch (...) {
            ::close(listener_);
            throw;
        }
    }

    ~LocalHttp() { disable(); }

    void disable() noexcept
    {
        for (auto& client : clients_) close_client(client);
        close_listener();
    }

    const Statistics& stats() const noexcept { return stats_; }

    LocalHttp(const LocalHttp&) = delete;
    LocalHttp& operator=(const LocalHttp&) = delete;
    unsigned port() const noexcept { return port_; }

    void publish_discovery(std::string_view service)
    {
        if (listener_ < 0 || descriptor_)
            throw std::logic_error("Discovery requires an unpublished listener");
        descriptor_ = std::make_unique<RuntimeDescriptor>(service, port_, token_);
    }
    bool busy() const noexcept
    {
        return std::any_of(clients_.begin(), clients_.end(),
            [](const auto& client) { return client.fd >= 0; });
    }

    // shutdown is owned by the caller and may be set by the handler.
    // Once set, do not admit or dispatch further requests; drain only
    // responses already prepared, bounded by their response deadlines.
    template <typename Handler>
    void poll(Handler&& handler, const bool& shutdown)
    {
        // Give every existing peer a chance to deliver its request before
        // considering an idle slot for eviction.
        for (std::size_t offset = 0; offset < slot_count; ++offset) {
            auto& client = clients_[(next_ + offset) % slot_count];
            if (client.fd < 0) continue;
            if (shutdown && client.response.empty()) {
                close_client(client);
                continue;
            }
            service(client, handler);
        }
        next_ = (next_ + 1) % slot_count;
        if (shutdown) close_listener();
        else if (listener_ >= 0) admit();
    }

private:
    static constexpr auto header_timeout = std::chrono::milliseconds(250);
    static constexpr auto response_timeout = std::chrono::seconds(1);
    static constexpr auto idle_grace = std::chrono::milliseconds(50);
    static constexpr auto resource_backoff = std::chrono::milliseconds(50);
    static constexpr std::size_t slot_count = 8;
    static constexpr std::size_t accept_budget = 4;
    static constexpr std::size_t write_budget = 8192;

    struct Client {
        int fd = -1;
        std::string request, response;
        std::optional<HttpRequestHead> head;
        std::size_t sent = 0;
        Clock::time_point admitted{}, deadline{};
    };

    static int accept_peer(int fd) { return ::accept(fd, nullptr, nullptr); }

    static bool temporary_peer_error(int error) noexcept
    {
        switch (error) {
        case ECONNABORTED:
        case EPROTO:
        case ENETDOWN:
        case ENOPROTOOPT:
        case EHOSTDOWN:
        case EHOSTUNREACH:
        case EOPNOTSUPP:
        case ENETUNREACH:
        case EPERM:
#ifdef ENONET
        case ENONET:
#endif
            return true;
        default:
            return false;
        }
    }

    static bool resource_error(int error) noexcept
    {
        return error == EMFILE || error == ENFILE ||
               error == ENOBUFS || error == ENOMEM;
    }

    Client* admission_slot(Clock::time_point now) noexcept
    {
        Client* idle = nullptr;
        for (std::size_t offset = 0; offset < slot_count; ++offset) {
            auto& client = clients_[(next_ + offset) % slot_count];
            if (client.fd < 0) return &client;
            if (client.request.empty() && client.response.empty() &&
                now - client.admitted >= idle_grace &&
                (!idle || client.admitted < idle->admitted))
                idle = &client;
        }
        return idle;
    }

    void admit()
    {
        if (operations_.now() < retry_at_) return;
        // Count attempts, not just successes. Never evict a peer until a
        // replacement has actually been accepted and configured.
        for (std::size_t attempt = 0; attempt < accept_budget; ++attempt) {
            auto* client = admission_slot(operations_.now());
            if (!client) return;
            const int fd = operations_.accept_peer(listener_);
            if (fd < 0) {
                const int error = errno;
                if (error == EAGAIN || error == EWOULDBLOCK || error == EINTR)
                    return;
                ++stats_.accept_errors;
                if (resource_error(error)) {
                    ++stats_.resource_backoffs;
                    retry_at_ = operations_.now() + resource_backoff;
                    return;
                }
                if (temporary_peer_error(error)) continue;
                fail("accept", error);
            }
            try {
                operations_.configure_peer(fd);
            } catch (const std::system_error& error) {
                ::close(fd);
                ++stats_.configure_errors;
                if (resource_error(error.code().value())) {
                    ++stats_.resource_backoffs;
                    retry_at_ = operations_.now() + resource_backoff;
                    return;
                }
                continue;
            } catch (...) {
                ::close(fd);
                throw;
            }
            if (client->fd >= 0) {
                close_client(*client);
                ++stats_.idle_evictions;
            }
            client->fd = fd;
            client->admitted = operations_.now();
            client->deadline = client->admitted + header_timeout;
        }
    }

    template <typename Handler>
    void service(Client& client, Handler& handler)
    {
        if (operations_.now() >= client.deadline) {
            if (client.response.empty()) ++stats_.header_timeouts;
            else ++stats_.response_timeouts;
            close_client(client);
            return;
        }
        if (client.response.empty()) {
            char bytes[4096];
            const auto n = ::recv(client.fd, bytes, sizeof(bytes), 0);
            if (n == 0) { close_client(client); return; }
            if (n < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                    close_client(client);
                return;
            }
            const auto received = static_cast<std::size_t>(n);
            // The one absolute request deadline includes body reception.
            // Append at most one bounded recv beyond the current limit;
            // excess bytes are rejected, never passed to a route.
            constexpr auto total = http_max_header + http_max_body;
            if (received > total - client.request.size()) {
                client.response = encode_response(
                    http_error(413, client.head ? "body_too_large" : "header_too_large"));
            } else {
                client.request.append(bytes, received);
                if (!client.head) {
                    const auto end = client.request.find("\r\n\r\n");
                    if (end == std::string::npos) {
                        if (client.request.size() <= http_max_header) return;
                        client.response = encode_response(
                            http_error(413, "header_too_large"));
                    } else if (end + 4 > http_max_header) {
                        client.response = encode_response(
                            http_error(413, "header_too_large"));
                    } else if (!json_body_route_ && end + 4 != client.request.size()) {
                        client.response = encode_response(
                            http_error(400, "invalid_framing"));
                    } else {
                        auto parsed = parse_http_head(
                            std::string_view(client.request).substr(0, end + 4),
                            host_, token_, public_asset_, json_body_route_);
                        if (auto* error = std::get_if<HttpResponse>(&parsed))
                            client.response = encode_response(std::move(*error));
                        else client.head = std::move(std::get<HttpRequestHead>(parsed));
                    }
                }
                if (client.head && client.response.empty()) {
                    const auto expected = client.head->header_bytes +
                                          client.head->body_bytes;
                    if (client.request.size() < expected) return;
                    client.response = encode_response(dispatch_http_body(
                        *client.head, std::string_view(client.request).substr(
                            client.head->header_bytes), handler));
                }
            }
            client.request.clear();
            client.head.reset();
            client.deadline = operations_.now() + response_timeout;
        }
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif
        const auto count = std::min(write_budget,
                                    client.response.size() - client.sent);
        const auto n = ::send(client.fd,
            client.response.data() + client.sent, count, flags);
        if (n > 0) {
            client.sent += static_cast<std::size_t>(n);
            if (client.sent == client.response.size()) close_client(client);
        } else if (n == 0 ||
                   (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            close_client(client);
        }
    }

    [[noreturn]] static void fail(const char* operation, int error = errno)
    {
        throw std::system_error(error, std::generic_category(),
                                std::string("Local HTTP ") + operation);
    }

    static void configure(int fd)
    {
        const int flags = ::fcntl(fd, F_GETFL);
        if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
            ::fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
            fail("fcntl");
#ifdef SO_NOSIGPIPE
        const int one = 1;
        if (::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) < 0)
            fail("setsockopt");
#endif
    }

    static void close_client(Client& client) noexcept
    {
        if (client.fd >= 0) ::close(client.fd);
        client.fd = -1;
        client.request.clear();
        client.head.reset();
        client.response.clear();
        client.sent = 0;
    }

    void close_listener() noexcept
    {
        if (listener_ >= 0) ::close(listener_);
        listener_ = -1;
        descriptor_.reset();
    }

    std::unique_ptr<RuntimeDescriptor> descriptor_;
    int listener_ = -1;
    unsigned port_ = 0;
    std::string token_, host_;
    Operations operations_;
    PublicAsset public_asset_;
    JsonBodyRoute json_body_route_;
    Statistics stats_{};
    Clock::time_point retry_at_ = Clock::time_point::min();
    std::array<Client, slot_count> clients_{};
    std::size_t next_ = 0;
};

}  // namespace grafite::app::service

#endif
