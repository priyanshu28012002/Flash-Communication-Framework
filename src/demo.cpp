#include "mmap_channel.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <memory>

static std::chrono::nanoseconds now_ns()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
}

static Message make(std::string topic, TopicValue value,
                    Priority prio = Priority::Normal)
{
    return Message{ .topic = std::move(topic),
                    .value = std::move(value),
                    .priority  = prio,
                    .timestamp = now_ns() };
}

static void print_message(const Message &m)
{
    std::printf("  topic=%-20s  prio=%d  seq=%-4llu  val=",
                m.topic.c_str(),
                static_cast<int>(m.priority),
                static_cast<unsigned long long>(m.seq));

    std::visit([](auto &&v) {
        using T = std::decay_t<decltype(v)>;
        if      constexpr (std::is_same_v<T, int64_t>)      std::printf("int(%lld)",  (long long)v);
        else if constexpr (std::is_same_v<T, double>)       std::printf("dbl(%.4f)",  v);
        else if constexpr (std::is_same_v<T, char>)         std::printf("char('%c')", v);
        else if constexpr (std::is_same_v<T, std::string>)  std::printf("str(\"%s\")", v.c_str());
        else if constexpr (std::is_same_v<T, IntArray17>) {
            std::printf("int[17]={ ");
            for (int i = 0; i < 17; ++i) std::printf("%lld ", (long long)v.data[i]);
            std::printf("}");
        } else if constexpr (std::is_same_v<T, DoubleArray10>) {
            std::printf("dbl[10]={ ");
            for (int i = 0; i < 10; ++i) std::printf("%.2f ", v.data[i]);
            std::printf("}");
        }
    }, m.value);
    std::printf("\n");
}

int main()
{
   
    constexpr uint64_t CAP        = 64;
    constexpr uint32_t SLOT_SIZE  = 512;  
    const std::size_t region_size =
        sizeof(MmapHeader) + CAP * (sizeof(MmapSlot) - 1 + SLOT_SIZE);

    auto region = std::make_unique<uint8_t[]>(region_size);

    MmapChannel::init(region.get(), CAP, SLOT_SIZE);

    MmapChannel channel(region.get(), /*is_writer=*/true);
    Publisher   pub(channel);


    MmapChannel sub_channel(region.get());
    Subscriber  sub(sub_channel);

    // ── Publish various typed messages ────────────────────────────────────────
    std::printf("=== Publishing messages ===\n");

    pub.publish(make("sensor/rpm",    int64_t{4200},      Priority::High));

    IntArray17 ia{};
    for (int i = 0; i < 17; ++i) ia.data[i] = i * 10;
    pub.publish(make("sensor/int_arr", ia));

    pub.publish(make("sensor/temp",   3.14159,            Priority::Normal));

    DoubleArray10 da{};
    for (int i = 0; i < 10; ++i) da.data[i] = i * 0.1;
    pub.publish(make("sensor/dbl_arr", da));

    pub.publish(make("ctrl/mode",     char{'A'},          Priority::High));

    pub.publish(make("log/event",     std::string{"motor_started"}, Priority::Low));

    std::printf("\n=== Receiving messages ===\n");
    Message msg;
    int received = 0;
    while (sub.receive(msg))
    {
        print_message(msg);
        ++received;
    }
    std::printf("\nTotal received: %d\n", received);

    // ── CRC corruption test ───────────────────────────────────────────────────
    std::printf("\n=== CRC corruption test ===\n");

    pub.publish(make("crc/test", int64_t{9999}));

    // Manually corrupt one byte in the shared region's latest slot
    const uint64_t corrupt_seq = channel.last_read_seq();  // not exposed; use write_seq trick
    // Flip a byte in the raw region past the header to simulate corruption
    const std::size_t stride = sizeof(MmapSlot) - 1 + SLOT_SIZE;
    uint8_t *raw_slot = region.get() + sizeof(MmapHeader) + 6 * stride; // slot index 6
    raw_slot[30] ^= 0xFF; // corrupt a data byte

    MmapChannel crc_sub(region.get());
    // Fast-forward to the slot we just corrupted
    // (hack: read past the first 6 messages)
    for (int i = 0; i < 6; ++i) {
        Message tmp;
        crc_sub.read(tmp);
    }
    Message crc_msg;
    bool ok = crc_sub.read(crc_msg);
    std::printf("  Read after corruption: %s (expected: FAIL)\n",
                ok ? "OK — CRC not detected!" : "FAIL (CRC mismatch detected ✓)");

    return 0;
}