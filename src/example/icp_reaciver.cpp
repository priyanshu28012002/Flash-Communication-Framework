#include <cstdio>
#include <cstdint>
#include <cstring>
#include <atomic>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>

static const char *SHM_NAME = "/flash_int";
static const int   BUF_SIZE = 1024;

static uint16_t crc16(const void *data, size_t len)
{
    auto     *p   = static_cast<const uint8_t *>(data);
    uint16_t  crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(p[i]) << 8;
        for (int b = 0; b < 8; ++b)
            crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : (crc << 1);
    }
    return crc;
}

struct Data {
    int value;
};

struct SharedBuf {
    Data     data[BUF_SIZE];
    uint16_t code[BUF_SIZE];

    alignas(64) std::atomic<uint32_t> head;
    alignas(64) std::atomic<uint32_t> tail;
};

int main()
{
    int fd = shm_open(SHM_NAME, O_RDWR, 0666);
    if (fd < 0) { perror("shm_open — start publisher first"); return 1; }

    auto *buf = static_cast<SharedBuf *>(
        mmap(nullptr, sizeof(SharedBuf),
             PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    if (buf == MAP_FAILED) { perror("mmap"); return 1; }

    printf("Receiver  ready  (shm: %s)\n", SHM_NAME);

    for (;;) {
        uint32_t t = buf->tail.load(std::memory_order_relaxed);

        while (buf->head.load(std::memory_order_acquire) == t)
            usleep(100);

        uint32_t slot = t & (BUF_SIZE - 1);

        Data     local = buf->data[slot];
        uint16_t stored_crc = buf->code[slot];

        buf->tail.store(t + 1, std::memory_order_release);

        uint16_t computed_crc = crc16(&local, sizeof(Data));
        if (computed_crc != stored_crc) {
            fprintf(stderr,
                    "CRC ERROR  slot=%-4u  stored=0x%04X  computed=0x%04X\n",
                    slot, stored_crc, computed_crc);
            continue;
        }

        printf("Received   slot=%-4u  value=%-6d  crc=0x%04X  OK\n",
               slot, local.value, stored_crc);
    }

    munmap(buf, sizeof(SharedBuf));
}