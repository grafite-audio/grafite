// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_TEST_SUBTRACTIVE_FEEDBACK_FIXTURE_HPP
#define GRAFITE_TEST_SUBTRACTIVE_FEEDBACK_FIXTURE_HPP

#include <algorithm>
#include <string>

#include "grafite/session/session_definition.hpp"

namespace grafite::test {

// Reconstruct the E4d.4c.2 topology for exact legacy patch comparisons.
// Only used on the shipped, unmodified instrument definition.
inline void remove_subtractive_feedback(session::SessionDefinition& d)
{
    auto& g = d.graphs.at(0);
    const auto added = [](const std::string& id) {
        return id == "feedback_send_clamp" || id == "feedback_level" ||
            id == "feedback_return_clamp" || id == "enable_feedback" ||
            id == "sum3feedback";
    };
    for (auto& link : g.audio_connections)
        if (link.destination.module == "mix" && link.destination.port == "b")
            link.source = {"sum3external", "signal"};
    std::erase_if(g.modules, [&](const auto& m) { return added(m.identity.id); });
    std::erase_if(g.audio_connections, [&](const auto& l) {
        return added(l.source.module) || added(l.destination.module);
    });
    std::erase_if(g.event_inputs, [&](const auto& p) { return added(p.id); });
    std::erase_if(g.event_input_connections, [&](const auto& l) {
        return added(l.source);
    });
    std::erase_if(g.parameter_buses, [&](const auto& p) { return added(p.input); });
    std::erase_if(d.event_inputs, [&](const auto& q) { return added(q.input.port); });
    std::erase_if(g.audio_inputs, [](const auto& p) {
        return p.identity.id == "feedback_return";
    });
    std::erase_if(g.audio_outputs, [](const auto& p) {
        return p.identity.id == "feedback_send";
    });
    std::erase_if(g.audio_input_connections, [](const auto& l) {
        return l.source == "feedback_return";
    });
    std::erase_if(g.audio_output_connections, [](const auto& l) {
        return l.destination == "feedback_send";
    });
    std::erase_if(d.delayed_audio_connections, [](const auto& l) {
        return l.source.graph == "voice" && l.source.port == "feedback_send" &&
               l.destination.graph == "voice" && l.destination.port == "feedback_return";
    });
}

} // namespace grafite::test

#endif
