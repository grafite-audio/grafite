// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#include <grafite/client/client.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include <type_traits>
#include <utility>

namespace {
using namespace grafite::client;
using namespace std::chrono_literals;

static_assert(!std::is_copy_constructible_v<CommandStream>);
static_assert(std::is_move_constructible_v<CommandStream>);

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
template<class E, class F>
void throws(F f)
{
    try { f(); }
    catch (const E&) { return; }
    throw std::runtime_error("expected exception");
}
template<class F>
void until(F f)
{
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline) {
        if (f()) return;
        std::this_thread::sleep_for(20ms);
    }
    throw std::runtime_error("state polling timeout");
}
void live(Client& client)
{
    require(client.session().id == "poly_voice", "session identity");
    const auto graphs = client.graphs(0,1);
    require(graphs.total == 1 && graphs.items.at(0).id == "voice" &&
            !graphs.next_offset, "graph page");
    require(client.buses().items.at(0).channels == 2, "bus width");
    bool keyboard = false;
    for (std::size_t offset = 0;;) {
        const auto p = client.queues(offset,1);
        for (const auto& q : p.items)
            if (q.id == "keyboard") keyboard = q.midi_writable && q.cancel_supported;
        if (!p.next_offset) break;
        offset = *p.next_offset;
    }
    require(keyboard, "queue capabilities");
    require(client.modules("voice").items.at(0).panic_supported, "module capability");
    auto stream = client.open_stream();
    auto other = client.open_stream();
    require(stream.stream_id() != other.stream_id(), "stream identities");
    const auto bad = stream.submit(Parameter{
        "voice","parameters","master_gain",5,client.arrival()});
    require(bad.sequence == 1 &&
            std::get<Rejected>(bad.outcome).error == "parameter_out_of_range", "rejection");
    const auto good = stream.submit(Parameter{
        "voice","parameters","master_gain",0.125,client.arrival()});
    require(good.sequence == 2 && std::holds_alternative<Queued>(good.outcome), "admission");
    until([&] {
        for (std::size_t offset = 0;;) {
            const auto p = client.parameters("voice",offset,1);
            for (const auto& s : p.items)
                if (s.key == "master_gain") return s.requested == 0.125 &&
                    s.applied && *s.applied == 0.125 && p.applied_sequence &&
                    p.applied_frame_end.has_value();
            if (!p.next_offset) return false;
            offset = *p.next_offset;
        }
    });
    const auto mute = std::get<Operation>(other.submit(Mute{true}).outcome).request_id;
    until([&] { return client.status().host_mute.completed_id == mute; });
    const auto status = client.status();
    require(status.backend == "null" && status.clock_anchor_frame.has_value(), "status");
    const auto frame = *status.clock_anchor_frame +
        static_cast<std::uint64_t>(1.5 * status.sample_rate);
    const auto note = std::get<Queued>(
        stream.submit(Midi{"keyboard",{144,69,100},client.at_frame(frame)}).outcome);
    require(note.scheduled_frame == frame && !note.adjustment_frames, "explicit schedule");
    const auto cancel = std::get<Operation>(stream.submit(Cancel{"keyboard"}).outcome).request_id;
    until([&] { return client.cancel_state("keyboard").completed_id == cancel; });
    const auto panic = std::get<Operation>(stream.submit(Panic{"voice","synth"}).outcome).request_id;
    until([&] { return client.panic_state("voice","synth").completed_id == panic; });
    stream.close();
    other.close();
    require(client.status().host_mute.completed_muted, "stream close altered runtime");
    client.shutdown();
}
void choices(Client& client)
{
    const auto page = client.parameters("voice");
    require(page.items.size() == 2, "choice page size");
    require(page.items[0].choices.empty(), "legacy scalar");
    const auto& discrete = page.items[1];
    require(discrete.choices.size() == 3 &&
            discrete.choices[0] == ParameterChoice{-2, "negative"} &&
            discrete.choices[2] == ParameterChoice{5, "high"} &&
            discrete.applied == 0, "discrete choice metadata");
    throws<ProtocolError>([&] { (void)client.parameters("voice"); });
    throws<ProtocolError>([&] { (void)client.parameters("voice"); });
}
void retry(Client& client)
{
    auto stream = client.open_stream();
    throws<std::invalid_argument>([&] {
        (void)stream.submit(Parameter{"bad/key","i","k",1,client.arrival()});
    });
    require(!stream.pending(), "invalid input changed stream");
    throws<UncertainSubmission>([&] { (void)stream.submit(Mute{true}); });
    require(stream.pending(), "lost receipt not retained");
    throws<ClientError>([&] { (void)stream.submit(Mute{false}); });
    throws<ClientError>([&] { stream.close(); });
    auto moved = std::move(stream);
    throws<ClientError>([&] { (void)stream.retry(); });
    const auto first = moved.retry();
    require(first.replayed && first.sequence == 1 &&
            std::get<Operation>(first.outcome).request_id == 7, "retry result");
    const auto rejected = moved.submit(Parameter{"g","i","k",5,client.arrival()});
    require(rejected.sequence == 2 &&
            std::get<Rejected>(rejected.outcome).error == "parameter_out_of_range",
            "rejection sequence");
    const auto last = moved.submit(Midi{"q",{144,60,100},
        client.at_frame(std::numeric_limits<std::uint64_t>::max())});
    require(last.sequence == 3 && std::get<Queued>(last.outcome).scheduled_frame ==
            std::numeric_limits<std::uint64_t>::max(), "uint64 frame");
    moved.close();
}
void expired(Client& client)
{
    auto stream = client.open_stream();
    throws<UncertainSubmission>([&] { (void)stream.submit(Cancel{"q"}); });
    throws<RemoteError>([&] { (void)stream.retry(); });
    require(stream.pending() && stream.faulted(), "expired stream");
    throws<ClientError>([&] { (void)stream.retry(); });
    stream.abandon();
}
void contradictory(Client& client)
{
    auto stream = client.open_stream();
    throws<UncertainSubmission>([&] { (void)stream.submit(Mute{true}); });
    require(stream.pending(), "contradictory receipt");
    const auto r = stream.retry();
    require(std::holds_alternative<Indeterminate>(r.outcome) &&
            stream.faulted() && !stream.pending(), "indeterminate outcome");
    throws<ClientError>([&] { (void)stream.submit(Mute{false}); });
    stream.close();
}
} // namespace

int main(int argc, char** argv)
{
    try {
        require(argc == 3, "expected mode and port");
        const auto port = static_cast<unsigned>(std::stoul(argv[2]));
        const std::string mode(argv[1]);
        if (mode == "discover-empty") {
            require(discover().empty(), "stale or absent discovery record");
            throws<ClientError>([] { (void)Client::connect_local(); });
            return 0;
        }
        if (mode == "discover-invalid") {
            throws<ClientError>([] { (void)discover(); });
            return 0;
        }
        if (mode == "discover-ambiguous") {
            require(discover().size() == 2, "expected two live records");
            throws<ClientError>([] { (void)Client::connect_local(); });
            return 0;
        }
        if (mode == "discover-live") {
            const auto instances = discover();
            require(instances.size() == 1 && instances[0].port == port, "discovery");
            auto c = Client::connect_local(port, instances[0].instance);
            live(c);
            return 0;
        }
        const auto* token = std::getenv("GRAFITED_TOKEN");
        require(token != nullptr, "missing bearer");
        if (mode == "framing") {
            throws<ProtocolError>([&] { Client c(port, token); });
        } else if (mode == "deadline" || mode == "truncated") {
            throws<TransportError>([&] { Client c(port, token, 150ms); });
        } else {
            Client c(port, token);
            if (mode == "live") live(c);
            else if (mode == "choices") choices(c);
            else if (mode == "retry") retry(c);
            else if (mode == "expired") expired(c);
            else if (mode == "contradictory") contradictory(c);
            else throw std::runtime_error("unknown mode");
        }
        std::cout << "C++ client PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
