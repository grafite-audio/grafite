// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// Experimental loopback-only transport probe; not a daemon endpoint.
#include <microhttpd.h>
#include <netinet/in.h>
#include <chrono>
#include <cstring>
#include <iostream>
#include <memory>
#include <new>
#include <thread>

using namespace std::chrono_literals;

#if MHD_VERSION >= 0x00097002
using Result = MHD_Result;
#else
using Result = int;
#endif

struct Request {
    std::size_t bytes = 0;
};

void completed(void*, MHD_Connection*, void** cls, MHD_RequestTerminationCode)
{
    delete static_cast<Request*>(*cls);
    *cls = nullptr;
}

Result handle(void*, MHD_Connection* connection, const char* url,
              const char* method, const char*, const char*,
              std::size_t* upload_size, void** cls)
{
    if (!*cls) {
        *cls = new (std::nothrow) Request;
        return *cls ? MHD_YES : MHD_NO;
    }
    auto& request = *static_cast<Request*>(*cls);
    if (*upload_size) {
        if (*upload_size > 4096 - request.bytes) return MHD_NO;
        request.bytes += *upload_size;
        *upload_size = 0;
        return MHD_YES;
    }
    char body[] = "{\"ok\":true}";
    auto* response = MHD_create_response_from_buffer(
        sizeof(body) - 1, body, MHD_RESPMEM_MUST_COPY);
    if (!response) return MHD_NO;
    const auto status = std::strcmp(url, "/probe") == 0 &&
        (std::strcmp(method, "GET") == 0 || std::strcmp(method, "POST") == 0)
        ? MHD_HTTP_OK : MHD_HTTP_BAD_REQUEST;
    const auto result =
        MHD_add_response_header(response, "Content-Type", "application/json") == MHD_YES &&
        MHD_add_response_header(response, "Connection", "close") == MHD_YES
        ? MHD_queue_response(connection, status, response) : MHD_NO;
    MHD_destroy_response(response);
    return result;
}

int main()
{
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    // No internal polling thread. The connection timeout is idle-based,
    // not the equivalent of Beast's absolute request deadline.
    std::unique_ptr<MHD_Daemon, decltype(&MHD_stop_daemon)> daemon(
        MHD_start_daemon(0, 0, nullptr, nullptr, &handle, nullptr,
            MHD_OPTION_SOCK_ADDR, reinterpret_cast<sockaddr*>(&local),
            MHD_OPTION_CONNECTION_LIMIT, 8u,
            MHD_OPTION_CONNECTION_MEMORY_LIMIT, std::size_t{16384},
            MHD_OPTION_CONNECTION_TIMEOUT, 1u,
            MHD_OPTION_NOTIFY_COMPLETED, &completed, nullptr,
            MHD_OPTION_END),
        &MHD_stop_daemon);
    if (!daemon) return 1;
    const auto* info = MHD_get_daemon_info(daemon.get(), MHD_DAEMON_INFO_BIND_PORT);
    if (!info || !info->port) return 1;
    std::cout << "port=" << info->port << " mhd=" << MHD_get_version() << std::endl;
    for (;;) {
        if (MHD_run(daemon.get()) != MHD_YES) return 1;
        std::this_thread::sleep_for(2ms);
    }
}
