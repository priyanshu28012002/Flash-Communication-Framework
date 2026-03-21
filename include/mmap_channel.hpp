#pragma once
#include "types.hpp"
#include "crc16.hpp"

#include <atomic>
#include <cstdint>
#include <cstddef>
#include <string>



static constexpr uint32_t DEFAULT_SLOT_SIZE  = 512;
static constexpr uint64_t DEFAULT_CAPACITY   = 256;
static constexpr uint64_t MMAP_MAGIC         = 0x464C41534831ULL; // "FLASH1"

#pragma pack(push, 1)
struct MmapHeader
{
    uint64_t magic;
    uint64_t capacity;            // number of slots (power-of-two recommended)
    uint32_t slot_size;           // bytes of data[] per slot
    uint32_t _pad;
    std::atomic<uint64_t> write_seq;
};

struct MmapSlot
{
    std::atomic<uint64_t> seq;    // MSB = write-in-progress flag
    uint64_t  timestamp_ns;
    uint16_t  topic_len;
    uint32_t  payload_len;
    uint8_t   value_type;
    uint8_t   priority;
    uint16_t  crc;                // CRC16 over [seq..data+topic_len+payload_len)
                                  // computed with crc field zeroed
    uint8_t   data[1];            // flexible – actual size is slot_size
};
#pragma pack(pop)


class MmapChannel
{
public:
    // Attach to an already-mapped region (caller owns the mapping).
    explicit MmapChannel(void *mapped_region, bool is_writer = false);

    // Initialise a fresh region (writer side).
    static void init(void *region, uint64_t capacity, uint32_t slot_size);

    bool write(const Message &msg) noexcept;
    bool read (Message &out)       noexcept;

    uint64_t last_read_seq() const noexcept { return last_read_seq_; }

private:
    MmapHeader *header_       = nullptr;
    uint64_t    last_read_seq_ = 0;

    MmapSlot *slot_at(uint64_t idx) noexcept;
    void      encode (MmapSlot *slot, const Message &msg) noexcept;
    bool      decode (const MmapSlot *slot, Message &out) noexcept;

    // CRC helpers
    uint16_t  compute_slot_crc(const MmapSlot *slot) const noexcept;
};

// ─── Publisher / Subscriber facades ──────────────────────────────────────────
class Publisher
{
public:
    explicit Publisher(MmapChannel &ch) : ch_(ch) {}
    bool publish(const Message &msg) noexcept { return ch_.write(msg); }

private:
    MmapChannel &ch_;
};

class Subscriber
{
public:
    explicit Subscriber(MmapChannel &ch) : ch_(ch) {}
    // Returns true and fills |out| when a new message is available.
    bool receive(Message &out) noexcept { return ch_.read(out); }

private:
    MmapChannel &ch_;
};