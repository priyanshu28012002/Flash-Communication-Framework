// subscriber_main.cpp

#include "commframe.hpp"
#include "message.hpp"
#include "shared_types.hpp"
#include <iostream>
#include <cstring>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running { true };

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


void on_sensor_data(const commframe::Message& msg)
{
    // ── Safety check ──────────────────────────────────────────────
    if (msg.payload.size() != sizeof(SensorData)) {
        std::cerr << "[SUB] size mismatch!"
                  << " got="      << msg.payload.size()
                  << " expected=" << sizeof(SensorData) << "\n";
        return;
    }

    // ── Copy bytes back into the struct ───────────────────────────
    SensorData data;
    std::memcpy(&data, msg.payload.data(), sizeof(SensorData));

    // ── Latency ───────────────────────────────────────────────────
    uint64_t latency_us = now_us() - data.timestamp_us;

    // ── Print ─────────────────────────────────────────────────────
    // std::cout << "[SUB] seq="     << data.seq
    //           << "  sensor="      << data.sensor_id
    //           << "  temp="        << data.temperature  << " C"
    //           << "  press="       << data.pressure     << " hPa"
    //           << "  hum="         << data.humidity     << " %"
    //           << "  latency="     << latency_us        << " us"
    //           << "  ch[0]="       << data.channels[0]
    //           << "\n";
}

// ─────────────────────────────────────────────────────────────────
int main()
{
    std::signal(SIGINT, [](int){ g_running = false; });

    // ── Config — must match publisher exactly ─────────────────────
    commframe::MmapConfig cfg;
    cfg.shm_name   = "/sensor_channel";
    cfg.shm_size   = SHM_SIZE;
    cfg.slot_count = SLOT_COUNT;
    cfg.is_creator = false;

    commframe::Node node(2, "subscriber");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfg));

    if (node.start() != commframe::Error::OK) {
        std::cerr << "[SUB] Failed to start — is the publisher running?\n";
        return 1;
    }

    // ── Pass the function pointer directly — no lambda ────────────
    node.subscribe(Topics::SENSOR_DATA, on_sensor_data);

    std::cout << "[SUB] Listening on topic "
              << Topics::SENSOR_DATA << " — Ctrl-C to quit\n\n";

    while (g_running)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

    node.stop();
    std::cout << "[SUB] stopped\n";
    return 0;
}