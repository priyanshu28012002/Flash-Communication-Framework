#include "mmap_channel.hpp"

#include <cassert>
#include <chrono>
#include <cstring>

// ─── init ─────────────────────────────────────────────────────────────────────
void MmapChannel::init(void *region, uint64_t capacity, uint32_t slot_size)
{
    auto *h = reinterpret_cast<MmapHeader *>(region);
    h->magic     = MMAP_MAGIC;
    h->capacity  = capacity;
    h->slot_size = slot_size;
    h->_pad      = 0;
    h->write_seq.store(0, std::memory_order_relaxed);

    // Zero all slots
    const std::size_t stride = sizeof(MmapSlot) - 1 + slot_size;
    auto *base = reinterpret_cast<uint8_t *>(h) + sizeof(MmapHeader);
    std::memset(base, 0, capacity * stride);
}

// ─── constructor ──────────────────────────────────────────────────────────────
MmapChannel::MmapChannel(void *mapped_region, bool /*is_writer*/)
    : header_(reinterpret_cast<MmapHeader *>(mapped_region))
{
    assert(header_->magic == MMAP_MAGIC && "Bad magic – region not initialised");
}

// ─── slot_at ──────────────────────────────────────────────────────────────────
MmapSlot *MmapChannel::slot_at(uint64_t idx) noexcept
{
    const std::size_t stride = sizeof(MmapSlot) - 1 + header_->slot_size;
    auto *base = reinterpret_cast<uint8_t *>(header_) + sizeof(MmapHeader);
    return reinterpret_cast<MmapSlot *>(base + (idx % header_->capacity) * stride);
}

// ─── CRC helper ───────────────────────────────────────────────────────────────
// CRC covers every byte of the slot *except* the crc field.
// We compute it in two parts: before crc and after crc in the struct.
uint16_t MmapChannel::compute_slot_crc(const MmapSlot *slot) const noexcept
{
    // Layout (pack(1)):
    //  [0..7]   seq          8 bytes
    //  [8..15]  timestamp_ns 8 bytes
    //  [16..17] topic_len    2 bytes
    //  [18..21] payload_len  4 bytes
    //  [22]     value_type   1 byte
    //  [23]     priority     1 byte
    //  [24..25] crc          2 bytes  ← skip
    //  [26..]   data[]
    constexpr std::size_t CRC_OFFSET   = offsetof(MmapSlot, crc);   // 24
    constexpr std::size_t DATA_OFFSET  = offsetof(MmapSlot, data);  // 26
    // Actually with pack(1): seq(8)+timestamp(8)+topic_len(2)+payload_len(4)+value_type(1)+priority(1)=24, crc at 24
    // data at 26.

    const uint8_t *base = reinterpret_cast<const uint8_t *>(slot);

    // Part 1: bytes before crc field
    uint16_t crc = crc16::compute(base, CRC_OFFSET);

    // Part 2: data bytes (topic + payload)
    const uint32_t data_len = slot->topic_len + slot->payload_len;
    const uint32_t avail    = header_->slot_size;
    const uint32_t covered  = std::min(data_len, avail);

    // Feed the two bytes that crc occupies as zeroes (they are excluded)
    uint8_t zeros[2] = {0, 0};
    // Manually continue crc over zero placeholder for the crc field itself
    // so the offset arithmetic stays simple: just resume from DATA_OFFSET
    crc = crc16::compute(reinterpret_cast<const uint8_t *>(slot) + DATA_OFFSET, covered);
    // Re-combine: run part1 then part2 sequentially using internal state trick –
    // easier to just compute over two contiguous segments properly:
    {
        // Full sequential pass skipping the 2 crc bytes
        const uint16_t before = crc16::compute(base, CRC_OFFSET);
        uint16_t result = before;
        // Continue the CRC over the data segment manually
        const uint8_t *data_ptr = base + DATA_OFFSET;
        for (uint32_t i = 0; i < covered; ++i)
        {
            result ^= static_cast<uint16_t>(data_ptr[i]) << 8;
            for (int b = 0; b < 8; ++b)
                result = (result & 0x8000u) ? (result << 1) ^ 0x1021u : (result << 1);
        }
        return result;
    }
}

// ─── encode ───────────────────────────────────────────────────────────────────
void MmapChannel::encode(MmapSlot *slot, const Message &msg) noexcept
{
    slot->priority     = static_cast<uint8_t>(msg.priority);
    slot->timestamp_ns = msg.timestamp.count();
    slot->topic_len    = static_cast<uint16_t>(
        std::min(msg.topic.size(), static_cast<std::size_t>(UINT16_MAX)));

    // Serialise payload according to type
    uint8_t  type_byte;
    uint8_t  payload_buf[sizeof(IntArray17)]; // largest fixed type
    uint32_t payload_len = 0;
    const uint8_t *payload_ptr = nullptr;
    std::string    str_payload; // heap only for String variant

    std::visit([&](auto &&v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, int64_t>) {
            type_byte = static_cast<uint8_t>(TopicValueType::Int);
            std::memcpy(payload_buf, &v, sizeof(int64_t));
            payload_len = sizeof(int64_t);
            payload_ptr = payload_buf;
        } else if constexpr (std::is_same_v<T, IntArray17>) {
            type_byte = static_cast<uint8_t>(TopicValueType::IntArr);
            std::memcpy(payload_buf, v.data, sizeof(IntArray17));
            payload_len = sizeof(IntArray17);
            payload_ptr = payload_buf;
        } else if constexpr (std::is_same_v<T, double>) {
            type_byte = static_cast<uint8_t>(TopicValueType::Double);
            std::memcpy(payload_buf, &v, sizeof(double));
            payload_len = sizeof(double);
            payload_ptr = payload_buf;
        } else if constexpr (std::is_same_v<T, DoubleArray10>) {
            type_byte = static_cast<uint8_t>(TopicValueType::DblArr);
            std::memcpy(payload_buf, v.data, sizeof(DoubleArray10));
            payload_len = sizeof(DoubleArray10);
            payload_ptr = payload_buf;
        } else if constexpr (std::is_same_v<T, char>) {
            type_byte = static_cast<uint8_t>(TopicValueType::Char);
            payload_buf[0] = static_cast<uint8_t>(v);
            payload_len = 1;
            payload_ptr = payload_buf;
        } else { // std::string
            type_byte = static_cast<uint8_t>(TopicValueType::String);
            str_payload = v;
            payload_len = static_cast<uint32_t>(str_payload.size());
            payload_ptr = reinterpret_cast<const uint8_t *>(str_payload.data());
        }
    }, msg.value);

    slot->value_type  = type_byte;
    slot->payload_len = payload_len;

    const uint32_t avail        = header_->slot_size;
    const uint32_t copy_topic   = std::min<uint32_t>(slot->topic_len, avail);
    const uint32_t copy_payload = std::min<uint32_t>(payload_len, avail - copy_topic);

    std::memcpy(slot->data, msg.topic.data(), copy_topic);
    if (copy_payload > 0)
        std::memcpy(slot->data + copy_topic, payload_ptr, copy_payload);

    // Write CRC (crc field zeroed during compute by design)
    slot->crc = 0;
    slot->crc = compute_slot_crc(slot);
}

// ─── decode ───────────────────────────────────────────────────────────────────
bool MmapChannel::decode(const MmapSlot *slot, Message &out) noexcept
{
    // ── CRC verification ──────────────────────────────────────────────────────
    const uint16_t stored_crc = slot->crc;
    // Temporarily clear crc for recompute (we work on a local copy trick)
    // Instead, compute_slot_crc already skips the crc field bytes.
    const uint16_t expected_crc = compute_slot_crc(slot);
    if (stored_crc != expected_crc)
        return false; // corrupted slot

    out.priority  = static_cast<Priority>(slot->priority);
    out.timestamp = std::chrono::nanoseconds{slot->timestamp_ns};
    out.seq       = slot->seq.load(std::memory_order_relaxed);
    out.topic.assign(reinterpret_cast<const char *>(slot->data), slot->topic_len);

    const uint8_t *payload = slot->data + slot->topic_len;

    switch (static_cast<TopicValueType>(slot->value_type))
    {
    case TopicValueType::Int:
        if (slot->payload_len < sizeof(int64_t)) return false;
        { int64_t v{}; std::memcpy(&v, payload, sizeof(int64_t)); out.value = v; }
        break;

    case TopicValueType::IntArr:
        if (slot->payload_len < sizeof(IntArray17)) return false;
        { IntArray17 v{}; std::memcpy(v.data, payload, sizeof(IntArray17)); out.value = v; }
        break;

    case TopicValueType::Double:
        if (slot->payload_len < sizeof(double)) return false;
        { double v{}; std::memcpy(&v, payload, sizeof(double)); out.value = v; }
        break;

    case TopicValueType::DblArr:
        if (slot->payload_len < sizeof(DoubleArray10)) return false;
        { DoubleArray10 v{}; std::memcpy(v.data, payload, sizeof(DoubleArray10)); out.value = v; }
        break;

    case TopicValueType::Char:
        if (slot->payload_len < 1) return false;
        out.value = static_cast<char>(payload[0]);
        break;

    case TopicValueType::String:
        out.value = std::string(reinterpret_cast<const char *>(payload),
                                slot->payload_len);
        break;

    default:
        return false;
    }
    return true;
}

// ─── write ────────────────────────────────────────────────────────────────────
bool MmapChannel::write(const Message &msg) noexcept
{
    const uint64_t seq  = header_->write_seq.load(std::memory_order_relaxed);
    MmapSlot      *slot = slot_at(seq);

    // Mark in-progress (MSB set)
    slot->seq.store(seq | 0x8000000000000000ULL, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);

    encode(slot, msg);

    std::atomic_thread_fence(std::memory_order_release);
    slot->seq.store(seq + 1, std::memory_order_release);
    header_->write_seq.store(seq + 1, std::memory_order_release);
    return true;
}

// ─── read ─────────────────────────────────────────────────────────────────────
bool MmapChannel::read(Message &out) noexcept
{
    const uint64_t write_seq = header_->write_seq.load(std::memory_order_acquire);
    if (write_seq == last_read_seq_)
        return false;

    MmapSlot *slot = slot_at(last_read_seq_);

    // Spin-wait until the writer has committed this slot
    uint64_t slot_seq = 0;
    for (int i = 0; i < 1000; ++i)
    {
        slot_seq = slot->seq.load(std::memory_order_acquire);
        if (slot_seq == last_read_seq_ + 1)
            break;
        __builtin_ia32_pause();
    }

    if (slot_seq != last_read_seq_ + 1)
        return false; // still in-progress (writer very slow)

    if (!decode(slot, out))  // includes CRC check
        return false;

    ++last_read_seq_;
    return true;
}