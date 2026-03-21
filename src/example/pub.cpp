#include "shared.hpp"
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>

template <typename T>
T *shm_create(const char *name)
{
    int fd = shm_open(name, O_CREAT | O_RDWR, 0666);
    ftruncate(fd, sizeof(T));
    auto *p = static_cast<T *>(mmap(nullptr, sizeof(T),
                                    PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    memset(p, 0, sizeof(T));
    return p;
}

// write one slot into any buffer (non-array value)
template <typename Buf, typename Val>
void write_slot(Buf *buf, Val val)
{
    uint64_t seq = buf->write_seq.load(std::memory_order_relaxed);
    auto *slot = &buf->slots[seq % BUF_SIZE];

    slot->seq.store(seq | (1ULL << 63), std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    slot->value = val;
    std::atomic_thread_fence(std::memory_order_release);
    slot->seq.store(seq + 1, std::memory_order_release);
    buf->write_seq.store(seq + 1, std::memory_order_release);
}

int main()
{
    auto *buf_int = shm_create<BufInt>(SHM_INT);
    auto *buf_double = shm_create<BufDouble>(SHM_DOUBLE);
    auto *buf_intarr = shm_create<BufIntArr>(SHM_INTARR);
    auto *buf_str = shm_create<BufStr>(SHM_STR);
    auto *buf_char = shm_create<BufChar>(SHM_CHAR);

    printf("Publisher ready\n\n");

    for (int i = 0;; ++i)
    {

        // int
        write_slot(buf_int, i);
        printf("[INT]    value=%d\n", i);

        // double
        write_slot(buf_double, i * 0.5);
        printf("[DOUBLE] value=%.2f\n", i * 0.5);

        // int array[17]
        {
            uint64_t seq = buf_intarr->write_seq.load(std::memory_order_relaxed);
            auto *slot = &buf_intarr->slots[seq % BUF_SIZE];
            slot->seq.store(seq | (1ULL << 63), std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_release);
            for (int j = 0; j < 17; ++j)
                slot->value[j] = i + j;
            std::atomic_thread_fence(std::memory_order_release);
            slot->seq.store(seq + 1, std::memory_order_release);
            buf_intarr->write_seq.store(seq + 1, std::memory_order_release);
            printf("[INTARR] value[0..2]=%d %d %d ...\n",
                   slot->value[0], slot->value[1], slot->value[2]);
        }

        // string
        {
            char str[STR_MAX];
            snprintf(str, STR_MAX, "hello_%d", i);
            uint64_t seq = buf_str->write_seq.load(std::memory_order_relaxed);
            auto *slot = &buf_str->slots[seq % BUF_SIZE];
            slot->seq.store(seq | (1ULL << 63), std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_release);
            strncpy(slot->value, str, STR_MAX - 1);
            slot->value[STR_MAX - 1] = '\0';
            std::atomic_thread_fence(std::memory_order_release);
            slot->seq.store(seq + 1, std::memory_order_release);
            buf_str->write_seq.store(seq + 1, std::memory_order_release);
            printf("[STRING] value=%s\n", str);
        }

        // char
        write_slot(buf_char, (char)('A' + (i % 26)));
        printf("[CHAR]   value=%c\n", 'A' + (i % 26));

        printf("---\n");
        sleep(1);
    }
}
