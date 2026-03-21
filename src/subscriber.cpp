// sub.cpp  —  subscribes to `data` via IPC + TCP + UDP simultaneously
// build:  g++ -std=c++17 -O2 sub.cpp -o sub -lrt -lpthread
// run:    ./sub   (start this before ./pub so TCP accept unblocks)

#include <cstdio>
#include <cstdint>
#include <atomic>
#include <thread>
#include <iostream>
#include <unistd.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/mman.h>

// ─── config (must match pub.cpp) ─────────────────────────────────────────────
static const char *SHM_NAME = "/flash_int";
static const int BUF_SIZE = 16;
static const char *TCP_HOST = "127.0.0.1";
static const int TCP_PORT = 5000;
static const int UDP_PORT = 5001;

// ─── IPC layout ───────────────────────────────────────────────────────────────
struct Slot
{
    std::atomic<uint64_t> seq;
    int value;
};
struct SharedBuf
{
    std::atomic<uint64_t> write_seq;
    Slot slots[BUF_SIZE];
};

// ─── thread: IPC shared memory ───────────────────────────────────────────────
void thread_ipc(SharedBuf *buf)
{
    uint64_t last_seq = buf->write_seq.load(std::memory_order_acquire);

    while (true)
    {
        uint64_t write_seq = buf->write_seq.load(std::memory_order_acquire);
        if (write_seq == last_seq)
        {
            usleep(1000);
            continue;
        }

        Slot *slot = &buf->slots[last_seq % BUF_SIZE];
        uint64_t slot_seq = 0;
        for (int i = 0; i < 1000; ++i)
        {
            slot_seq = slot->seq.load(std::memory_order_acquire);
            if (slot_seq == last_seq + 1)
                break;
            __builtin_ia32_pause();
        }
        if (slot_seq != last_seq + 1)
        {
            ++last_seq;
            continue;
        }

        printf("[IPC] seq=%-4llu  value=%d\n",
               (unsigned long long)(last_seq + 1), slot->value);
        ++last_seq;
    }
}

// ─── thread: TCP receive ──────────────────────────────────────────────────────
void thread_tcp(int fd)
{
    while (true)
    {
        int32_t net = 0;
        int n = recv(fd, &net, sizeof(net), MSG_WAITALL);
        if (n <= 0)
        {
            printf("[TCP] publisher disconnected\n");
            break;
        }
        printf("[TCP] value=%d\n", ntohl(net));
    }
    close(fd);
}

// ─── thread: UDP receive ──────────────────────────────────────────────────────
void thread_udp(int fd)
{
    while (true)
    {
        int32_t net = 0;
        int n = recv(fd, &net, sizeof(net), 0);
        if (n <= 0)
            break;
        printf("[UDP] value=%d\n", ntohl(net));
    }
    close(fd);
}

// ─── main: connect everything first, then launch threads ─────────────────────
int main()
{
    printf("=== Subscriber starting ===\n");

    // ── 1. IPC: attach shared memory ─────────────────────────────────────────
    int shm_fd = shm_open(SHM_NAME, O_RDWR, 0666);
    if (shm_fd < 0)
    {
        perror("shm_open (start pub first)");
        return 1;
    }
    auto *buf = static_cast<SharedBuf *>(
        mmap(nullptr, sizeof(SharedBuf),
             PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0));
    printf("[MAIN] IPC  shared memory attached\n");

    // ── 2. TCP: connect to publisher ─────────────────────────────────────────
    int tcp_fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in tcp_addr{};
    tcp_addr.sin_family = AF_INET;
    tcp_addr.sin_port = htons(TCP_PORT);
    inet_pton(AF_INET, TCP_HOST, &tcp_addr.sin_addr);
    if (connect(tcp_fd, (sockaddr *)&tcp_addr, sizeof(tcp_addr)) < 0)
    {
        perror("TCP connect (start pub first)");
        return 1;
    }
    printf("[MAIN] TCP  connected to %s:%d\n", TCP_HOST, TCP_PORT);

    // ── 3. UDP: bind receive socket ───────────────────────────────────────────
    int udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in udp_addr{};
    udp_addr.sin_family = AF_INET;
    udp_addr.sin_addr.s_addr = INADDR_ANY;
    udp_addr.sin_port = htons(UDP_PORT);
    if (bind(udp_fd, (sockaddr *)&udp_addr, sizeof(udp_addr)) < 0)
    {
        perror("UDP bind");
        return 1;
    }
    printf("[MAIN] UDP  bound on port %d\n", UDP_PORT);

    // ── all connections up ────────────────────────────────────────────────────
    printf("\n=== All connections up — launching threads ===\n\n");

    std::thread t1(thread_ipc, buf);
    std::thread t2(thread_tcp, tcp_fd);
    std::thread t3(thread_udp, udp_fd);

    t1.join();
    t2.join();
    t3.join();

    std::cout << "\n=== Subscriber shutdown ===" << std::endl;
}