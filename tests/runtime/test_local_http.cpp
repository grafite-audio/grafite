// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/common/service/local_http.hpp"

#include <array>
#include <chrono>
#include <iostream>
#include <thread>
#include <poll.h>

using grafite::app::service::LocalHttp;
using grafite::app::service::HttpResponse;
using grafite::app::service::dispatch_http;
using namespace std::chrono_literals;

namespace {
LocalHttp::Clock::time_point clock_now{};
int accept_error = 0, configure_error = 0;
unsigned accept_calls = 0, accepted = 0, dispatches = 0;
int last_accepted = -1;

int accept_peer(int fd)
{
    ++accept_calls;
    if (accept_error) {
        errno = accept_error;
        return -1;
    }
    const int peer = ::accept(fd, nullptr, nullptr);
    if (peer >= 0) {
        ++accepted;
        last_accepted = peer;
    }
    return peer;
}

void configure_peer(int fd)
{
    if (configure_error)
        throw std::system_error(configure_error, std::generic_category());
    const int flags = ::fcntl(fd, F_GETFL);
    GRAFITE_CHECK(flags >= 0);
    GRAFITE_CHECK(::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0);
#ifdef SO_NOSIGPIPE
    const int one = 1;
    GRAFITE_CHECK(::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE,
                              &one, sizeof(one)) == 0);
#endif
}

LocalHttp::Clock::time_point now() { return clock_now; }

constexpr char token[] = "01234567890123456789012345678901";

auto handler = [](auto, auto) {
    ++dispatches;
    return HttpResponse{200, "{}"};
};

// TCP delivery/accept readiness are asynchronous even on loopback.
// Advance only real time here; the injected policy clock stays frozen.
template <typename Predicate>
void poll_until(LocalHttp& http, const bool& shutdown, Predicate done)
{
    const auto deadline = LocalHttp::Clock::now() + 2s;
    while (!done()) {
        GRAFITE_CHECK(LocalHttp::Clock::now() < deadline);
        http.poll(handler, shutdown);
        if (!done()) std::this_thread::sleep_for(1ms);
    }
}

struct Peer {
    explicit Peer(unsigned port)
    {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        GRAFITE_CHECK(fd >= 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(static_cast<std::uint16_t>(port));
        GRAFITE_CHECK(::connect(fd, reinterpret_cast<sockaddr*>(&address),
                                sizeof(address)) == 0);
    }

    ~Peer() { ::close(fd); }
    Peer(const Peer&) = delete;
    Peer& operator=(const Peer&) = delete;

    void send_request(unsigned port)
    {
        const std::string request = "GET /v1/status HTTP/1.1\r\nHost: 127.0.0.1:" +
            std::to_string(port) + "\r\nAuthorization: Bearer " + token + "\r\n\r\n";
        GRAFITE_CHECK(::send(fd, request.data(), request.size(), 0) ==
                      static_cast<ssize_t>(request.size()));
    }

    int fd;
};

void authorization_policy()
{
    const std::string host = "127.0.0.1:8765";
    const auto request = [&](const char* method, const char* path,
                             const char* extra = "") {
        return std::string(method) + " " + path + " HTTP/1.1\r\nHost: " +
               host + "\r\n" + extra + "\r\n";
    };
    const auto route = [](auto, auto) { return HttpResponse{200, "{}"}; };
    const auto assets = [](std::string_view path) noexcept { return path == "/"; };
    GRAFITE_CHECK(dispatch_http(request("GET", "/"), host, token, route).code == 401);
    GRAFITE_CHECK(dispatch_http(request("GET", "/"), host, token, route, assets).code == 200);
    GRAFITE_CHECK(dispatch_http(request("POST", "/"), host, token, route, assets).code == 401);
    GRAFITE_CHECK(dispatch_http(request("GET", "/v1/status"), host, token, route, assets).code == 401);
    GRAFITE_CHECK(dispatch_http(request("GET", "/", "Origin: https://other.example\r\n"),
                                host, token, route, assets).code == 403);
    const auto auth = std::string("Authorization: Bearer ") + token + "\r\n";
    GRAFITE_CHECK(dispatch_http(request("GET", "/", auth.c_str()),
                                host, token, route).code == 200);
}

void faults()
{
    LocalHttp http(0, token, {accept_peer, configure_peer, now});
    bool shutdown = false;
    accept_error = ECONNABORTED;
    http.poll(handler, shutdown);
    GRAFITE_CHECK(http.stats().accept_errors == 4);
    GRAFITE_CHECK(accept_calls == 4);

    accept_error = EMFILE;
    http.poll(handler, shutdown);
    GRAFITE_CHECK(http.stats().resource_backoffs == 1);
    const auto calls = accept_calls;
    accept_error = 0;
    http.poll(handler, shutdown);
    clock_now += 49ms;
    http.poll(handler, shutdown);
    GRAFITE_CHECK(accept_calls == calls);
    clock_now += 1ms;
    http.poll(handler, shutdown);
    GRAFITE_CHECK(accept_calls > calls);

    {
        Peer peer(http.port());
        configure_error = EIO;
        poll_until(http, shutdown, [&] {
            return http.stats().configure_errors == 1;
        });
        GRAFITE_CHECK(http.stats().configure_errors == 1);
        GRAFITE_CHECK(!http.busy());
        configure_error = 0;
    }
    {
        Peer peer(http.port());
        const auto previous = dispatches;
        peer.send_request(http.port());
        poll_until(http, shutdown, [&] {
            return dispatches > previous && !http.busy();
        });
        GRAFITE_CHECK(dispatches == previous + 1);
        GRAFITE_CHECK(!http.busy());
    }
    accept_error = EBADF;
    bool failed = false;
    try {
        http.poll(handler, shutdown);
    } catch (const std::system_error& error) {
        GRAFITE_CHECK(error.code().value() == EBADF);
        failed = true;
        http.disable();
    }
    GRAFITE_CHECK(failed);
    GRAFITE_CHECK(!http.busy());
    const auto disabled_calls = accept_calls;
    http.poll(handler, shutdown);
    GRAFITE_CHECK(accept_calls == disabled_calls);
    accept_error = 0;
}

void saturated()
{
    LocalHttp http(0, token, {accept_peer, configure_peer, now});
    bool shutdown = false;
    // Keep eight peers alive without sending bytes.
    const auto port = http.port();
    const auto initial = accepted;
    Peer a(port), b(port), c(port), d(port);
    poll_until(http, shutdown, [&] { return accepted == initial + 4; });
    Peer e(port), f(port), g(port), h(port);
    poll_until(http, shutdown, [&] { return accepted == initial + 8; });
    GRAFITE_CHECK(http.stats().idle_evictions == 0);
    clock_now += 50ms;
    // No pending replacement: no eviction.
    http.poll(handler, shutdown);
    GRAFITE_CHECK(http.stats().idle_evictions == 0);

    const auto previous = dispatches;
    Peer fast(port);
    fast.send_request(port);
    poll_until(http, shutdown, [&] { return dispatches > previous; });
    GRAFITE_CHECK(http.stats().idle_evictions == 1);
    GRAFITE_CHECK(dispatches == previous + 1);

    clock_now += 200ms;
    http.poll(handler, shutdown);
    GRAFITE_CHECK(http.stats().header_timeouts == 7);
    GRAFITE_CHECK(!http.busy());
}

void partial_deadline()
{
    LocalHttp http(0, token, {accept_peer, configure_peer, now});
    bool shutdown = false;
    const auto initial = accepted;
    Peer peer(http.port());
    poll_until(http, shutdown, [&] { return accepted == initial + 1; });
    const char fragment[] = "GET /v1/status HTTP/1.1\r\n";
    clock_now += 200ms;
    GRAFITE_CHECK(::send(peer.fd, fragment, sizeof(fragment) - 1, 0) ==
                  static_cast<ssize_t>(sizeof(fragment) - 1));
    pollfd readable{last_accepted, POLLIN, 0};
    GRAFITE_CHECK(::poll(&readable, 1, 2000) == 1);
    GRAFITE_CHECK(readable.revents & POLLIN);
    http.poll(handler, shutdown);
    GRAFITE_CHECK(http.busy());
    clock_now += 50ms;
    http.poll(handler, shutdown);
    GRAFITE_CHECK(!http.busy());
    GRAFITE_CHECK(http.stats().header_timeouts == 1);
}
} // namespace

int main()
{
    authorization_policy();
    faults();
    saturated();
    partial_deadline();
    std::cout << "Local HTTP resilience PASS\n";
}
