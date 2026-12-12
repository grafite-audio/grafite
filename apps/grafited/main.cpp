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

#include "session_service.hpp"
#include "native_midi_sources.hpp"
#include "../common/service/lifecycle.hpp"

#include <exception>
#include <iostream>
#include <string>

int main(int argc, char** argv)
try {
    using namespace grafite::daemon;
    if (argc == 2 && std::string(argv[1]) == "--help") { usage(); return 0; }
    if (argc == 2 && std::string(argv[1]) == "--list-midi") {
        NativeMidiSources::list();
        return 0;
    }
    const auto options = parse(argc, argv);
    grafite::app::service::install_handlers();
#ifdef GRAFITED_LOCAL_HTTP
    std::optional<grafite::app::service::LocalHttp> http;
    grafite::app::service::open_listener(http, options, "grafited", nullptr,
                                         session_v2_body_route);
    return launch_session(options, http ? &*http : nullptr);
#else
    return launch_session(options);
#endif
} catch (const std::exception& e) {
    std::cerr << "grafited: " << e.what() << '\n';
    return 1;
}
