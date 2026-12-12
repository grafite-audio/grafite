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

#ifndef GRAFITE_APP_SERVICE_LIFECYCLE_HPP
#define GRAFITE_APP_SERVICE_LIFECYCLE_HPP

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <type_traits>

#include "options.hpp"
#include "grafite/runtime/runtime_host.hpp"
#ifdef GRAFITED_LOCAL_HTTP
#include "local_http.hpp"
#endif

namespace grafite::app::service {

using Clock = std::chrono::steady_clock;
static_assert(std::atomic<bool>::is_always_lock_free);
inline std::atomic<bool> interrupted{false};

inline void handle_signal(int) noexcept
{
    interrupted.store(true, std::memory_order_relaxed);
}

inline bool stopping() noexcept
{
    return interrupted.load(std::memory_order_relaxed);
}

inline void install_handlers()
{
    interrupted.store(false, std::memory_order_relaxed);
    if (std::signal(SIGINT, handle_signal) == SIG_ERR ||
        std::signal(SIGTERM, handle_signal) == SIG_ERR)
        throw std::runtime_error("Cannot install shutdown handlers");
}

#ifdef GRAFITED_LOCAL_HTTP
inline void open_listener(std::optional<LocalHttp>& http,
                          const ServiceOptions& o, std::string_view service,
                          PublicAsset asset = nullptr,
                          JsonBodyRoute body_route = nullptr)
{
    if (!o.listen) return;
    if (const char* token = std::getenv("GRAFITED_TOKEN")) {
        if (!valid_token(token))
            throw std::invalid_argument("GRAFITED_TOKEN must have 32..128 URL-safe characters");
        // Explicit legacy mode: never persist an operator-supplied token.
        http.emplace(*o.listen, token, asset, body_route);
    } else {
        http.emplace(*o.listen, discovery::random_hex(32), asset, body_route);
        http->publish_discovery(service);
    }
}
#endif

template<class Finished>
void wait_for_clock(const runtime::RuntimeHost& host, Finished finished)
{
    const auto deadline = Clock::now() + std::chrono::seconds(2);
    while (!host.clock().snapshot() && !stopping()) {
        if (finished() || Clock::now() >= deadline)
            throw std::runtime_error("No processing clock");
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

struct LoopResult {
    bool healthy = true, http_degraded = false;
};

/// Shared foreground control loop. No application or graph semantics.
/// All handler calls and state observation occur on the service owner.
template<class Finished, class State
#ifdef GRAFITED_LOCAL_HTTP
         , class Request
#endif
         >
LoopResult control_loop(const ServiceOptions& o, const runtime::RuntimeHost& host,
                        const char* name, Finished finished, State report_state
#ifdef GRAFITED_LOCAL_HTTP
                        , LocalHttp* http, Request request
#endif
                        )
{
    const auto started = Clock::now();
    auto next = started;
    LoopResult result;
#ifdef GRAFITED_LOCAL_HTTP
    bool shutdown = false;
    auto* const transport = http;
    if (http) std::cout << name << " http=127.0.0.1:" << http->port() << std::endl;
#endif
    while (!stopping() &&
           (!o.seconds || Clock::now() - started < std::chrono::seconds(o.seconds))) {
        if (finished()) { result.healthy = false; break; }
        const auto anchor = host.clock().snapshot();
        if (anchor && io::monotonic_now() - anchor->host_time > 2000000000LL) {
            result.healthy = false;
            std::cerr << "Processing clock stalled\n";
            break;
        }
        if (o.state && Clock::now() >= next) {
            report_state(anchor);
            next = Clock::now() + std::chrono::seconds(1);
        }
#ifdef GRAFITED_LOCAL_HTTP
        if (http) {
            try {
                http->poll([&](auto method, auto target, auto body) {
                    if constexpr (std::is_invocable_v<Request&, const LocalHttp&,
                                      std::string_view, std::string_view,
                                      std::string_view, bool&>)
                        return request(*http, method, target, body, shutdown);
                    else {
                        if (!body.empty())
                            return http_error(400, "request_body_not_supported");
                        return request(*http, method, target, shutdown);
                    }
                }, shutdown);
            } catch (const std::exception& e) {
                http->disable();
                http = nullptr;
                result.http_degraded = true;
                std::cerr << name << " HTTP disabled: " << e.what() << '\n';
            }
            if (shutdown && (!http || !http->busy())) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(http ? 2 : 20));
#else
        (void)name;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
#endif
    }
#ifdef GRAFITED_LOCAL_HTTP
    if (transport) {
        const auto& q = transport->stats();
        std::cout << name << " http_degraded=" << result.http_degraded
                  << " accept_errors=" << q.accept_errors
                  << " resource_backoffs=" << q.resource_backoffs
                  << " configure_errors=" << q.configure_errors
                  << " idle_evictions=" << q.idle_evictions
                  << " header_timeouts=" << q.header_timeouts
                  << " response_timeouts=" << q.response_timeouts << '\n';
    }
#endif
    return result;
}

}  // namespace grafite::app::service

#endif
