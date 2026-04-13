#include <commframe.hpp>
#include <iostream>
#include <thread>
#include <chrono>

// ─────────────────────────────────────────────
//  Run this FIRST (it creates the shared segment)
//  Then run example_mmap_reader in another terminal
// ─────────────────────────────────────────────

static constexpr commframe::TopicId TOPIC_HELLO = 1;

int main() {
    commframe::MmapConfig cfg;
    cfg.shm_name   = "/commframe_demo";
    cfg.shm_size   = 2 * 1024 * 1024;
    cfg.slot_count = 128;
    cfg.is_creator = true;   // <── this process owns the segment

    commframe::Node node(1, "writer");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "Failed to start node\n";
        return 1;
    }

    std::cout << "[writer] started, publishing every 500 ms …\n";

    for (int i = 0; i < 20; ++i) {
        std::string text = "hello #" + std::to_string(i);
        node.publish(TOPIC_HELLO, text,
                     /*dst*/ 0,
                     commframe::Priority::NORMAL,
                     commframe::TransportKind::MMAP);
        std::cout << "[writer] sent: " << text << "\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    node.stop();
    return 0;
}
