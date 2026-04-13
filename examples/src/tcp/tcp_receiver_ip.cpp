// ─────────────────────────────────────────────────────────────────
//  tcp_receiver.cpp   (CLIENT)
//
//  Usage:
//    ./tcp_receiver <source_ip> <target_ip>
//
//  Examples (same machine):
//    ./tcp_receiver 127.0.0.1 127.0.0.1
//
//  Examples (different machines):
//    ./tcp_receiver 192.168.1.20 192.168.1.10
//    │                │           └── server machine IP (target)
//    │                └── this machine IP (source)
//    └── run on 192.168.1.20
//
//  Build:
//    g++ -std=c++17 -Iinclude tcp_receiver.cpp \
//        src/tcp_transport.cpp src/broker.cpp src/node.cpp \
//        -lpthread -o tcp_receiver
// ─────────────────────────────────────────────────────────────────

#include "TcpChannel_ip.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running { true };

// ─────────────────────────────────────────────────────────────────
//  Free function callback
// ─────────────────────────────────────────────────────────────────
void on_sensor_data(const commframe::Message& msg)
{
    SensorData data;
    if (!TcpChannel::decode(msg, data)) {
        std::cerr << "[RECEIVER] size mismatch!"
                  << " got="      << msg.payload.size()
                  << " expected=" << sizeof(SensorData) << "\n";
        return;
    }

    uint64_t latency_us = now_us() - data.timestamp_us;

    std::cout << "[RECEIVER]"
              << "  src="     << msg.header.src_node
              << "  seq="     << data.seq
              << "  temp="    << data.temperature  << " C"
              << "  press="   << data.pressure     << " hPa"
              << "  hum="     << data.humidity     << " %"
              << "  latency=" << latency_us        << " us\n";
}

// ─────────────────────────────────────────────────────────────────
int main(int argc, char* argv[])
{
    std::signal(SIGINT, [](int){ g_running = false; });

    // ── IP config ─────────────────────────────────────────────────
    //  source_ip = this machine (where receiver runs)
    //  target_ip = server machine (where sender runs)
    std::string source_ip = "127.0.0.1";   // same machine test
    std::string target_ip = "127.0.0.1";   // sender is on same machine

    std::cout << "[RECEIVER] source_ip = " << source_ip
              << "  (this machine)\n"
              << "[RECEIVER] target_ip = " << target_ip
              << "  (server machine)\n";

    // ── Create channel ────────────────────────────────────────────
    TcpChannel ch(
        TcpChannel::Mode::CLIENT,
        source_ip,    // this machine
        target_ip,    // server machine — connects here
        2,            // node_id
        "tcp_receiver"
    );

    try {
        ch.start();
    } catch (const std::exception& e) {
        std::cerr << "[RECEIVER] " << e.what() << "\n"
                  << "[RECEIVER] Start tcp_sender first.\n";
        return 1;
    }

    ch.subscribe(on_sensor_data);

    std::cout << "[RECEIVER] Connected — Ctrl-C to quit\n\n";

    while (g_running)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ch.stop();
    std::cout << "[RECEIVER] stopped\n";
    return 0;
}