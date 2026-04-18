#include "commframe.hpp"
#include "shared_types.hpp"
#include <iostream>
#include <cstring>
#include <cmath>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <iomanip>
#include <vector>

static std::atomic<bool> g_running{true};
static std::atomic<uint64_t> message_count{0};
static std::chrono::steady_clock::time_point start_time;

commframe::MmapConfig setupPublisherChannel(size_t custom_size = 0) {
    commframe::MmapConfig cfg;
    cfg.shm_name = "/benchmark_channel";
    cfg.slot_count = 1024;
    cfg.msg_size = (custom_size > 0) ? custom_size : sizeof(SensorData);
    cfg.is_creator = true;
    cfg.append = true;
    cfg.node_id = 1;
    cfg.node_name = "benchmark_pub";
    return cfg;
}

void run_benchmark(size_t data_size, uint64_t total_messages, uint32_t delay_us = 0) {
    commframe::MmapConfig cfg = setupPublisherChannel(data_size);
    
    commframe::Node node(1, "benchmark_pub");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "[PUB] Failed to start\n";
        return;
    }

    // Prepare test data
    std::vector<uint8_t> test_data(data_size);
    for (size_t i = 0; i < data_size; i++) {
        test_data[i] = static_cast<uint8_t>(i % 256);
    }

    // Warm-up (100 messages)
    for (int i = 0; i < 100; i++) {
        node.publish(999, test_data.data(), test_data.size(), 0, 
                    commframe::Priority::HIGH, commframe::TransportKind::MMAP);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Start benchmark
    start_time = std::chrono::steady_clock::now();
    message_count = 0;

    for (uint64_t i = 0; i < total_messages && g_running; i++) {
        node.publish(999, test_data.data(), test_data.size(), 0,
                    commframe::Priority::HIGH, commframe::TransportKind::MMAP);
        message_count++;
        
        if (delay_us > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(delay_us));
        }
    }

    node.stop();
}

int main(int argc, char* argv[]) {
    std::signal(SIGINT, [](int) { g_running = false; });

    size_t data_size = sizeof(SensorData);
    uint64_t total_messages = 10000000;
    uint32_t delay_us = 0;

    // Parse command line arguments
    if (argc > 1) data_size = std::stoul(argv[1]);
    if (argc > 2) total_messages = std::stoull(argv[2]);
    if (argc > 3) delay_us = std::stoul(argv[3]);

    std::cout << "\n" << std::string(60, '=') << std::endl;
    std::cout << "BENCHMARK CONFIGURATION" << std::endl;
    std::cout << std::string(60, '=') << std::endl;
    std::cout << "Data Size: " << data_size << " bytes" << std::endl;
    std::cout << "Total Messages: " << total_messages << std::endl;
    std::cout << "Delay: " << delay_us << " μs" << std::endl;
    std::cout << std::string(60, '=') << std::endl;

    run_benchmark(data_size, total_messages, delay_us);

    return 0;
}