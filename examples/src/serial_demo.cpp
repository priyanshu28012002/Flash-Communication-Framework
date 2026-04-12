#include <commframe.hpp>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

// ─────────────────────────────────────────────
//  Serial loopback demo.
//
//  Hardware: connect /dev/ttyUSB0 TX→RX (loopback dongle), OR
//  Virtual:  socat -d -d pty,raw,echo=0 pty,raw,echo=0
//            then use the two /dev/pts/N paths.
// ─────────────────────────────────────────────

static std::atomic<bool> g_running { true };
static constexpr commframe::TopicId TOPIC_SERIAL = 30;

int main(int argc, char* argv[]) {
    std::signal(SIGINT, [](int){ g_running = false; });

    std::string device = "/dev/ttyUSB0";
    if (argc >= 2) device = argv[1];

    commframe::SerialConfig cfg;
    cfg.device    = device;
    cfg.baud      = commframe::BaudRate::BD115200;
    cfg.data_bits = commframe::DataBits::D8;
    cfg.stop_bits = commframe::StopBits::ONE;
    cfg.parity    = commframe::Parity::NONE;
    cfg.rtscts    = false;

    commframe::Node node(400, "serial_node");
    node.add_transport(std::make_shared<commframe::SerialTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "Failed to open serial port: " << device << "\n"
                  << "Hint: try  socat -d -d pty,raw,echo=0 pty,raw,echo=0\n"
                  << "      and pass one of the /dev/pts/N paths as argv[1]\n";
        return 1;
    }

    node.subscribe(TOPIC_SERIAL, [](const commframe::Message& m) {
        std::cout << "[serial] RX: " << m.payload_str() << "\n";
    });

    std::cout << "[serial] opened " << device << " @ 115200  (Ctrl-C to quit)\n";

    int seq = 0;
    while (g_running) {
        std::string data = "serial_frame_" + std::to_string(seq++);
        node.publish(TOPIC_SERIAL, data,
                     /*dst*/ 0,
                     commframe::Priority::NORMAL,
                     commframe::TransportKind::SERIAL);
        std::cout << "[serial] TX: " << data << "\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    node.stop();
    return 0;
}