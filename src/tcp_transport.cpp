#include "flash/tcp_transport.hpp"

#include <cassert>
#include <cstring>
#include <stdexcept>
#include <chrono>

#include <netdb.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

namespace flash {

// ─── Serialise ───────────────────────────────────────────────────────────────
std::vector<uint8_t> serialise(const Message& msg) {
    WireHeader hdr{};
    hdr.priority  = static_cast<uint8_t>(msg.priority);
    hdr.topic_len = static_cast<uint16_t>(msg.topic.size());
    hdr.timestamp_ns = msg.timestamp.count();
    hdr.seq       = msg.seq;

    std::string payload;
    if (std::holds_alternative<std::string>(msg.value)) {
        hdr.value_type = static_cast<uint8_t>(TopicValueType::String);
        payload = std::get<std::string>(msg.value);
    } else if (std::holds_alternative<double>(msg.value)) {
        hdr.value_type = static_cast<uint8_t>(TopicValueType::Double);
        double v = std::get<double>(msg.value);
        payload.resize(sizeof(double));
        std::memcpy(payload.data(), &v, sizeof(double));
    } else {
        hdr.value_type = static_cast<uint8_t>(TopicValueType::Int);
        int64_t v = std::get<int64_t>(msg.value);
        payload.resize(sizeof(int64_t));
        std::memcpy(payload.data(), &v, sizeof(int64_t));
    }

    hdr.payload_len = static_cast<uint32_t>(payload.size());

    std::vector<uint8_t> buf;
    buf.resize(sizeof(WireHeader) + msg.topic.size() + payload.size());

    std::memcpy(buf.data(), &hdr, sizeof(WireHeader));
    std::memcpy(buf.data() + sizeof(WireHeader), msg.topic.data(), msg.topic.size());
    std::memcpy(buf.data() + sizeof(WireHeader) + msg.topic.size(),
                payload.data(), payload.size());
    return buf;
}

// ─── Deserialise ─────────────────────────────────────────────────────────────
bool deserialise(const uint8_t* buf, std::size_t len, Message& out) {
    if (len < sizeof(WireHeader)) return false;

    WireHeader hdr{};
    std::memcpy(&hdr, buf, sizeof(WireHeader));

    if (hdr.magic != 0x464C5348) return false;

    const std::size_t expected = sizeof(WireHeader)
                               + hdr.topic_len
                               + hdr.payload_len;
    if (len < expected) return false;

    out.priority  = static_cast<Priority>(hdr.priority);
    out.seq       = hdr.seq;
    out.timestamp = std::chrono::nanoseconds{hdr.timestamp_ns};
    out.topic.assign(reinterpret_cast<const char*>(buf + sizeof(WireHeader)),
                     hdr.topic_len);

    const uint8_t* p = buf + sizeof(WireHeader) + hdr.topic_len;

    switch (static_cast<TopicValueType>(hdr.value_type)) {
        case TopicValueType::String:
            out.value = std::string(reinterpret_cast<const char*>(p), hdr.payload_len);
            break;
        case TopicValueType::Double: {
            if (hdr.payload_len < sizeof(double)) return false;
            double v{}; std::memcpy(&v, p, sizeof(double)); out.value = v; break;
        }
        case TopicValueType::Int: {
            if (hdr.payload_len < sizeof(int64_t)) return false;
            int64_t v{}; std::memcpy(&v, p, sizeof(int64_t)); out.value = v; break;
        }
        default: return false;
    }
    return true;
}

// ─── Recv helper: read exactly n bytes ───────────────────────────────────────
static bool recv_exact(int fd, uint8_t* buf, std::size_t n) {
    std::size_t total = 0;
    while (total < n) {
        ssize_t r = ::recv(fd, buf + total, n - total, MSG_WAITALL);
        if (r <= 0) return false;
        total += static_cast<std::size_t>(r);
    }
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  TcpServer
// ─────────────────────────────────────────────────────────────────────────────

TcpServer::TcpServer(uint16_t port) : port_(port) {}

TcpServer::~TcpServer() noexcept { stop(); }

void TcpServer::set_callback(MessageCallback cb) {
    std::lock_guard<std::mutex> lk(callback_mutex_);
    callback_ = std::move(cb);
}

void TcpServer::start() {
    listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) throw std::runtime_error("socket() failed");

    int opt = 1;
    ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(port_);
    addr.sin_addr.s_addr = INADDR_ANY;

    if (::bind(listen_fd_,
               reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("bind() failed");

    if (::listen(listen_fd_, 16) < 0)
        throw std::runtime_error("listen() failed");

    running_ = true;
    accept_thread_ = std::thread(&TcpServer::accept_loop, this);
}

void TcpServer::stop() noexcept {
    running_ = false;
    if (listen_fd_ >= 0) { ::close(listen_fd_); listen_fd_ = -1; }
    if (accept_thread_.joinable()) accept_thread_.join();
    std::lock_guard<std::mutex> lk(threads_mutex_);
    for (auto& t : client_threads_)
        if (t.joinable()) t.detach();
}

void TcpServer::accept_loop() {
    while (running_) {
        sockaddr_in peer{};
        socklen_t   plen = sizeof(peer);
        int cfd = ::accept(listen_fd_,
                           reinterpret_cast<sockaddr*>(&peer), &plen);
        if (cfd < 0) { if (running_) continue; else break; }

        std::lock_guard<std::mutex> lk(threads_mutex_);
        client_threads_.emplace_back(&TcpServer::client_loop, this, cfd);
    }
}

void TcpServer::client_loop(int cfd) {
    std::vector<uint8_t> hdr_buf(sizeof(WireHeader));

    while (running_) {
        if (!recv_exact(cfd, hdr_buf.data(), sizeof(WireHeader))) break;

        WireHeader hdr{};
        std::memcpy(&hdr, hdr_buf.data(), sizeof(WireHeader));
        if (hdr.magic != 0x464C5348) break;

        std::size_t body = hdr.topic_len + hdr.payload_len;
        std::vector<uint8_t> full_buf(sizeof(WireHeader) + body);
        std::memcpy(full_buf.data(), hdr_buf.data(), sizeof(WireHeader));

        if (!recv_exact(cfd, full_buf.data() + sizeof(WireHeader), body)) break;

        Message msg;
        if (deserialise(full_buf.data(), full_buf.size(), msg)) {
            std::lock_guard<std::mutex> lk(callback_mutex_);
            if (callback_) callback_(msg);
        }
    }
    ::close(cfd);
}

// ─────────────────────────────────────────────────────────────────────────────
//  TcpClient
// ─────────────────────────────────────────────────────────────────────────────

TcpClient::TcpClient(std::string host, uint16_t port)
    : host_(std::move(host)), port_(port) {}

TcpClient::~TcpClient() noexcept { disconnect(); }

bool TcpClient::connect() {
    sock_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (sock_fd_ < 0) return false;

    // Disable Nagle for low latency
    int flag = 1;
    ::setsockopt(sock_fd_, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));

    addrinfo hints{};
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* res = nullptr;
    std::string port_str = std::to_string(port_);
    if (::getaddrinfo(host_.c_str(), port_str.c_str(), &hints, &res) != 0)
        return false;

    bool ok = (::connect(sock_fd_, res->ai_addr, res->ai_addrlen) == 0);
    ::freeaddrinfo(res);

    if (ok) connected_ = true;
    return ok;
}

void TcpClient::disconnect() noexcept {
    connected_ = false;
    if (sock_fd_ >= 0) { ::close(sock_fd_); sock_fd_ = -1; }
}

bool TcpClient::send(const Message& msg) {
    if (!connected_) return false;
    auto buf = serialise(msg);
    ssize_t sent = ::send(sock_fd_, buf.data(), buf.size(), MSG_NOSIGNAL);
    return sent == static_cast<ssize_t>(buf.size());
}

} // namespace flash