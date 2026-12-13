// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITED_SESSION_SERVICE_HPP
#define GRAFITED_SESSION_SERVICE_HPP

#include "options.hpp"
#include <string_view>

namespace grafite::app::service { class LocalHttp; }

namespace grafite::daemon {

// Exact routes eligible for a JSON POST body on the session listener.
inline bool session_v2_body_route(std::string_view target) noexcept
{
    return target == "/v2/streams/open" || target == "/v2/streams/close" ||
           target == "/v2/commands" || target == "/v2/shutdown";
}

int launch_session(const Options& options
#ifdef GRAFITED_LOCAL_HTTP
                   , app::service::LocalHttp* listener
#endif
                   );

}  // namespace grafite::daemon

#endif
