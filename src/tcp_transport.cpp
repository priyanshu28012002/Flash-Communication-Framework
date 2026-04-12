#include "tcp_transport.hpp"
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <cstring>
#include <cerrno>
#include <stdexcept>

namespace commframe {

TcpTransport::TcpTransport(TcpConfig cfg)
    : cfg_(std::move(cfg)) {}

TcpTransport::~TcpTransport() { close(); }

// ─────────────────────────────────────────────
void TcpTransport::configure_socket(int fd) {
    int opt = 1;
    if (cfg_.nodelay)
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
    if (cfg_.keepalive)
        setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));
    // Non-blocking
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

// ─────────────────────────────────────────────
Error TcpTransport::open() {
    if (open_) return Error::OK;

    if (cfg_.is_server) {
        server_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd_ < 0) return Error::IO_ERROR;

        int reuse = 1;
        setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

        sockaddr_in addr{};
        addr.sin_family      = AF_INET;
        addr.sin_port        = htons(cfg_.port);
        addr.sin_addr.s_addr = INADDR_ANY;

        if (::bind(server_fd_, (sockaddr*)&addr, sizeof(addr)) < 0) {
            ::close(server_fd_); server_fd_ = -1;
            return Error::IO_ERROR;
        }
        if (::listen(server_fd_, cfg_.backlog) < 0) {
            ::close(server_fd_); server_fd_ = -1;
            return Error::IO_ERROR;
        }
        configure_socket(server_fd_);
    } else {
        // Client mode
        client_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (client_fd_ < 0) return Error::IO_ERROR;
        configure_socket(client_fd_);

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port   = htons(cfg_.port);
        inet_pton(AF_INET, cfg_.host.c_str(), &addr.sin_addr);

        // Non-blocking connect with timeout
        int r = ::connect(client_fd_, (sockaddr*)&addr, sizeof(addr));
        if (r < 0 && errno != EINPROGRESS) {
            ::close(client_fd_); client_fd_ = -1;
            return Error::NOT_CONNECTED;
        }
        if (errno == EINPROGRESS) {
            pollfd pfd{ client_fd_, POLLOUT, 0 };
            int ms = (int)cfg_.opts.connect_timeout.count();
            int rc = ::poll(&pfd, 1, ms);
            if (rc <= 0) {
                ::close(client_fd_); client_fd_ = -1;
                return Error::TIMEOUT;
            }
            int err = 0; socklen_t el = sizeof(err);
            getsockopt(client_fd_, SOL_SOCKET, SO_ERROR, &err, &el);
            if (err) {
                ::close(client_fd_); client_fd_ = -1;
                return Error::NOT_CONNECTED;
            }
        }
    }

    open_ = true;
    return Error::OK;
}

Error TcpTransport::close() {
    if (!open_) return Error::OK;
    open_ = false;
    {
        std::lock_guard<std::mutex> lk(peers_mtx_);
        for (int fd : peer_fds_) ::close(fd);
        peer_fds_.clear();
    }
    if (server_fd_ >= 0) { ::close(server_fd_); server_fd_ = -1; }
    if (client_fd_ >= 0) { ::close(client_fd_); client_fd_ = -1; }
    return Error::OK;
}

bool TcpTransport::is_open() const { return open_; }

// ─────────────────────────────────────────────
Error TcpTransport::send_raw(int fd, const Bytes& data) {
    size_t total = 0;
    while (total < data.size()) {
        ssize_t n = ::send(fd, data.data() + total,
                           data.size() - total, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                pollfd pf{ fd, POLLOUT, 0 };
                ::poll(&pf, 1, 100);
                continue;
            }
            return Error::IO_ERROR;
        }
        total += n;
    }
    return Error::OK;
}

Error TcpTransport::send(const Message& msg) {
    if (!open_) return Error::NOT_CONNECTED;
    Bytes raw = msg.serialize();
    if (cfg_.is_server) {
        std::lock_guard<std::mutex> lk(peers_mtx_);
        for (int fd : peer_fds_) send_raw(fd, raw);
    } else {
        return send_raw(client_fd_, raw);
    }
    return Error::OK;
}

Error TcpTransport::send_to(int client_fd, const Message& msg) {
    return send_raw(client_fd, msg.serialize());
}

// ─────────────────────────────────────────────
Error TcpTransport::recv_message(int fd, Message& out) {
    // Read header first
    uint8_t hbuf[sizeof(MessageHeader)];
    size_t got = 0;
    while (got < sizeof(hbuf)) {
        ssize_t n = ::recv(fd, hbuf + got, sizeof(hbuf) - got, 0);
        if (n <= 0) return Error::IO_ERROR;
        got += n;
    }
    MessageHeader hdr;
    std::memcpy(&hdr, hbuf, sizeof(hdr));
    if (hdr.magic != MESSAGE_MAGIC) return Error::IO_ERROR;

    Bytes payload(hdr.payload_len);
    got = 0;
    while (got < hdr.payload_len) {
        ssize_t n = ::recv(fd, payload.data() + got,
                           hdr.payload_len - got, 0);
        if (n <= 0) return Error::IO_ERROR;
        got += n;
    }
    out.header  = hdr;
    out.payload = std::move(payload);
    return Error::OK;
}

// ─────────────────────────────────────────────
Error TcpTransport::accept_one_client() {
    sockaddr_in ca{}; socklen_t cl = sizeof(ca);
    int cfd = ::accept(server_fd_, (sockaddr*)&ca, &cl);
    if (cfd < 0) return Error::IO_ERROR;
    configure_socket(cfd);
    std::lock_guard<std::mutex> lk(peers_mtx_);
    peer_fds_.push_back(cfd);
    return Error::OK;
}

Error TcpTransport::poll(MessageCallback cb, int timeout_ms) {
    if (!open_) return Error::NOT_CONNECTED;

    std::vector<pollfd> pfds;

    if (cfg_.is_server) {
        pfds.push_back({ server_fd_, POLLIN, 0 });
        std::lock_guard<std::mutex> lk(peers_mtx_);
        for (int fd : peer_fds_)
            pfds.push_back({ fd, POLLIN, 0 });
    } else {
        pfds.push_back({ client_fd_, POLLIN, 0 });
    }

    int rc = ::poll(pfds.data(), pfds.size(), timeout_ms);
    if (rc <= 0) return Error::OK;

    for (auto& pf : pfds) {
        if (!(pf.revents & POLLIN)) continue;
        if (cfg_.is_server && pf.fd == server_fd_) {
            accept_one_client();
        } else {
            Message m;
            if (recv_message(pf.fd, m) == Error::OK) {
                if (cb) cb(m);
            } else {
                // Remove dead peer
                std::lock_guard<std::mutex> lk(peers_mtx_);
                auto it = std::find(peer_fds_.begin(), peer_fds_.end(), pf.fd);
                if (it != peer_fds_.end()) {
                    ::close(*it);
                    peer_fds_.erase(it);
                }
            }
        }
    }
    return Error::OK;
}

} // namespace commframe
