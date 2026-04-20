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

commframe::UDPConfig setupUDPSubscriberConfig(uint16_t port) {
    commframe::UDPConfig cfg;
    cfg.port = port;
    cfg.is_creator = false;          
    cfg.multicast_group = "127.0.0.1"; 
    cfg.multicast_group = "";
    cfg.bind_address = "0.0.0.0";
    cfg.buffer_size = 65536;
    cfg.reconnect_retry_ms = 1000;
    cfg.node_id = 1;
    cfg.node_name = "UDP_Publisher_" + std::to_string(port);
    return cfg;
}

int main() {
    std::signal(SIGINT, [](int) { g_running = false; });
    commframe::Node node(2, "UDP_Subscriber");
    std::vector<uint16_t> ports = {9000, 9001, 9002, 9003};

    for (uint16_t port : ports) {
        commframe::UDPConfig cfg = setupUDPSubscriberConfig(port);
        node.add_transport(std::make_shared<commframe::UDPTransport>(cfg));
        std::cout << "[UDP PUB] Added transport on port " << port << "\n";
    }

    if (node.start() != commframe::Error::OK) {
        std::cerr << "[UDP SUB] Failed to start\n";
        return 1;
    }
    
    node.subscribe(Topics::SENSOR_DATA, on_udp_sensor_data);
    std::cout << " — Ctrl-C to quit\n\n";
    
    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    node.stop();
    std::cout << "[UDP SUB] Stopped\n";
    return 0;
}