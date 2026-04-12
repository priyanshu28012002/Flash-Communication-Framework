#pragma once

#include "types.hpp"
#include <cstring>
#include <cassert>
#include <stdexcept>

namespace commframe {

// ─────────────────────────────────────────────
//  Wire header  (packed, 24 bytes)
// ─────────────────────────────────────────────
#pragma pack(push, 1)
struct MessageHeader {
    uint32_t magic     { 0xCF'BA'5E00u }; ///< sanity magic
    uint32_t msg_id    { 0 };             ///< monotonic message id
    NodeId   src_node  { 0 };
    NodeId   dst_node  { 0 };             ///< 0 = broadcast
    TopicId  topic     { 0 };
    uint32_t payload_len { 0 };
    uint8_t  priority  { static_cast<uint8_t>(Priority::NORMAL) };
    uint8_t  transport { 0 };
    uint16_t checksum  { 0 };            ///< simple XOR checksum of payload
};
#pragma pack(pop)

static_assert(sizeof(MessageHeader) == 28, "Header size mismatch");

constexpr uint32_t MESSAGE_MAGIC = 0xCFBA5E00u;

// ─────────────────────────────────────────────
//  Message (header + payload)
// ─────────────────────────────────────────────
struct Message {
    MessageHeader header;
    Bytes         payload;

    // Convenience ctor
    static Message make(NodeId src, NodeId dst, TopicId topic,
                        const void* data, size_t len,
                        Priority prio = Priority::NORMAL) {
        Message m;
        m.header.src_node   = src;
        m.header.dst_node   = dst;
        m.header.topic      = topic;
        m.header.payload_len= static_cast<uint32_t>(len);
        m.header.priority   = static_cast<uint8_t>(prio);
        m.payload.assign(reinterpret_cast<const uint8_t*>(data),
                         reinterpret_cast<const uint8_t*>(data) + len);
        m.header.checksum   = m.compute_checksum();
        return m;
    }

    static Message make(NodeId src, NodeId dst, TopicId topic,
                        const std::string& text,
                        Priority prio = Priority::NORMAL) {
        return make(src, dst, topic, text.data(), text.size(), prio);
    }

    // Serialise to flat byte buffer (header + payload)
    Bytes serialize() const {
        Bytes out(sizeof(MessageHeader) + payload.size());
        std::memcpy(out.data(), &header, sizeof(MessageHeader));
        if (!payload.empty())
            std::memcpy(out.data() + sizeof(MessageHeader),
                        payload.data(), payload.size());
        return out;
    }

    // Deserialise from flat byte buffer
    static Message deserialize(const uint8_t* buf, size_t len) {
        if (len < sizeof(MessageHeader))
            throw std::runtime_error("commframe: buffer too small for header");
        Message m;
        std::memcpy(&m.header, buf, sizeof(MessageHeader));
        if (m.header.magic != MESSAGE_MAGIC)
            throw std::runtime_error("commframe: bad magic in message");
        if (len < sizeof(MessageHeader) + m.header.payload_len)
            throw std::runtime_error("commframe: truncated payload");
        m.payload.assign(buf + sizeof(MessageHeader),
                         buf + sizeof(MessageHeader) + m.header.payload_len);
        return m;
    }

    bool verify_checksum() const {
        return header.checksum == compute_checksum();
    }

    std::string payload_str() const {
        return std::string(payload.begin(), payload.end());
    }

private:
    uint16_t compute_checksum() const {
        uint16_t cs = 0;
        for (auto b : payload) cs ^= b;
        return cs;
    }
};

// ─────────────────────────────────────────────
//  Receive callback signature
// ─────────────────────────────────────────────
using MessageCallback = std::function<void(const Message&)>;

} // namespace commframe
