#include "UdpChannel.hpp"
#include <iostream>
#include <cmath>
#include <thread>
#include <chrono>
#include <atomic>
#include <csignal>

static std::atomic<bool> g_running { true };

int main()
{
    std::signal(SIGINT, [](int){ g_running = false; });

    UdpChannel ch(1, "udp_sender");

    try {
        ch.start();
    } catch (const std::exception& e) {
        std::cerr << "[SENDER] " << e.what() << "\n";
        return 1;
    }

    std::cout << "[SENDER] Broadcasting every 500 ms — Ctrl-C to quit\n\n";

    uint32_t seq = 0;

    while (g_running)
    {
        // ── Fill the struct ───────────────────────────────────────
        SensorData data;
        data.timestamp_us = now_us();
        data.sensor_id    = 1;
        data.seq          = seq++;
        data.temperature  = 25.0f + 3.0f * std::sin(seq * 0.05f);
        data.pressure     = 1013.25f + std::cos(seq * 0.03f);
        data.humidity     = 55.0f + 5.0f * std::sin(seq * 0.07f);

        for (int i = 0; i < 8; ++i)
            data.channels[i] = static_cast<float>(i) * 0.1f;

        // ── Send ──────────────────────────────────────────────────
        commframe::Error e = ch.send(data);

        if (e == commframe::Error::OK)
            std::cout << "[SENDER] seq=" << data.seq
                      << "  temp="       << data.temperature << " C"
                      << "  press="      << data.pressure    << " hPa\n";
        else
            std::cerr << "[SENDER] error: "
                      << commframe::error_str(e) << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    ch.stop();
    std::cout << "[SENDER] stopped. total sent=" << seq << "\n";
    return 0;
}
