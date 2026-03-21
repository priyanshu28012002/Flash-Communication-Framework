#include <cstdio>
#include <cstdint>
#include <cstring>
#include <atomic>
#include <thread>
#include <chrono>
#include <iostream>
#include <unistd.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/mman.h>

static const char *SHM_NAME = "/flash_int";
static const int BUF_SIZE = 16;
static const int TCP_PORT = 5000;
static const int UDP_PORT = 5001;
static const char *UDP_HOST = "127.0.0.1";

static std::atomic<int> data{0};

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

void thread_update()
{
    while (true)
    {
        data.fetch_add(1, std::memory_order_relaxed);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

void thread_ipc(SharedBuf *buf)
{
    while (true)
    {
        int val = data.load(std::memory_order_relaxed);
        uint64_t seq = buf->write_seq.load(std::memory_order_relaxed);
        Slot *slot = &buf->slots[seq % BUF_SIZE];

        slot->seq.store(seq | (1ULL << 63), std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        slot->value = val;
        std::atomic_thread_fence(std::memory_order_release);
        slot->seq.store(seq + 1, std::memory_order_release);
        buf->write_seq.store(seq + 1, std::memory_order_release);

        printf("[IPC] seq=%-4llu  value=%d\n",
               (unsigned long long)(seq + 1), val);
        sleep(1);
    }
}

void thread_tcp(int client_fd)
{
    while (true)
    {
        int val = data.load(std::memory_order_relaxed);
        int32_t net = htonl(val);
        if (send(client_fd, &net, sizeof(net), 0) <= 0)
        {
            printf("[TCP] subscriber disconnected\n");
            break;
        }
        printf("[TCP] value=%d\n", val);
        sleep(1);
    }
    close(client_fd);
}

void thread_udp(int udp_fd, sockaddr_in udp_addr)
{
    while (true)
    {
        int val = data.load(std::memory_order_relaxed);
        int32_t net = htonl(val);
        sendto(udp_fd, &net, sizeof(net), 0,
               (sockaddr *)&udp_addr, sizeof(udp_addr));
        printf("[UDP] value=%d\n", val);
        sleep(1);
    }
    close(udp_fd);
}

int main()
{
    printf("=== Publisher starting ===\n");

    int shm_fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0666);
    ftruncate(shm_fd, sizeof(SharedBuf));
    auto *buf = static_cast<SharedBuf *>(
        mmap(nullptr, sizeof(SharedBuf),
             PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0));
    std::memset(buf, 0, sizeof(SharedBuf));
    printf("[MAIN] IPC  shm ready  (%s)\n", SHM_NAME);

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    sockaddr_in tcp_addr{};
    tcp_addr.sin_family = AF_INET;
    tcp_addr.sin_addr.s_addr = INADDR_ANY;
    tcp_addr.sin_port = htons(TCP_PORT);
    bind(server_fd, (sockaddr *)&tcp_addr, sizeof(tcp_addr));
    listen(server_fd, 1);
    printf("[MAIN] TCP  waiting for subscriber on port %d ...\n", TCP_PORT);
    int tcp_client = accept(server_fd, nullptr, nullptr); // ← blocks here
    printf("[MAIN] TCP  subscriber connected\n");

    int udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in udp_addr{};
    udp_addr.sin_family = AF_INET;
    udp_addr.sin_port = htons(UDP_PORT);
    inet_pton(AF_INET, UDP_HOST, &udp_addr.sin_addr);
    printf("[MAIN] UDP  socket ready → %s:%d\n", UDP_HOST, UDP_PORT);

    printf("\n=== All connections up — launching threads ===\n\n");

    std::thread t1(thread_update);
    std::thread t2(thread_ipc, buf);
    std::thread t3(thread_tcp, tcp_client);
    std::thread t4(thread_udp, udp_fd, udp_addr);

    t1.join();
    t2.join();
    t3.join();
    t4.join();

    close(server_fd);
    std::cout << "\n=== Publisher shutdown ===" << std::endl;
}