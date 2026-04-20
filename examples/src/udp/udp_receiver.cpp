
// #include "UdpChannel.hpp"
// #include <iostream>
// #include <thread>
// #include <chrono>
// #include <atomic>
// #include <csignal>

// static std::atomic<bool> g_running { true };

// // ─────────────────────────────────────────────────────────────────
// //  Fires on the poll thread every time a UDP packet arrives
// // ─────────────────────────────────────────────────────────────────
// void on_sensor_data(const commframe::Message& msg)
// {
//     // ── Step 1: ignore own messages ───────────────────────────────
//     //  Both sender and receiver bind the same port.
//     //  On the same machine the sender hears its own broadcast.
//     //  Filter by src_node so the receiver only processes foreign data.
//     if (msg.header.src_node == 2) return;   // 2 = this receiver's node_id

//     // ── Step 2: decode bytes → struct ────────────────────────────
//     SensorData data;
//     if (!UdpChannel::decode(msg, data)) {
//         std::cerr << "[RECEIVER] size mismatch!"
//                   << " got="      << msg.payload.size()
//                   << " expected=" << sizeof(SensorData) << "\n";
//         return;
//     }

//     // ── Step 3: compute latency ───────────────────────────────────
//     //  Only meaningful when sender and receiver share the same clock
//     //  (same machine, or NTP-synced clocks).
//     uint64_t latency_us = now_us() - data.timestamp_us;

//     // ── Step 4: use the data ──────────────────────────────────────
//     std::cout << "[RECEIVER]"
//               << "  src_node=" << msg.header.src_node
//               << "  seq="      << data.seq
//               << "  sensor="   << data.sensor_id
//               << "  temp="     << data.temperature  << " C"
//               << "  press="    << data.pressure     << " hPa"
//               << "  hum="      << data.humidity     << " %"
//               << "  latency="  << latency_us        << " us"
//               << "  ch[0]="    << data.channels[0]
//               << "\n";
// }

// int main()
// {
//     std::signal(SIGINT, [](int){ g_running = false; });

//     // ── Create channel ────────────────────────────────────────────
//     //  node_id=2 (different from sender node_id=1)
//     //  Used inside on_sensor_data to filter out own broadcasts
//     UdpChannel ch(2, "udp_receiver");

//     try {
//         ch.start();
//     } catch (const std::exception& e) {
//         std::cerr << "[RECEIVER] " << e.what() << "\n";
//         return 1;
//     }

//     // Register callback 
//     ch.subscribe(on_sensor_data);

//     std::cout << "[RECEIVER] Listening on port "
//               << UdpChannel::BIND_PORT
//               << " — Ctrl-C to quit\n\n";

//     while (g_running)
//         std::this_thread::sleep_for(std::chrono::milliseconds(100));

//     ch.stop();
//     std::cout << "[RECEIVER] stopped\n";
//     return 0;
// }

#include "commframe.hpp"
#include "shared_types.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running{true};

void on_udp_sensor_data(const commframe::Message& msg) {
    if (msg.payload.size() != sizeof(SensorData)) {
        std::cerr << "[UDP SUB] Size mismatch! got=" << msg.payload.size() 
                  << " expected=" << sizeof(SensorData) << "\n";
        return;
    }
    
    SensorData data;
    std::memcpy(&data, msg.payload.data(), sizeof(SensorData));
    
    uint64_t latency_us = now_us() - data.timestamp_us;
    
    std::cout << "[UDP SUB] seq=" << data.seq 
              << " temp=" << data.temperature << "°C"
              << " press=" << data.pressure << " hPa"
              << " latency=" << latency_us << "us\n";
}

commframe::UDPConfig setupUDPSubscriberConfig() {
    commframe::UDPConfig cfg;
    cfg.port = 9000;
    cfg.is_creator = false;          // Receiver
    cfg.multicast_group = "127.0.0.1"; // Must match publisher
    cfg.multicast_group = "";      // Uncomment for unicast
    cfg.bind_address = "0.0.0.0";
    cfg.buffer_size = 65536;
    cfg.reconnect_retry_ms = 1000;
    cfg.node_id = 2;
    cfg.node_name = "UDP_Subscriber";
    return cfg;
}

int main() {
    std::signal(SIGINT, [](int) { g_running = false; });
    
    commframe::UDPConfig cfg = setupUDPSubscriberConfig();
    commframe::Node node(cfg.node_id, cfg.node_name);
    node.add_transport(std::make_shared<commframe::UDPTransport>(cfg));
    
    if (node.start() != commframe::Error::OK) {
        std::cerr << "[UDP SUB] Failed to start\n";
        return 1;
    }
    
    node.subscribe(Topics::SENSOR_DATA, on_udp_sensor_data);
    
    std::cout << "[UDP SUB] Listening on port " << cfg.port;
    if (!cfg.multicast_group.empty()) {
        std::cout << " multicast group " << cfg.multicast_group;
    }
    std::cout << " — Ctrl-C to quit\n\n";
    
    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    node.stop();
    std::cout << "[UDP SUB] Stopped\n";
    return 0;
}