// node1.cpp — pid1
// Receives inputs: x, y, z (simulated)
// Publishes: struct { x, y, z } → pid2 via shared memory channel

#include "commframe.hpp"
#include "shared1.hpp"
#include <iostream>
#include <cmath>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static constexpr uint32_t SLOT_COUNT = 3;
static constexpr size_t MESSAGE_SIZE = 4;

static std::atomic<bool> g_running{true};

// ── channel: pid1 → pid2 ─────────────────────────────────────────────────────
commframe::MmapConfig setupChannelx()
{
    commframe::MmapConfig cfg;
    cfg.shm_name = "/x_channel"; // pid2 sub connects to the same name
    cfg.slot_count = SLOT_COUNT;
    cfg.msg_size = MESSAGE_SIZE;
    cfg.is_creator = true;
    cfg.append = false;
    return cfg;
}
commframe::MmapConfig setupChannely()
{
    commframe::MmapConfig cfg;
    cfg.shm_name = "/y_channel"; // pid2 sub connects to the same name
    cfg.slot_count = SLOT_COUNT;
    cfg.msg_size = MESSAGE_SIZE;
    cfg.is_creator = true;
    cfg.append = false;
    return cfg;
}
commframe::MmapConfig setupChannelz()
{
    commframe::MmapConfig cfg;
    cfg.shm_name = "/z_channel"; // pid2 sub connects to the same name
    cfg.slot_count = SLOT_COUNT;
    cfg.msg_size = MESSAGE_SIZE;
    cfg.is_creator = true;
    cfg.append = false;
    return cfg;
}


#include <random>

int main()
{
    std::signal(SIGINT, [](int)
                { g_running = false; });

    commframe::MmapConfig Channel1 = setupChannelx();
    commframe::MmapConfig Channel2 = setupChannely();
    commframe::MmapConfig Channel3 = setupChannelz();

    commframe::Node node(1, "pid1");
    node.add_transport(std::make_shared<commframe::MmapTransport>(Channel1));
    node.add_transport(std::make_shared<commframe::MmapTransport>(Channel2));
    node.add_transport(std::make_shared<commframe::MmapTransport>(Channel3));

    if (node.start() != commframe::Error::OK)
    {
        std::cerr << "[PID1] Failed to start\n";
        return 1;
    }

    uint32_t seq = 0;

    while (g_running)
    {
        // ── Simulate incoming sensor values x, y, z ──────────────────────────
        std::mt19937 rng(std::random_device{}());
        std::normal_distribution<float> noise(0.0f, 0.1f); // mean=0, stddev=0.1

        float x_in = 1.0f * std::sin(seq * 0.05f) + noise(rng);
        float y_in = 2.0f * std::cos(seq * 0.04f) + noise(rng);
        float z_in = 0.5f * std::sin(seq * 0.03f + 1.0f) + noise(rng);

        X xdata;
        xdata.x = x_in;
        Y ydata;
        ydata.y = y_in;

        Z zdata;
        zdata.z = z_in;
        node.publish(
            Topics::X,
            &xdata,
            MESSAGE_SIZE,
            0, // broadcast
            commframe::Priority::NORMAL,
            commframe::TransportKind::MMAP);
        node.publish(
            Topics::Y,
            &ydata,
            MESSAGE_SIZE,
            0, // broadcast
            commframe::Priority::NORMAL,
            commframe::TransportKind::MMAP);
        node.publish(
            Topics::Z,
            &zdata,
            MESSAGE_SIZE,
            0, // broadcast
            commframe::Priority::NORMAL,
            commframe::TransportKind::MMAP);
        // std::cout << "[PID1] seq=" << data.seq
        //           << "  x=" << data.x << "\n";

        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    node.stop();
    std::cout << "[PID1] Stopped\n";
    return 0;
}
