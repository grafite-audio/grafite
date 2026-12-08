// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITED_SESSION_SERVICE_HPP
#define GRAFITED_SESSION_SERVICE_HPP

#include "options.hpp"

namespace grafite::app::service { class LocalHttp; }

namespace grafite::daemon {

int launch_session(const Options& options
#ifdef GRAFITED_LOCAL_HTTP
                   , app::service::LocalHttp* listener
#endif
                   );

}  // namespace grafite::daemon

#endif
