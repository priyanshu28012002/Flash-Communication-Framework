#pragma once

#include "types.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <mutex>
#include <map>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace flash {

using MessageCallback = std::function<void(const Message&)>;

// ─── Wire header (fixed 24 bytes) ─────────────────────────────────────────────
struct alignas(4) WireHeader {
    uint32_t magic       = 0x464C5348;  // 'FLSH'
    uint8_t  priority    = 0;
    uint8_t  value_type  = 0;
    uint16_t topic_len   = 0;
    uint32_t payload_len = 0;
    uint64_t seq         = 0;
    int64_t  timestamp_ns = 0;
};

// ─── TCP server: listens for incoming peers ───────────────────────────────────
class TcpServer {
public:
    explicit TcpServer(uint16_t port);
    ~TcpServer() noexcept;

    TcpServer(const TcpServer&)            = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    void start();
    void stop() noexcept;

    void set_callback(MessageCallback cb);

private:
    void accept_loop();
    void client_loop(int client_fd);

    uint16_t         port_;
    int              listen_fd_  = -1;
    std::atomic_bool running_    = false;
    std::thread      accept_thread_;
    std::vector<std::thread> client_threads_;
    std::mutex       threads_mutex_;
    MessageCallback  callback_;
    std::mutex       callback_mutex_;
};

// ─── TCP client: connects to a remote host ───────────────────────────────────
class TcpClient {
public:
    TcpClient(std::string host, uint16_t port);
    ~TcpClient() noexcept;

    TcpClient(const TcpClient&)            = delete;
    TcpClient& operator=(const TcpClient&) = delete;

    bool connect();
    void disconnect() noexcept;
    bool send(const Message& msg);

    bool        is_connected() const noexcept { return connected_.load(); }
    std::string remote()       const          { return host_ + ":" + std::to_string(port_); }

private:
    std::string      host_;
    uint16_t         port_;
    int              sock_fd_   = -1;
    std::atomic_bool connected_ = false;
};

// ─── Serialise / deserialise helpers ─────────────────────────────────────────
std::vector<uint8_t> serialise(const Message& msg);
bool                 deserialise(const uint8_t* buf, std::size_t len, Message& out);

} // namespace flash