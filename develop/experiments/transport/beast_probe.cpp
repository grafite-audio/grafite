// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// Experimental loopback-only transport probe; not a daemon endpoint.
#include <utility>
#include <boost/asio.hpp>
#include <boost/beast.hpp>
#include <boost/version.hpp>
#include <chrono>
#include <iostream>
#include <memory>
#include <thread>

namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = net::ip::tcp;
using namespace std::chrono_literals;

struct Peer : std::enable_shared_from_this<Peer> {
    beast::tcp_stream stream;
    beast::flat_static_buffer<8192> buffer;
    http::request_parser<http::string_body> parser;
    http::response<http::string_body> response;
    unsigned& active;

    Peer(tcp::socket socket, unsigned& count)
        : stream(std::move(socket)), active(count)
    {
        ++active;
        parser.header_limit(4096);
        parser.body_limit(4096);
    }
    ~Peer() { --active; }

    void start()
    {
        stream.expires_after(250ms);
        http::async_read(stream, buffer, parser,
            [self = shared_from_this()](beast::error_code ec, std::size_t) {
                if (!ec) self->reply();
            });
    }

    void reply()
    {
        const auto& request = parser.get();
        response.version(11);
        response.keep_alive(false);
        response.result(request.target() == "/probe" &&
            (request.method() == http::verb::get ||
             request.method() == http::verb::post)
            ? http::status::ok : http::status::bad_request);
        response.set(http::field::content_type, "application/json");
        response.body() = "{\"ok\":true}";
        response.prepare_payload();
        stream.expires_after(1s);
        http::async_write(stream, response,
            [self = shared_from_this()](beast::error_code, std::size_t) {});
    }
};

int main()
{
    unsigned active = 0;
    net::io_context io(1);
    tcp::acceptor acceptor(io, {net::ip::address_v4::loopback(), 0});
    acceptor.non_blocking(true);
    std::cout << "port=" << acceptor.local_endpoint().port()
              << " boost=" << BOOST_LIB_VERSION << std::endl;
    for (;;) {
        // Bounded accept and completion work per owner iteration.
        for (unsigned i = 0; i < 4 && active < 8; ++i) {
            beast::error_code ec;
            tcp::socket socket(io);
            acceptor.accept(socket, ec);
            if (ec == net::error::would_block || ec == net::error::try_again)
                break;
            if (ec) return 1;
            std::make_shared<Peer>(std::move(socket), active)->start();
        }
        if (io.stopped()) io.restart();
        for (unsigned i = 0; i < 32 && io.poll_one(); ++i) {}
        std::this_thread::sleep_for(2ms);
    }
}
