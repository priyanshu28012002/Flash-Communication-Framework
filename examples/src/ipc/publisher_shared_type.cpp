
#include "commframe.hpp"
#include "shared_types.hpp"
#include <iostream>
#include <cstring>
#include <cmath>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
// ── How the ring buffer uses memory ───────────────────────────────
//
//  Each slot holds:
//    [4 bytes: used flag]
//    [4 bytes: message length]
//    [N bytes: MessageHeader + SensorData payload]
//
//  So one slot needs:
//    8 + sizeof(MessageHeader) + sizeof(SensorData)
//
//  Total SHM = control block (64 bytes) + slot_count × slot_size

#include "message.hpp"      // for sizeof(MessageHeader)
#include "shared_types.hpp" // for sizeof(SensorData)

static constexpr uint32_t SLOT_COUNT = 128;

static constexpr size_t SLOT_SIZE =
    8                                  // used(4) + len(4)
    + sizeof(commframe::MessageHeader) // 28 bytes
    + sizeof(SensorData);              // your struct

static constexpr size_t SHM_SIZE =
    64                        // MmapControlBlock
    + SLOT_COUNT * SLOT_SIZE; // all ring slots

static std::atomic<bool> g_running{true};

int main()
{
    std::signal(SIGINT, [](int)
                { g_running = false; });

    // ── MMAP config ───────────────────────────────────────────────
    commframe::MmapConfig cfg;
    cfg.shm_name = "/sensor_channel";
    cfg.slot_count = SLOT_COUNT;
    cfg.shm_size = SHM_SIZE; // ← exact, calculated, meaningful
    cfg.is_creator = true;   // publisher creates segment

    commframe::Node node(1, "publisher");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));

    if (node.start() != commframe::Error::OK)
    {
        std::cerr << "[PUB] Failed to start\n";
        return 1;
    }

    std::cout << "[PUB] Running — Ctrl-C to quit\n\n";

    uint32_t seq = 0;

    while (g_running)
    {
        // ── Fill the struct ───────────────────────────────────────
        SensorData data;
        data.timestamp_us = now_us();
        data.sensor_id = 42;
        data.seq = seq++;
        data.temperature = 25.0f + 3.0f * std::sin(seq * 0.05f);
        data.pressure = 1013.25f + std::cos(seq * 0.03f);
        data.humidity = 55.0f + 5.0f * std::sin(seq * 0.07f);

        for (int i = 0; i < 8; ++i)
            data.channels[i] = static_cast<float>(i) * 0.1f + seq * 0.001f;

        // ── Publish: struct → raw bytes ───────────────────────────
        //   node.publish() accepts (topic, raw_ptr, size_bytes, ...)
        //   Under the hood: memcpy into the mmap ring slot.
        //   No heap allocation on the hot path.
        node.publish(
            Topics::SENSOR_DATA,
            &data,              // pointer to your struct
            sizeof(SensorData), // exact byte count
            0,                  // dst 0 = broadcast
            commframe::Priority::NORMAL,
            commframe::TransportKind::MMAP);

        std::cout << "[PUB] seq=" << data.seq
                  << "  temp=" << data.temperature << " C"
                  << "  press=" << data.pressure << " hPa"
                  << "  hum=" << data.humidity << " %\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    node.stop();
    std::cout << "[PUB] stopped. total sent=" << seq << "\n";
    return 0;
}
