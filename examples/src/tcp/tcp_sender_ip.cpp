// ─────────────────────────────────────────────────────────────────
//  tcp_sender.cpp   (SERVER)
//
//  Usage:
//    ./tcp_sender <source_ip>
//
//  Examples:
//    ./tcp_sender 192.168.1.10       ← bind to specific interface
//    ./tcp_sender 0.0.0.0            ← bind to all interfaces
//
//  Build:
//    g++ -std=c++17 -Iinclude tcp_sender.cpp \
//        src/tcp_transport.cpp src/broker.cpp src/node.cpp \
//        -lpthread -o tcp_sender
// ─────────────────────────────────────────────────────────────────

#include "TcpChannel_ip.hpp"
#include <iostream>
#include <cmath>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running { true };

int main(int argc, char* argv[])
{
    std::signal(SIGINT, [](int){ g_running = false; });

    // ── IP config ─────────────────────────────────────────────────
    //  source_ip = this machine (server binds here)
    //  target_ip = "0.0.0.0" means accept connections from anyone
    std::string source_ip = "127.0.0.1";   // same machine test
    std::string target_ip = "0.0.0.0";    // accept from anyone

    std::cout << "[SENDER] source_ip = " << source_ip << "\n"
              << "[SENDER] target_ip = " << target_ip
              << "  (accepts any client)\n";

    // ── Create channel ────────────────────────────────────────────
    TcpChannel ch(
        TcpChannel::Mode::SERVER,
        source_ip,    // bind address
        target_ip,    // accept from anyone
        1,            // node_id
        "tcp_sender"
    );

    try {
        ch.start();
    } catch (const std::exception& e) {
        std::cerr << "[SENDER] " << e.what() << "\n";
        return 1;
    }

    std::cout << "[SENDER] Waiting for receiver to connect …\n"
              << "[SENDER] Streaming every 500 ms — Ctrl-C to quit\n\n";

    uint32_t seq = 0;

    while (g_running)
    {
        SensorData data;
        data.timestamp_us = now_us();
        data.sensor_id    = 1;
        data.seq          = seq++;
        data.temperature  = 25.0f + 3.0f * std::sin(seq * 0.05f);
        data.pressure     = 1013.25f + std::cos(seq * 0.03f);
        data.humidity     = 55.0f + 5.0f * std::sin(seq * 0.07f);
        for (int i = 0; i < 8; ++i)
            data.channels[i] = static_cast<float>(i) * 0.1f;

        commframe::Error e = ch.send(data);

        if (e == commframe::Error::OK)
            std::cout << "[SENDER] seq="  << data.seq
                      << "  temp="        << data.temperature << " C"
                      << "  press="       << data.pressure    << " hPa\n";
        else
            std::cerr << "[SENDER] send error: "
                      << commframe::error_str(e) << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    ch.stop();
    std::cout << "[SENDER] stopped. total sent=" << seq << "\n";
    return 0;
}