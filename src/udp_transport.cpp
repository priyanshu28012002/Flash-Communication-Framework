#include "udp_transport.hpp"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <cstring>
#include <cerrno>
#include <stdexcept>

namespace commframe {

constexpr size_t UDP_MAX_PACKET = 65507;

UdpTransport::UdpTransport(UdpConfig cfg)
    : cfg_(std::move(cfg)) {}

UdpTransport::~UdpTransport() { close(); }

// ─────────────────────────────────────────────
Error UdpTransport::open() {
    if (open_) return Error::OK;

    sock_fd_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock_fd_ < 0) return Error::IO_ERROR;

    int opt = 1;
    setsockopt(sock_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(sock_fd_, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));

    if (cfg_.enable_bcast)
        setsockopt(sock_fd_, SOL_SOCKET, SO_BROADCAST, &opt, sizeof(opt));

    // Receive buffer
    setsockopt(sock_fd_, SOL_SOCKET, SO_RCVBUF,
               &cfg_.recv_buf_size, sizeof(cfg_.recv_buf_size));

    // Bind
    sockaddr_in baddr{};
    baddr.sin_family      = AF_INET;
    baddr.sin_port        = htons(cfg_.bind_port);
    baddr.sin_addr.s_addr = cfg_.bind_addr == "0.0.0.0"
                            ? INADDR_ANY
                            : inet_addr(cfg_.bind_addr.c_str());

    if (!cfg_.iface.empty()) {
        // Bind to specific interface
        ifreq ifr{};
        std::strncpy(ifr.ifr_name, cfg_.iface.c_str(), IFNAMSIZ - 1);
        setsockopt(sock_fd_, SOL_SOCKET, SO_BINDTODEVICE, &ifr, sizeof(ifr));
    }

    if (::bind(sock_fd_, (sockaddr*)&baddr, sizeof(baddr)) < 0) {
        ::close(sock_fd_); sock_fd_ = -1;
        return Error::IO_ERROR;
    }

    // Non-blocking
    int flags = fcntl(sock_fd_, F_GETFL, 0);
    fcntl(sock_fd_, F_SETFL, flags | O_NONBLOCK);

    // Join multicast group if configured
    if (!cfg_.mcast_group.empty()) {
        Error e = join_multicast();
        if (e != Error::OK) { ::close(sock_fd_); sock_fd_ = -1; return e; }
    }

    // Multicast TTL
    if (!cfg_.mcast_group.empty()) {
        uint8_t ttl = static_cast<uint8_t>(cfg_.ttl);
        setsockopt(sock_fd_, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    }

    open_ = true;
    return Error::OK;
}

Error UdpTransport::join_multicast() {
    ip_mreq mreq{};
    inet_pton(AF_INET, cfg_.mcast_group.c_str(), &mreq.imr_multiaddr);
    mreq.imr_interface.s_addr = INADDR_ANY;
    if (setsockopt(sock_fd_, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                   &mreq, sizeof(mreq)) < 0)
        return Error::IO_ERROR;
    return Error::OK;
}

Error UdpTransport::close() {
    if (!open_) return Error::OK;
    ::close(sock_fd_);
    sock_fd_ = -1;
    open_    = false;
    return Error::OK;
}

bool UdpTransport::is_open() const { return open_; }

// ─────────────────────────────────────────────
Error UdpTransport::send(const Message& msg) {
    return send_to(cfg_.target_addr, cfg_.target_port, msg);
}

Error UdpTransport::send_to(const std::string& addr, uint16_t port,
                            const Message& msg) {
    if (!open_) return Error::NOT_CONNECTED;

    Bytes raw = msg.serialize();
    if (raw.size() > UDP_MAX_PACKET) return Error::BUFFER_FULL;

    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port   = htons(port);
    inet_pton(AF_INET, addr.c_str(), &dst.sin_addr);

    ssize_t n = ::sendto(sock_fd_, raw.data(), raw.size(), 0,
                         (sockaddr*)&dst, sizeof(dst));
    return (n == (ssize_t)raw.size()) ? Error::OK : Error::IO_ERROR;
}

// ─────────────────────────────────────────────
Error UdpTransport::poll(MessageCallback cb, int timeout_ms) {
    if (!open_) return Error::NOT_CONNECTED;

    pollfd pf{ sock_fd_, POLLIN, 0 };
    int rc = ::poll(&pf, 1, timeout_ms);
    if (rc <= 0) return Error::OK;

    static uint8_t buf[UDP_MAX_PACKET];
    sockaddr_in src{};
    socklen_t   slen = sizeof(src);

    ssize_t n = ::recvfrom(sock_fd_, buf, sizeof(buf), 0,
                           (sockaddr*)&src, &slen);
    if (n <= 0) return Error::IO_ERROR;

    try {
        Message m = Message::deserialize(buf, (size_t)n);
        if (cb) cb(m);
    } catch (...) {}

    return Error::OK;
}

} // namespace commframe
