#include <commframe.hpp>
#include <iostream>
#include <thread>
#include <chrono>
#include <cstring>
#include "ndtData.hpp"
#include <cmath>  




/*
Produce the Random NDT Data
*/

static constexpr commframe::TopicId TOPIC_NDT_DATA = 1;

// Serialization helper
std::vector<uint8_t> serialize_ndt_data(const NDTData& data) {
    std::vector<uint8_t> buffer(sizeof(NDTData));
    std::memcpy(buffer.data(), &data, sizeof(NDTData));
    return buffer;
}

int main() {
    commframe::MmapConfig mmapcfg


    mmapcfg.shm_name   = "/commframe_ndt";
    mmapcfg.shm_size   = 10 * 1024 * 1024;  // 10MB for larger data
    mmapcfg.slot_count = 128;
    mmapcfg.is_creator = true;   // Writer creates the segment

    commframe::Node node(1, "ndt_writer");

    node.add_transport(std::make_shared<commframe::MmapTransport>(mmapcfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "Failed to start node\n";
        return 1;
    }

    std::cout << "[NDT Writer] started, publishing NDT data every 1 second…\n";

    for (int i = 0; i < 50; ++i) {
        NDTData data;
        
        // Fill with sample data
        data.timestamp = std::chrono::steady_clock::now();
        data.Gain = {1.0, 2.0};
        data.Gates[0] = {0.0, 0.5, 100.0};
        data.Gates[1] = {101.0, 0.5, 200.0};
        
        // Fill A-scan with some pattern
        for (size_t j = 0; j < data.ascan.size(); ++j) {
            data.ascan[j] = std::sin(j * 0.01) * std::exp(-j * 0.001);
        }
        
        // Serialize and send
        auto buffer = serialize_ndt_data(data);
        node.publish(TOPIC_NDT_DATA, 
                     reinterpret_cast<const char*>(buffer.data()), 
                     buffer.size(),
                     0,  // dst (0 = broadcast)
                     commframe::Priority::NORMAL,
                     commframe::TransportKind::MMAP);
        
        std::cout << "[NDT Writer] sent NDT data, timestamp: " 
                  << std::chrono::duration_cast<std::chrono::milliseconds>(
                         data.timestamp.time_since_epoch()).count() 
                  << " ms\n";
        
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }

    node.stop();
    return 0;
}