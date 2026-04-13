#include <commframe.hpp>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running { true };

static constexpr commframe::TopicId TOPIC_HELLO = 1;

int main() {
    std::signal(SIGINT, [](int){ g_running = false; });

    commframe::MmapConfig cfg;
    cfg.shm_name   = "/commframe_demo";
    cfg.shm_size   = 2 * 1024 * 1024;
    cfg.slot_count = 128;
    cfg.is_creator = false;   

    commframe::Node node(2, "reader");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "Failed to start node (is the writer running?)\n";
        return 1;
    }

    node.subscribe(TOPIC_HELLO, [](const commframe::Message& m) {
        std::cout << "[reader] received topic=" << m.header.topic
                  << " from node=" << m.header.src_node
                  << " : " << m.payload_str() << "\n";
    });

    std::cout << "[reader] listening … (Ctrl-C to quit)\n";
    while (g_running)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    node.stop();
    return 0;
}
