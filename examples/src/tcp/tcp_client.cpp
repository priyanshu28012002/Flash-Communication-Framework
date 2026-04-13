#include <commframe.hpp>
#include <Types/joy.hpp>
#include <iostream>
#include <thread>
#include <chrono>

static constexpr commframe::TopicId TOPIC_CMD  = 10;
static constexpr commframe::TopicId TOPIC_DATA = 11;

int main() {
    commframe::TcpConfig cfg;
    cfg.host      = "127.0.0.1";
    cfg.port      = 9100;
    cfg.is_server = false;
    cfg.nodelay   = true;
    cfg.opts.connect_timeout = std::chrono::milliseconds(3000);

    commframe::Node node(200, "tcp_client");
    node.add_transport(std::make_shared<commframe::TcpTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "[client] Could not connect to server\n";
        return 1;
    }

    node.subscribe(TOPIC_DATA, [](const commframe::Message& m) {
        std::cout << "[client] DATA reply: " << m.payload_str() << "\n";
    });

    for (int i = 0; i < 10; ++i) {
        std::string cmd = "command_" + std::to_string(i);
        node.publish(TOPIC_CMD, cmd,
                     /*dst*/ 100,
                     commframe::Priority::NORMAL,
                     commframe::TransportKind::TCP);
        std::cout << "[client] sent CMD: " << cmd << "\n";
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    node.stop();
    return 0;
}
