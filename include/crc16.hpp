#pragma once
#include <cstdint>
#include <cstddef>

// CRC-16/CCITT-FALSE  (poly 0x1021, init 0xFFFF, no reflect, no final xor)
namespace crc16 {

inline uint16_t compute(const uint8_t *data, std::size_t len) noexcept
{
    uint16_t crc = 0xFFFFu;
    for (std::size_t i = 0; i < len; ++i)
    {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b)
            crc = (crc & 0x8000u) ? (crc << 1) ^ 0x1021u : (crc << 1);
    }
    return crc;
}

} // namespace crc16