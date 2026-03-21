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
    int fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
    if (fd < 0) { perror("shm_open"); return 1; }
    if (ftruncate(fd, sizeof(SharedBuf)) < 0) { perror("ftruncate"); return 1; }

    auto *buf = static_cast<SharedBuf *>(
        mmap(nullptr, sizeof(SharedBuf),
             PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    if (buf == MAP_FAILED) { perror("mmap"); return 1; }

    // zero-init on first run
    std::memset(buf, 0, sizeof(SharedBuf));
    buf->head.store(0, std::memory_order_relaxed);
    buf->tail.store(0, std::memory_order_relaxed);

    printf("Publisher ready  (shm: %s)\n", SHM_NAME);

    for (int i = 0; ; ++i) {
        uint32_t h    = buf->head.load(std::memory_order_relaxed);
        uint32_t slot = h & (BUF_SIZE - 1);   // fast modulo (power-of-2)

        while (h - buf->tail.load(std::memory_order_acquire) == BUF_SIZE)
            usleep(100);

        buf->data[slot].value = i;
        
        buf->code[slot]       =  crc16(&buf->data[slot], sizeof(Data));

        buf->head.store(h + 1, std::memory_order_release);

        printf("Published  slot=%-4u  value=%-6d  crc=0x%04X\n",
               slot, i, buf->code[slot]);

        usleep(200'000);   
    }

    munmap(buf, sizeof(SharedBuf));
    shm_unlink(SHM_NAME);
}