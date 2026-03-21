#include "shared.hpp"
#include <cstdio>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>

template<typename T>
T* shm_open_map(const char *name)
{
    int fd = shm_open(name, O_RDWR, 0666);
    if (fd < 0) { perror(name); return nullptr; }
    return static_cast<T*>(mmap(nullptr, sizeof(T),
                                 PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
}

// poll one slot from any buffer — returns true if new data
template<typename Buf>
bool read_slot(Buf *buf, uint64_t &last_seq, typename Buf::Slot **out)
{
    uint64_t write_seq = buf->write_seq.load(std::memory_order_acquire);
    if (write_seq == last_seq) return false;

    auto *slot = &buf->slots[last_seq % BUF_SIZE];
    uint64_t slot_seq = 0;
    for (int i = 0; i < 1000; ++i) {
        slot_seq = slot->seq.load(std::memory_order_acquire);
        if (slot_seq == last_seq + 1) break;
        __builtin_ia32_pause();
    }
    if (slot_seq != last_seq + 1) { ++last_seq; return false; }

    *out = slot;
    ++last_seq;
    return true;
}

int main()
{
    auto *buf_int    = shm_open_map<BufInt>   (SHM_INT);
    auto *buf_double = shm_open_map<BufDouble>(SHM_DOUBLE);
    auto *buf_intarr = shm_open_map<BufIntArr>(SHM_INTARR);
    auto *buf_str    = shm_open_map<BufStr>   (SHM_STR);
    auto *buf_char   = shm_open_map<BufChar>  (SHM_CHAR);

    if (!buf_int || !buf_double || !buf_intarr || !buf_str || !buf_char) return 1;

    printf("Subscriber ready\n\n");

    uint64_t seq_int    = buf_int->write_seq.load(std::memory_order_acquire);
    uint64_t seq_double = buf_double->write_seq.load(std::memory_order_acquire);
    uint64_t seq_intarr = buf_intarr->write_seq.load(std::memory_order_acquire);
    uint64_t seq_str    = buf_str->write_seq.load(std::memory_order_acquire);
    uint64_t seq_char   = buf_char->write_seq.load(std::memory_order_acquire);

    while (true) {

        BufInt  *si;
        BufDouble *sd;
        BufIntArr *sa;
        BufStr   *ss;
        BufChar   *sc;

        if (read_slot(buf_int,    seq_int,    &si))
            printf("[INT]    seq=%-4llu  value=%d\n",
                   (unsigned long long)seq_int, si->value);

        if (read_slot(buf_double, seq_double, &sd))
            printf("[DOUBLE] seq=%-4llu  value=%.2f\n",
                   (unsigned long long)seq_double, sd->value);

        if (read_slot(buf_intarr, seq_intarr, &sa))
            printf("[INTARR] seq=%-4llu  value[0..2]=%d %d %d ...\n",
                   (unsigned long long)seq_intarr,
                   sa->value[0], sa->value[1], sa->value[2]);

        if (read_slot(buf_str,    seq_str,    &ss))
            printf("[STRING] seq=%-4llu  value=%s\n",
                   (unsigned long long)seq_str, ss->value);

        if (read_slot(buf_char,   seq_char,   &sc))
            printf("[CHAR]   seq=%-4llu  value=%c\n",
                   (unsigned long long)seq_char, sc->value);

        usleep(1000);  // poll at 1 kHz
    }
}
