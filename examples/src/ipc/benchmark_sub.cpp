#include "commframe.hpp"
#include "shared_types.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <iomanip>
#include <fstream>
#include <vector>
#include <algorithm>
#include <numeric>

static std::atomic<bool> g_running{true};
static std::atomic<uint64_t> received_count{0};
static std::vector<double> latencies;
static std::chrono::steady_clock::time_point start_time;
static std::mutex latency_mutex;

// Setup communication channel for subscriber
commframe::MmapConfig setupSubscriberChannel() {
    commframe::MmapConfig cfg;
    cfg.shm_name = "/benchmark_channel";
    cfg.slot_count = 1024;
    cfg.msg_size = 102400;  // Max size
    cfg.is_creator = false;
    cfg.append = false;
    cfg.node_id = 2;
    cfg.node_name = "benchmark_sub";
    return cfg;
}

void on_benchmark_data(const commframe::Message& msg) {
    auto now = std::chrono::steady_clock::now();
    received_count++;
    
    // Calculate latency if timestamp is present
    if (msg.payload.size() >= sizeof(uint64_t)) {
        uint64_t timestamp;
        std::memcpy(&timestamp, msg.payload.data(), sizeof(uint64_t));
        auto msg_time = std::chrono::steady_clock::time_point(
            std::chrono::microseconds(timestamp));
        double latency_us = std::chrono::duration_cast<std::chrono::microseconds>(
            now - msg_time).count();
        
        std::lock_guard<std::mutex> lock(latency_mutex);
        latencies.push_back(latency_us);
    }
    
    // Print progress every 10000 messages
    if (received_count % 10000 == 0) {
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
            now - start_time).count();
        double freq = received_count / (elapsed > 0 ? elapsed : 1);
        std::cout << "[SUB] Received: " << received_count 
                  << " msgs, Freq: " << std::fixed << std::setprecision(0) 
                  << freq << " Hz\r" << std::flush;
    }
}

int main() {
    std::signal(SIGINT, [](int) { 
        g_running = false; 
    });
    
    commframe::MmapConfig cfg = setupSubscriberChannel();
    commframe::Node node(2, "benchmark_sub");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "[SUB] Failed to start — is the publisher running?\n";
        return 1;
    }
    
    node.subscribe(999, on_benchmark_data);
    start_time = std::chrono::steady_clock::now();
    
    std::cout << "[SUB] Benchmark subscriber started. Waiting for data...\n";
    
    // Monitor for 60 seconds or until publisher stops
    for (int i = 0; i < 60 && g_running; i++) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        
        if (received_count > 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - start_time).count();
            if (elapsed > 0 && received_count == received_count) {  // No new messages for 5 seconds
                if (elapsed > 5) break;
            }
        }
    }
    
    g_running = false;
    node.stop();
    
    // Print final results
    auto end_time = std::chrono::steady_clock::now();
    double duration = std::chrono::duration_cast<std::chrono::microseconds>(
        end_time - start_time).count() / 1000000.0;
    
    std::cout << "\n\n" << std::string(60, '=') << std::endl;
    std::cout << "BENCHMARK RESULTS" << std::endl;
    std::cout << std::string(60, '=') << std::endl;
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Total Messages:     " << received_count << std::endl;
    std::cout << "Duration:           " << duration << " seconds" << std::endl;
    std::cout << "Average Frequency:  " << (received_count / duration) << " Hz" << std::endl;
    
    if (!latencies.empty()) {
        std::sort(latencies.begin(), latencies.end());
        double avg_latency = std::accumulate(latencies.begin(), latencies.end(), 0.0) / latencies.size();
        double min_latency = latencies.front();
        double max_latency = latencies.back();
        double p95_latency = latencies[static_cast<size_t>(latencies.size() * 0.95)];
        double p99_latency = latencies[static_cast<size_t>(latencies.size() * 0.99)];
        
        std::cout << "\nLatency Statistics (μs):" << std::endl;
        std::cout << "  Average:    " << avg_latency << " μs" << std::endl;
        std::cout << "  Min:        " << min_latency << " μs" << std::endl;
        std::cout << "  Max:        " << max_latency << " μs" << std::endl;
        std::cout << "  95th %ile:  " << p95_latency << " μs" << std::endl;
        std::cout << "  99th %ile:  " << p99_latency << " μs" << std::endl;
    }
    
    std::cout << std::string(60, '=') << std::endl;
    
    return 0;
}