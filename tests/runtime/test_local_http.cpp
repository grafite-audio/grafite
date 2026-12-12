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
using grafite::app::service::encode_response;
using namespace std::chrono_literals;

namespace {
LocalHttp::Clock::time_point clock_now{};
int accept_error = 0, configure_error = 0;
unsigned accept_calls = 0, accepted = 0, dispatches = 0;
int last_accepted = -1;

// Each socket scenario owns a fresh injected clock and counters. No
// LocalHttp instance or Peer may survive across this fixture boundary.
void reset_fixture() noexcept
{
    clock_now = {};
    accept_error = 0;
    configure_error = 0;
    accept_calls = 0;
    accepted = 0;
    dispatches = 0;
    last_accepted = -1;
}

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
template <typename Predicate, typename Handler = decltype(handler)>
void poll_until(LocalHttp& http, const bool& shutdown, Predicate done,
                Handler& route = handler)
{
    const auto deadline = LocalHttp::Clock::now() + 2s;
    while (!done()) {
        GRAFITE_CHECK(LocalHttp::Clock::now() < deadline);
        http.poll(route, shutdown);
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

bool body_route(std::string_view target) noexcept
{ return target == "/v2/command"; }

void body_policy()
{
    const std::string host = "127.0.0.1:8765";
    const std::string prefix = "POST /v2/command HTTP/1.1\r\nHost: " + host +
        "\r\nAuthorization: Bearer " + token + "\r\n";
    unsigned calls = 0;
    std::string body;
    auto route = [&](std::string_view method, std::string_view target,
                     std::string_view data) {
        GRAFITE_CHECK(method == "POST" && target == "/v2/command");
        ++calls;
        body = data;
        return HttpResponse{200, "{}"};
    };
    const auto check = [&](std::string extra, std::string data = {}) {
        return dispatch_http(prefix + extra + "\r\n" + data,
                             host, token, route, nullptr, body_route).code;
    };
    const std::string json = "Content-Type: application/json\r\n";
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\n", "{}") == 200);
    GRAFITE_CHECK(calls == 1 && body == "{}");
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\n", "{") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\n", "{}x") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 0\r\n", "x") == 400);
    GRAFITE_CHECK(check(json, "{}") == 400);
    for (const std::string length : {"", "02", "+2", "-2", "2,2", "2 2", "2x"})
        GRAFITE_CHECK(check(json + "Content-Length: " + length + "\r\n", "{}") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 9999999999999999999999999\r\n") == 413);
    GRAFITE_CHECK(check(json + "Content-Length: 8193\r\n") == 413);
    GRAFITE_CHECK(check("Content-Length: 2\r\n", "{}") == 415);
    GRAFITE_CHECK(check("Content-Type: text/plain\r\nContent-Length: 2\r\n", "{}") == 415);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\ncontent-length: 2\r\n", "{}") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\nTransfer-Encoding: chunked\r\n", "{}") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\nExpect: 100-continue\r\n", "{}") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\nContent-Encoding: gzip\r\n", "{}") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\nUpgrade: websocket\r\n", "{}") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\n folded: value\r\n", "{}") == 400);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\nOrigin: https://other.example\r\n", "{}") == 403);
    GRAFITE_CHECK(check(json + "Content-Length: 2\r\nX: " +
                        std::string(8192, 'x') + "\r\n", "{}") == 413);
    GRAFITE_CHECK(dispatch_http("POST /v2/command HTTP/1.1\r\nHost: " + host +
        "\r\n" + json + "Content-Length: 2\r\n\r\n{}", host, token, route,
        nullptr, body_route).code == 401);
    GRAFITE_CHECK(dispatch_http("GET /v2/command HTTP/1.1\r\nHost: " + host +
        "\r\nAuthorization: Bearer " + token + "\r\n" + json +
        "Content-Length: 2\r\n\r\n{}", host, token, route, nullptr, body_route).code == 400);
    GRAFITE_CHECK(dispatch_http(prefix + json + "Content-Length: 2\r\n\r\n{}",
        host, token, route).code == 400);
    GRAFITE_CHECK(calls == 1);
    GRAFITE_CHECK(check(json + "Content-Length: 8192\r\n", std::string(8192, 'x')) == 200);
    GRAFITE_CHECK(calls == 2 && body.size() == 8192);
    // The full response (header + body) is capped before concatenation.
    const auto oversized = encode_response({200, std::string(65536, 'x')});
    GRAFITE_CHECK(oversized.find("HTTP/1.1 500 ") == 0 &&
                  oversized.find("response_too_large") != std::string::npos);
    const auto empty = encode_response({200, {}});
    const auto overhead = empty.size() - 1; // one Content-Length digit
    const auto boundary = 65536 - overhead - 5;
    GRAFITE_CHECK(encode_response({200, std::string(boundary, 'x')}).size() == 65536);
    GRAFITE_CHECK(encode_response({200, std::string(boundary + 1, 'x')}).find(
                  "HTTP/1.1 500 ") == 0);
}

void fragmented_body()
{
    reset_fixture();
    LocalHttp http(0, token, {accept_peer, configure_peer, now}, nullptr, body_route);
    bool shutdown = false;
    unsigned calls = 0;
    auto route = [&](std::string_view, std::string_view target, std::string_view data) {
        GRAFITE_CHECK(target == "/v2/command" && data == "{}");
        ++calls;
        return HttpResponse{200, "{}"};
    };
    const auto send = [&](Peer& peer, std::string_view data) {
        GRAFITE_CHECK(::send(peer.fd, data.data(), data.size(), 0) ==
                      static_cast<ssize_t>(data.size()));
        pollfd readable{last_accepted, POLLIN, 0};
        GRAFITE_CHECK(::poll(&readable, 1, 2000) == 1);
        GRAFITE_CHECK(readable.revents & POLLIN);
        http.poll(route, shutdown);
    };
    const std::string header = "POST /v2/command HTTP/1.1\r\nHost: 127.0.0.1:" +
        std::to_string(http.port()) + "\r\nAuthorization: Bearer " + token +
        "\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n";
    {
        Peer peer(http.port());
        const auto previous = accepted;
        poll_until(http, shutdown, [&] { return accepted == previous + 1; }, route);
        send(peer, header.substr(0, header.size() - 1));
        GRAFITE_CHECK(calls == 0 && http.busy());
        send(peer, "\n{");
        GRAFITE_CHECK(calls == 0 && http.busy());
        send(peer, "}");
        poll_until(http, shutdown, [&] { return calls == 1 && !http.busy(); }, route);
    }
    {
        Peer peer(http.port());
        const auto previous = accepted;
        poll_until(http, shutdown, [&] { return accepted == previous + 1; }, route);
        clock_now += 200ms;
        send(peer, header + "{");
        GRAFITE_CHECK(calls == 1 && http.busy());
        clock_now += 50ms;
        http.poll(route, shutdown);
        GRAFITE_CHECK(calls == 1 && !http.busy());
        GRAFITE_CHECK(http.stats().header_timeouts == 1);
    }
    {
        Peer peer(http.port());
        const auto previous = accepted;
        poll_until(http, shutdown, [&] { return accepted == previous + 1; }, route);
        send(peer, header);
        GRAFITE_CHECK(calls == 1 && http.busy());
        shutdown = true;
        http.poll(route, shutdown);
        GRAFITE_CHECK(calls == 1 && !http.busy());
    }
}

void faults()
{
    reset_fixture();
    LocalHttp http(0, token, {accept_peer, configure_peer, now});
    bool shutdown = false;
    const auto initial_calls = accept_calls;
    accept_error = ECONNABORTED;
    http.poll(handler, shutdown);
    GRAFITE_CHECK(http.stats().accept_errors == 4);
    GRAFITE_CHECK(accept_calls - initial_calls == 4);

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
    reset_fixture();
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
    reset_fixture();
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
    body_policy();
    fragmented_body();
    faults();
    saturated();
    partial_deadline();
    std::cout << "Local HTTP resilience PASS\n";
}
