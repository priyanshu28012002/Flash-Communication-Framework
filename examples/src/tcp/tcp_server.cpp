#include <commframe.hpp>
#include <iostream>
#include <atomic>
#include <csignal>
#include <thread>
#include <chrono>

static std::atomic<bool> g_running { true };

static constexpr commframe::TopicId TOPIC_CMD  = 10;
static constexpr commframe::TopicId TOPIC_DATA = 11;

int main() {
    std::signal(SIGINT, [](int){ g_running = false; });

    commframe::TcpConfig cfg;
    cfg.host      = "0.0.0.0";
    cfg.port      = 9100;
    cfg.is_server = true;
    cfg.nodelay   = true;

    commframe::Node node(100, "tcp_server");
    node.add_transport(std::make_shared<commframe::TcpTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "Failed to start TCP server on port " << cfg.port << "\n";
        return 1;
    }

    // Echo back any CMD messages as DATA
    node.subscribe(TOPIC_CMD, [&](const commframe::Message& m) {
        std::cout << "[server] CMD from node " << m.header.src_node
                  << ": " << m.payload_str() << "\n";

        // Echo reply
        std::string reply = "ACK: " + m.payload_str();
        node.publish(TOPIC_DATA, reply,
                     m.header.src_node,
                     commframe::Priority::HIGH,
                     commframe::TransportKind::TCP);
    });

    std::cout << "[server] TCP server listening on port " << cfg.port
              << " … (Ctrl-C to quit)\n";

    while (g_running)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

    node.stop();
    return 0;
}
