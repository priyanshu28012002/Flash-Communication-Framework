#include <commframe.hpp>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

// ─────────────────────────────────────────────
//  Each instance is BOTH sender and receiver.
//  Run on multiple machines on the same subnet.
//  They will discover each other via broadcast.
// ─────────────────────────────────────────────

static std::atomic<bool> g_running { true };
static constexpr commframe::TopicId TOPIC_ANNOUNCE = 20;

int main(int argc, char* argv[]) {
    std::signal(SIGINT, [](int){ g_running = false; });

    commframe::NodeId my_id = 300;
    std::string my_name = "node_bcast";
    if (argc >= 2) my_id   = static_cast<commframe::NodeId>(std::stoul(argv[1]));
    if (argc >= 3) my_name = argv[2];

    commframe::UdpConfig cfg;
    cfg.bind_addr    = "0.0.0.0";
    cfg.bind_port    = 9200;
    cfg.target_addr  = "255.255.255.255";
    cfg.target_port  = 9200;
    cfg.enable_bcast = true;

    commframe::Node node(my_id, my_name);
    node.add_transport(std::make_shared<commframe::UdpTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "[" << my_name << "] Failed to start UDP transport\n";
        return 1;
    }

    // Listen for announcements from peers
    node.subscribe(TOPIC_ANNOUNCE, [&](const commframe::Message& m) {
        if (m.header.src_node == my_id) return; // ignore own messages
        std::cout << "[" << my_name << "] SEEN peer node="
                  << m.header.src_node
                  << " says: " << m.payload_str() << "\n";
    });

    std::cout << "[" << my_name << "] Broadcasting every 2s … (Ctrl-C to quit)\n";

    int seq = 0;
    while (g_running) {
        std::string ann = my_name + " alive seq=" + std::to_string(seq++);
        node.publish(TOPIC_ANNOUNCE, ann,
                     /*dst*/ 0,
                     commframe::Priority::LOW,
                     commframe::TransportKind::UDP);
        std::cout << "[" << my_name << "] broadcast: " << ann << "\n";
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }

    node.stop();
    return 0;
}
