// subscriber_main.cpp
#include "commframe.hpp"
#include "shared_types.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running{true};
static constexpr uint32_t SLOT_COUNT = 3;
static constexpr size_t MESSAGE_SIZE = sizeof(SensorData); 

// Callback for sensor data
void on_sensor_data(const commframe::Message& msg) {
    if (msg.payload.size() != sizeof(SensorData)) {
        std::cerr << "[SUB] Size mismatch! got=" << msg.payload.size() 
                  << " expected=" << sizeof(SensorData) << "\n";
        return;
    }
    
    SensorData data;
    std::memcpy(&data, msg.payload.data(), sizeof(SensorData));
    
    uint64_t latency_us = now_us() - data.timestamp_us;
    
    std::cout << "[SUB] seq=" << data.seq 
              << " temp=" << data.temperature << "°C"
              << " press=" << data.pressure << " hPa"
              << " latency=" << latency_us << "us\n";
}

// Setup communication channel for subscriber
commframe::MmapConfig setupSubscriberChannel() {
    commframe::MmapConfig cfg;
    cfg.shm_name = "/sensor_channel";
    cfg.slot_count = SLOT_COUNT;
    cfg.msg_size = MESSAGE_SIZE;
    cfg.is_creator = false;
    cfg.append = false;
    cfg.reconnect_retry_ms = 1000;
    return cfg;
}


int main() {
    std::signal(SIGINT, [](int) { g_running = false; });
    
    // Setup configuration
    commframe::MmapConfig cfg = setupSubscriberChannel();
    // commframe::MmapConfig cfg2 = setupPublisherChannel();

    
    // Create node
    commframe::Node node(2,"subscriber" );
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));
    // node.add_transport(std::make_shared<commframe::MmapTransport>(cfg2));


    if (node.start() != commframe::Error::OK) {
        std::cerr << "[SUB] Failed to start — is the publisher running?\n";
        return 1;
    }
    node.subscribe(Topics::SENSOR_DATA, on_sensor_data);
    
    // std::cout << "[SUB] Listening on topic " << Topics::SENSOR_DATA 
    //           << " — Ctrl-C to quit\n\n";
    
    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    node.stop();
    std::cout << "[SUB] Stopped\n";
    
    return 0;
}