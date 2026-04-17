

#include "commframe.hpp"
#include "shared1.hpp"
#include <iostream>
#include <cstring>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static constexpr uint32_t SLOT_COUNT  = 3;
static constexpr size_t MESSAGE_SIZE_XYZ = sizeof(XYZData);

static std::atomic<bool> g_running{true};

commframe::MmapConfig setupInChannelxyz()
{
    commframe::MmapConfig cfg;
    cfg.shm_name = "/xyz_channel";
    cfg.slot_count = SLOT_COUNT;
    cfg.msg_size = MESSAGE_SIZE_XYZ;
    cfg.is_creator = false;
    cfg.append = false;
    cfg.reconnect_retry_ms = 1000;
    return cfg;
}
// ── Callback: fired for every XYZABData message from pid2 ────────────────────
void on_xyz_data(const commframe::Message& msg) {
    if (msg.payload.size() != MESSAGE_SIZE_XYZ) {
        std::cerr << "[PID3] Size mismatch! got=" << msg.payload.size()
                  << " expected=" << MESSAGE_SIZE_XYZ << "\n";
        return;
    }

    XYZData data;
    std::memcpy(&data, msg.payload.data(), sizeof(XYZData));
    std::cout << "[PID3]"
              << "  x="       << data.x
              << "  y="       << data.y
              << "  z="       << data.z<< "us\n";
}

int main() {
    std::signal(SIGINT, [](int) { g_running = false; });

    commframe::MmapConfig cfg = setupInChannelxyz();

    commframe::Node node(3, "pid3");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "[PID3] Failed to start — is pid2 running?\n";
        return 1;
    }

    node.subscribe(Topics::XYZ_DATA, on_xyz_data);

    std::cout << "[PID3] Listening for XYZAB data — Ctrl-C to quit\n\n";

    while (g_running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    node.stop();
    std::cout << "[PID3] Stopped\n";
    return 0;
}
