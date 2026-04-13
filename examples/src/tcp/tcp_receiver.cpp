// ─────────────────────────────────────────────────────────────────
//  tcp_receiver.cpp   (CLIENT side)
//
//  Connects to the sender's TCP server and receives SensorData.
//
//  MUST start AFTER tcp_sender is running.
//
//  Build:
//    g++ -std=c++17 -Iinclude tcp_receiver.cpp \
//        src/tcp_transport.cpp src/broker.cpp src/node.cpp \
//        -lpthread -o tcp_receiver
//
//  Run (same machine):
//    ./tcp_receiver
//
//  Run (different machine — pass server IP as argument):
//    ./tcp_receiver 192.168.1.100
// ─────────────────────────────────────────────────────────────────

#include "TcpChannel.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running { true };

// ─────────────────────────────────────────────────────────────────
//  Free function callback — fires on the poll thread
//  every time a TCP message arrives from the server
// ─────────────────────────────────────────────────────────────────
void on_sensor_data(const commframe::Message& msg)
{
    // ── Decode bytes → struct ─────────────────────────────────────
    SensorData data;
    if (!TcpChannel::decode(msg, data)) {
        std::cerr << "[RECEIVER] size mismatch!"
                  << " got="      << msg.payload.size()
                  << " expected=" << sizeof(SensorData) << "\n";
        return;
    }

    // ── Compute latency ───────────────────────────────────────────
    //  Meaningful on same machine or with NTP-synced clocks
    uint64_t latency_us = now_us() - data.timestamp_us;

    // ── Use the data ──────────────────────────────────────────────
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

    // ── Create channel in CLIENT mode ─────────────────────────────
    TcpChannel ch(TcpChannel::Mode::CLIENT, 2, "tcp_receiver");

    // ── Server IP: argv[1] or default 127.0.0.1 ──────────────────
    //  Same machine:      ./tcp_receiver
    //  Different machine: ./tcp_receiver 192.168.1.100
    if (argc >= 2)
        ch.set_server_ip(argv[1]);

    try {
        ch.start();
    } catch (const std::exception& e) {
        std::cerr << "[RECEIVER] " << e.what() << "\n"
                  << "[RECEIVER] Make sure tcp_sender is running first.\n";
        return 1;
    }

    // ── Register callback ─────────────────────────────────────────
    ch.subscribe(on_sensor_data);

    std::cout << "[RECEIVER] Connected — listening for data. Ctrl-C to quit\n\n";

    // ── Keep alive — callback fires on poll thread ─────────────────
    while (g_running)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    ch.stop();
    std::cout << "[RECEIVER] stopped\n";
    return 0;
}
