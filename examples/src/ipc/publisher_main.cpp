#include "commframe.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

// ── Topic ID — both sides must use the same number ───────────────
static constexpr commframe::TopicId TOPIC_SENSOR = 100;
static constexpr commframe::TopicId TOPIC_SENSOR2 = 200;

static std::atomic<bool> g_running{true};

int main()
{
    std::signal(SIGINT, [](int)
                { g_running = false; });

    // ── Step 1: configure the shared memory channel ───────────────
    commframe::MmapConfig cfg;
    cfg.shm_name = "/my_channel";   // name in /dev/shm/
    cfg.shm_size = 4 * 1024 * 1024; // 4 MB segment
    cfg.slot_count = 128;           // 128 ring-buffer slots
    cfg.is_creator = true;          // publisher OWNS the segment

    // ── Step 1: configure the shared memory channel ───────────────
    commframe::MmapConfig cfg2;
    cfg.shm_name = "/my_2channel";  // name in /dev/shm/
    cfg.shm_size = 4 * 1024 * 1024; // 4 MB segment
    cfg.slot_count = 28;            // 128 ring-buffer slots
    cfg.is_creator = true;          // publisher OWNS the segment

    // ── Step 2: create the node and attach the transport ──────────

    commframe::Node node(1, "publisher");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg2));

    // ── Step 3: start (opens SHM, spawns poll thread) ─────────────
    if (node.start() != commframe::Error::OK)
    {
        std::cerr << "[PUB] Failed to start — check /dev/shm permissions\n";
        return 1;
    }

    std::cout << "[PUB] Started on /dev/shm" << cfg.shm_name
              << " — publishing every 500 ms\n"
              << "[PUB] Ctrl-C to quit\n\n";

    // ── Step 4: publish in a loop ─────────────────────────────────
    int seq = 0;

    while (g_running)
    {
        std::string payload = "hello seq=" + std::to_string(seq++);

        commframe::Error e = node.publish(
            TOPIC_SENSOR,                  // topic
            payload,                       // data (string)
            0,                             // dst=0 → broadcast
            commframe::Priority::NORMAL,   // priority
            commframe::TransportKind::MMAP // which transport
        );

        commframe::Error e2 = node.publish(
            TOPIC_SENSOR2,                 // topic
            payload,                       // data (string)
            0,                             // dst=0 → broadcast
            commframe::Priority::NORMAL,   // priority
            commframe::TransportKind::MMAP // which transport
        );

        if (e == commframe::Error::OK)
            std::cout << "[PUB] sent: " << payload << "\n";
        else
            std::cerr << "[PUB] send error: " << commframe::error_str(e) << "\n";
        if (e2 == commframe::Error::OK)
            std::cout << "[PUB] sent2: " << payload << "\n";
        else
            std::cerr << "[PUB] send error2 : " << commframe::error_str(e2) << "\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    // ── Step 5: clean shutdown ────────────────────────────────────
    node.stop();
    std::cout << "[PUB] stopped. Total sent: " << seq << "\n";
    return 0;
}
