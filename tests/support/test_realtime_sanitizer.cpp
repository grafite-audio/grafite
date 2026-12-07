// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "processing_probe.hpp"
#include <cstdlib>
#include <string_view>

template<class F>
void realtime(F&& f) [[clang::nonblocking]]
{
    f();
}

void violation() [[clang::nonblocking]]
{
    // Indirect volatile call prevents the compiler eliminating malloc/free.
    void* (*volatile allocate)(std::size_t) = std::malloc;
    void* p = allocate(64);
    std::free(p);
}

int main(int argc, char** argv)
{
    if (argc > 1 && std::string_view(argv[1]) == "--violate") {
        violation();
        return 0;
    }
    grafite::test::exercise_processing([](auto&& process) {
        realtime(process);
    });
}
