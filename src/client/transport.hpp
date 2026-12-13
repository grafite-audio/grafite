// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <chrono>
#include <string>
#include <string_view>

namespace grafite::client::detail {
struct Response {
    unsigned status;
    std::string body;
};

class Transport {
public:
    Transport(unsigned port, std::string token, std::chrono::milliseconds timeout);
    Response request(std::string_view method, std::string_view path,
                     std::string_view body = {}) const;
private:
    unsigned port_;
    std::string token_;
    std::chrono::milliseconds timeout_;
};
}
