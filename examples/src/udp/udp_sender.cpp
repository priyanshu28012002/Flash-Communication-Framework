// #include "UdpChannel.hpp"
// #include <iostream>
// #include <cmath>
// #include <thread>
// #include <chrono>
// #include <atomic>
// #include <csignal>

// static std::atomic<bool> g_running { true };

// int main()
// {
//     std::signal(SIGINT, [](int){ g_running = false; });

//     UdpChannel ch(1, "udp_sender");

//     try {
//         ch.start();
//     } catch (const std::exception& e) {
//         std::cerr << "[SENDER] " << e.what() << "\n";
//         return 1;
//     }

//     std::cout << "[SENDER] Broadcasting every 500 ms — Ctrl-C to quit\n\n";

//     uint32_t seq = 0;

//     while (g_running)
//     {
//         // ── Fill the struct ───────────────────────────────────────
//         SensorData data;
//         data.timestamp_us = now_us();
//         data.sensor_id    = 1;
//         data.seq          = seq++;
//         data.temperature  = 25.0f + 3.0f * std::sin(seq * 0.05f);
//         data.pressure     = 1013.25f + std::cos(seq * 0.03f);
//         data.humidity     = 55.0f + 5.0f * std::sin(seq * 0.07f);

//         for (int i = 0; i < 8; ++i)
//             data.channels[i] = static_cast<float>(i) * 0.1f;

//         // ── Send ──────────────────────────────────────────────────
//         commframe::Error e = ch.send(data);

//         if (e == commframe::Error::OK)
//             std::cout << "[SENDER] seq=" << data.seq
//                       << "  temp="       << data.temperature << " C"
//                       << "  press="      << data.pressure    << " hPa\n";
//         else
//             std::cerr << "[SENDER] error: "
//                       << commframe::error_str(e) << "\n";

//         std::this_thread::sleep_for(std::chrono::milliseconds(500));
//     }

//     ch.stop();
//     std::cout << "[SENDER] stopped. total sent=" << seq << "\n";
//     return 0;
// }

#include "commframe.hpp"
#include "shared_types.hpp"
#include <iostream>
#include <cstring>
#include <cmath>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running{true};

commframe::UDPConfig setupUDPPublisherConfig() {
    commframe::UDPConfig cfg;
    cfg.port = 9000;
    cfg.is_creator = true;           // Sender
    cfg.multicast_group = "127.0.0.1"; // Use multicast (empty for unicast)
    cfg.multicast_group = "";     // Uncomment for unicast
    cfg.multicast_loopback = true;
    cfg.ttl = 1;
    cfg.buffer_size = 65536;
    cfg.node_id = 1;
    cfg.node_name = "UDP_Publisher";
    return cfg;
}

int main() {
    std::signal(SIGINT, [](int) { g_running = false; });
    
    commframe::UDPConfig cfg = setupUDPPublisherConfig();
    commframe::Node node(cfg.node_id, cfg.node_name);
    node.add_transport(std::make_shared<commframe::UDPTransport>(cfg));
    
    if (node.start() != commframe::Error::OK) {
        std::cerr << "[UDP PUB] Failed to start\n";
        return 1;
    }
    
    std::cout << "[UDP PUB] Started on port " << cfg.port;
    if (!cfg.multicast_group.empty()) {
        std::cout << " multicast group " << cfg.multicast_group;
    }
    std::cout << "\n";
    
    uint32_t seq = 0;
    
    while (g_running) {
        SensorData data;
        data.timestamp_us = now_us();
        data.sensor_id = 42;
        data.seq = seq++;
        data.temperature = 25.0f + 3.0f * std::sin(seq * 0.05f);
        data.pressure = 1013.25f + std::cos(seq * 0.03f);
        data.humidity = 55.0f + 5.0f * std::sin(seq * 0.07f);
        // data.temperature2 = data.temperature + 0.5f;
        // data.pressure2 = data.pressure - 2.0f;
        // data.humidity2 = data.humidity - 3.0f;
        
        for (int i = 0; i < 8; ++i) {
            data.channels[i] = static_cast<float>(i) * 0.1f + seq * 0.001f;
        }
        
        node.publish(Topics::SENSOR_DATA, &data, sizeof(SensorData),
                     0, commframe::Priority::NORMAL, commframe::TransportKind::UDP);
        
        std::cout << "[UDP PUB] seq=" << data.seq 
                  << " temp=" << data.temperature << "°C"
                  << " press=" << data.pressure << " hPa\n";
        
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    
    node.stop();
    std::cout << "[UDP PUB] Stopped\n";
    return 0;
}