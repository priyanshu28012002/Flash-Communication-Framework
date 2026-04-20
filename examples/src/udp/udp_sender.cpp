#include "commframe.hpp"
#include "shared_types.hpp"
#include <iostream>
#include <cstring>
#include <cmath>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <vector>
#include <memory>

static std::atomic<bool> g_running{true};

// Single configuration function with port parameter
commframe::UDPConfig setupUDPPublisherConfig(uint16_t port) {
    commframe::UDPConfig cfg;
    cfg.port = port;
    cfg.is_creator = true;          
    cfg.multicast_group = "";       // Empty for unicast (use localhost)
    cfg.multicast_loopback = true;
    cfg.ttl = 1;
    cfg.buffer_size = 65536;
    cfg.node_id = 1;
    cfg.node_name = "UDP_Publisher_" + std::to_string(port);
    return cfg;
}

int main() {
    std::signal(SIGINT, [](int) { g_running = false; });
    
    // Create node
    commframe::Node node(1, "UDP_Publisher");
    
    // Add all 4 UDP transports on different ports
    std::vector<uint16_t> ports = {9000, 9001, 9002, 9003};
    
    for (uint16_t port : ports) {
        commframe::UDPConfig cfg = setupUDPPublisherConfig(port);
        node.add_transport(std::make_shared<commframe::UDPTransport>(cfg));
        std::cout << "[UDP PUB] Added transport on port " << port << "\n";
    }
    
    if (node.start() != commframe::Error::OK) {
        std::cerr << "[UDP PUB] Failed to start\n";
        return 1;
    }
    
    std::cout << "[UDP PUB] Started, sending on ports 9000, 9001, 9002, 9003\n";
    
    uint32_t seq = 0;
    
    while (g_running) {
        // Create sensor data once
        SensorData data;
        data.timestamp_us = now_us();
        data.sensor_id = 42;
        data.seq = seq++;
        data.temperature = 25.0f + 3.0f * std::sin(seq * 0.05f);
        data.pressure = 1013.25f + std::cos(seq * 0.03f);
        data.humidity = 55.0f + 5.0f * std::sin(seq * 0.07f);

        for (int i = 0; i < 8; ++i) {
            data.channels[i] = static_cast<float>(i) * 0.1f + seq * 0.001f;
        }
        
        // Send the SAME data on all 4 UDP ports
        // Note: Setting transport=0 sends on ALL transports added to the node
        node.publish(Topics::SENSOR_DATA, &data, sizeof(SensorData),
                     0, commframe::Priority::NORMAL, commframe::TransportKind::UDP);
        
        std::cout << "[UDP PUB] seq=" << data.seq 
                  << " temp=" << data.temperature << "°C"
                  << " press=" << data.pressure << " hPa"
                  << " [sent to all 4 ports]\n";
        
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    
    node.stop();
    std::cout << "[UDP PUB] Stopped\n";
    return 0;
}