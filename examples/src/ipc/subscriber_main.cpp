#include "commframe.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

// ── Must be the same topic number as publisher ────────────────────
static constexpr commframe::TopicId TOPIC_SENSOR = 100;


static std::atomic<bool> g_running { true };

int main()
{
    std::signal(SIGINT, [](int){ g_running = false; });

    // ── Step 1: same config as publisher ─────────────────────────
    //   shm_name, shm_size, slot_count MUST match exactly
    //   is_creator = false  → attach to existing segment
    commframe::MmapConfig cfg;
    cfg.shm_name   = "/my_channel";    // same name
    cfg.shm_size   = 4 * 1024 * 1024; // same size
    cfg.slot_count = 128;              // same slot count
    cfg.is_creator = false;            // subscriber ATTACHES

    // ── Step 2: create node and attach transport ──────────────────
    commframe::Node node(2, "subscriber");
    node.add_transport(
        std::make_shared<commframe::MmapTransport>(cfg)
    );

    // ── Step 3: start ─────────────────────────────────────────────
    if (node.start() != commframe::Error::OK) {
        std::cerr << "[SUB] Failed to start\n"
                  << "[SUB] Is the publisher running?\n";
        return 1;
    }

    // ── Step 4: subscribe to the topic ───────────────────────────
    //   This callback fires on the broker's poll thread
    //   every time a matching message arrives
    node.subscribe(TOPIC_SENSOR,
        [](const commframe::Message& msg)
        {
            std::cout << "[SUB] received"
                      << " | topic="   << msg.header.topic
                      << " | src="     << msg.header.src_node
                      << " | data=\""  << msg.payload_str() << "\"\n";
        }
    );

    std::cout << "[SUB] Listening on topic " << TOPIC_SENSOR
              << " — Ctrl-C to quit\n\n";

    // ── Step 5: keep alive — callback fires in the background ─────
    while (g_running)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // ── Step 6: clean shutdown ────────────────────────────────────
    node.stop();
    std::cout << "[SUB] stopped\n";
    return 0;
}