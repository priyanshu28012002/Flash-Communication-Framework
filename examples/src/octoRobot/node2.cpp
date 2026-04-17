#include "commframe.hpp"
#include "shared1.hpp" // XYZData   — incoming from pid1
#include "shared2.hpp" // XYZABData — outgoing to   pid3
#include <iostream>
#include <cmath>
#include <cstring>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>
#include <mutex>

static constexpr uint32_t SLOT_COUNT_IN = 3;
static std::atomic<bool> g_running{true};
static constexpr size_t MESSAGE_SIZE = 4;
static constexpr size_t MESSAGE_SIZE_XYZ = sizeof(XYZData);
float g_x,g_y,g_z;

// Latest xyz received from pid1 (protected by mutex)
static XYZData g_latest_xyz{};
static std::mutex g_xyz_mutex;
static std::atomic<bool> g_xyz_ready{false};

// ── channel: pid1 → pid2 (subscriber side) ───────────────────────────────────
commframe::MmapConfig setupInChannelx()
{
    commframe::MmapConfig cfg;
    cfg.shm_name = "/x_channel";
    cfg.slot_count = SLOT_COUNT_IN;
    cfg.msg_size = MESSAGE_SIZE;
    cfg.is_creator = false;
    cfg.append = false;
    cfg.reconnect_retry_ms = 1000;
    return cfg;
}

// ── channel: pid1 → pid2 (subscriber side) ───────────────────────────────────
commframe::MmapConfig setupInChannely()
{
    commframe::MmapConfig cfg;
    cfg.shm_name = "/y_channel";
    cfg.slot_count = SLOT_COUNT_IN;
    cfg.msg_size = MESSAGE_SIZE;
    cfg.is_creator = false;
    cfg.append = false;
    cfg.reconnect_retry_ms = 1000;
    return cfg;
}
// ── channel: pid1 → pid2 (subscriber side) ───────────────────────────────────
commframe::MmapConfig setupInChannelz()
{
    commframe::MmapConfig cfg;
    cfg.shm_name = "/z_channel";
    cfg.slot_count = SLOT_COUNT_IN;
    cfg.msg_size = MESSAGE_SIZE;
    cfg.is_creator = false;
    cfg.append = false;
    cfg.reconnect_retry_ms = 1000;
    return cfg;
}

// ── channel: pid2 → pid1 ─────────────────────────────────────────────────────

commframe::MmapConfig setupChannelxyz()
{
    commframe::MmapConfig cfg;
    cfg.shm_name = "/xyz_channel"; // pid2 sub connects to the same name
    cfg.slot_count = SLOT_COUNT_IN;
    cfg.msg_size = MESSAGE_SIZE_XYZ;
    cfg.is_creator = true;
    cfg.append = false;
    return cfg;
}

void on_x_data(const commframe::Message &msg)
{
    if (msg.payload.size() != MESSAGE_SIZE)
    {
        std::cerr << "[SUB] Size mismatch! got=" << msg.payload.size()
                  << " expected=" << sizeof(X) << "\n";
        return;
    }

    X data;
    std::memcpy(&data, msg.payload.data(), sizeof(X));
    g_x = data.x;
    std::cout << "[SUB] seq=" << data.x << std::endl;
}

void on_y_data(const commframe::Message &msg)
{
    if (msg.payload.size() != MESSAGE_SIZE)
    {
        std::cerr << "[SUB] Size mismatch! got=" << msg.payload.size()
                  << " expected=" << sizeof(Y) << "\n";
        return;
    }

    Y data;

    std::memcpy(&data, msg.payload.data(), sizeof(Y));
            g_y = data.y;

    std::cout << "[SUB] seq=" << data.y << std::endl;
}

void on_z_data(const commframe::Message &msg)
{
    if (msg.payload.size() != MESSAGE_SIZE)
    {
        std::cerr << "[SUB] Size mismatch! got=" << msg.payload.size()
                  << " expected=" << sizeof(Z) << "\n";
        return;
    }
    Z data;

    std::memcpy(&data, msg.payload.data(), sizeof(Z));
            g_z = data.z;

    std::cout << "[SUB] seq=" << data.z << std::endl;
}

int main()
{
    std::signal(SIGINT, [](int)
                { g_running = false; });

    commframe::MmapConfig cfgInx = setupInChannelx();
    commframe::MmapConfig cfgIny = setupInChannely();
    commframe::MmapConfig cfgInz = setupInChannelz();
    commframe::MmapConfig Channel4 = setupChannelxyz();

    // commframe::MmapConfig cfgOut = setupOutChannel();

    // Node needs to start with one primary config; we add both transports
    commframe::Node node(2, "pid2");
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfgInx));
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfgIny));
    node.add_transport(std::make_shared<commframe::MmapTransport>(cfgInz));
    node.add_transport(std::make_shared<commframe::MmapTransport>(Channel4));

    // Start with the subscriber-side config first (is_creator=false)
    if (node.start() != commframe::Error::OK)
    {
        std::cerr << "[PID2] Failed to start — is pid1 running?\n";
        return 1;
    }

    // Subscribe to xyz data from pid1
    node.subscribe(Topics::X, on_x_data);
    node.subscribe(Topics::Y, on_y_data);
    node.subscribe(Topics::Z, on_z_data);

    uint32_t seq = 0;

    while (g_running)
    {

        XYZData data;
        data.x = g_x;
        data.y = g_y;
        data.z = g_z;


        node.publish(
            Topics::XYZ_DATA,
            &data,
            MESSAGE_SIZE_XYZ,
            0, // broadcast
            commframe::Priority::NORMAL,
            commframe::TransportKind::MMAP);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    node.stop();
    std::cout << "[PID2] Stopped\n";
    return 0;
}
