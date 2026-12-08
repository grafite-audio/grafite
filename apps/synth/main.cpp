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

#include "service.hpp"

#include <exception>
#include <iostream>
#include <string>

int main(int argc, char** argv)
try {
    using namespace grafite::app::synth;
    if (argc == 2 && std::string(argv[1]) == "--help") { usage(); return 0; }
    if (argc == 2 && std::string(argv[1]) == "--self-test") return self_test();
    if (argc == 2 && std::string(argv[1]) == "--self-test-multigraph") return self_test_multigraph();
    const auto options = parse(argc, argv);
    if (options.list_midi) { list_midi(options); return 0; }
    return launch(options);
} catch (const std::exception& e) {
    std::cerr << "grafite_synth: " << e.what() << '\n';
    return 1;
}
