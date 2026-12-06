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

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace grafite::daemon {

struct HttpResponse {
    unsigned code;
    std::string body;
    std::string content_type = "application/json";
};

inline HttpResponse http_error(unsigned code, const char* message)
{
    // All callers supply fixed ASCII error identifiers, not user input.
    return {code, std::string("{\"error\":\"") + message + "\"}"};
}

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
    case 422: return "Unprocessable Content";
    case 429: return "Too Many Requests";
    case 503: return "Service Unavailable";
    default: return "Internal Server Error";
    }
}

inline std::string encode_response(HttpResponse response)
{
    return "HTTP/1.1 " + std::to_string(response.code) + " " +
        reason(response.code) + "\r\nContent-Type: " + response.content_type + "\r\n"
        "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
        "Content-Security-Policy: default-src 'none'; script-src 'self'; "
        "style-src 'self'; connect-src 'self'; img-src 'self'; "
        "base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
        "Referrer-Policy: no-referrer\r\n"
        "Connection: close\r\nContent-Length: " +
        std::to_string(response.body.size()) + "\r\n\r\n" + response.body;
}

// Deliberately narrow HTTP/1.1 subset: one request, empty body, numeric
// query arguments interpreted by the route, no transfer encoding or
// pipelining. Reject ambiguous framing, duplicate headers, unexpected
// Host/Origin and missing bearer credential before invoking the handler.
template <typename Handler>
HttpResponse dispatch_http(std::string_view request, const std::string& host,
                           const std::string& token, Handler&& handler)
{
    const auto end = request.find("\r\n\r\n");
    if (end == request.npos || end + 4 != request.size())
        return http_error(400, "invalid_framing");
    const auto line_end = request.find("\r\n");
    const auto line = request.substr(0, line_end);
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
        target.find_first_of(" \t\r\n#%") != target.npos)
        return http_error(400, "invalid_target");
    std::map<std::string, std::string> headers;
    for (auto pos = line_end + 2; pos < end;) {
        const auto next = request.find("\r\n", pos);
        if (next == request.npos || next > end)
            return http_error(400, "invalid_header");
        const auto field = request.substr(pos, next - pos);
        const auto colon = field.find(':');
        if (colon == field.npos || !colon)
            return http_error(400, "invalid_header");
        std::string name(field.substr(0, colon));
        for (auto& ch : name) {
            const auto c = static_cast<unsigned char>(ch);
            if (!std::isalnum(c) && ch != '-')
                return http_error(400, "invalid_header_name");
            ch = static_cast<char>(std::tolower(c));
        }
        auto value = field.substr(colon + 1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
            value.remove_prefix(1);
        while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
            value.remove_suffix(1);
        for (unsigned char c : value)
            if (c < 32 || c == 127) return http_error(400, "invalid_header_value");
        if (!headers.emplace(std::move(name), std::string(value)).second)
            return http_error(400, "duplicate_header");
        pos = next + 2;
    }
    if (headers.count("transfer-encoding") || headers.count("expect") ||
        (headers.count("content-length") && headers.at("content-length") != "0"))
        return http_error(400, "request_body_not_supported");
    if (!headers.count("host") || headers.at("host") != host)
        return http_error(403, "invalid_host");
    if (headers.count("origin") && headers.at("origin") != "http://" + host)
        return http_error(403, "invalid_origin");
    // Only the exact public UI assets are credential-free. No data or
    // mutation endpoints are exempt; Host and Origin checks apply to all.
    if (method == "GET" && (target == "/" || target == "/synth.css" ||
                            target == "/synth.js" || target == "/favicon.ico"))
        return handler(method, target);
    if (!headers.count("authorization") ||
        headers.at("authorization") != "Bearer " + token)
        return http_error(401, "unauthorized");
    return handler(method, target);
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
/// One bounded in-flight request, absolute deadline, no keepalive. The
/// caller polls it alongside lifecycle checks; socket I/O never runs in DSP.
class LocalHttp final {
public:
    LocalHttp(unsigned port, std::string token) : token_(std::move(token))
    {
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
            if (::listen(listener_, 8) < 0) fail("listen");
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

    ~LocalHttp() { close_client(); ::close(listener_); }
    LocalHttp(const LocalHttp&) = delete;
    LocalHttp& operator=(const LocalHttp&) = delete;
    unsigned port() const noexcept { return port_; }
    bool busy() const noexcept { return client_ >= 0; }

    template <typename Handler>
    void poll(Handler&& handler)
    {
        if (client_ < 0) {
            client_ = ::accept(listener_, nullptr, nullptr);
            if (client_ < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                    return;
                fail("accept");
            }
            try {
                configure(client_);
            } catch (...) {
                close_client();
                throw;
            }
            deadline_ = Clock::now() + std::chrono::seconds(1);
        }
        if (Clock::now() >= deadline_) { close_client(); return; }
        if (response_.empty()) {
            char bytes[4096];
            const auto n = ::recv(client_, bytes, sizeof(bytes), 0);
            if (n == 0) { close_client(); return; }
            if (n < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                    close_client();
                return;
            }
            request_.append(bytes, static_cast<std::size_t>(n));
            if (request_.size() > 8192) {
                response_ = encode_response(http_error(413, "header_too_large"));
            } else if (request_.find("\r\n\r\n") != std::string::npos) {
                response_ = encode_response(dispatch_http(
                    request_, host_, token_, std::forward<Handler>(handler)));
                if (response_.size() > 65536)
                    response_ = encode_response(http_error(500, "response_too_large"));
            } else {
                return;
            }
        }
#ifdef MSG_NOSIGNAL
        constexpr int flags = MSG_NOSIGNAL;
#else
        constexpr int flags = 0;
#endif
        const auto n = ::send(client_, response_.data() + sent_,
                              response_.size() - sent_, flags);
        if (n > 0) {
            sent_ += static_cast<std::size_t>(n);
            if (sent_ == response_.size()) close_client();
        } else if (n == 0 ||
                   (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            close_client();
        }
    }

private:
    using Clock = std::chrono::steady_clock;

    static void fail(const char* operation)
    {
        throw std::runtime_error(std::string("Local HTTP ") + operation +
                                 ": " + std::strerror(errno));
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

    void close_client() noexcept
    {
        if (client_ >= 0) ::close(client_);
        client_ = -1;
        request_.clear();
        response_.clear();
        sent_ = 0;
    }

    int listener_ = -1, client_ = -1;
    unsigned port_ = 0;
    std::string token_, host_, request_, response_;
    std::size_t sent_ = 0;
    Clock::time_point deadline_;
};

}  // namespace grafite::daemon

#endif
