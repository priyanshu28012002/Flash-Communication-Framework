#include "udp_transport.hpp"
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>

constexpr bool terminalPrint = true;

void PrintUDP(std::string msg) {
    if (terminalPrint) {
        std::cout << "[UDPTransport] " << msg << std::endl;
    }
}

namespace commframe {

UDPTransport::UDPTransport(UDPConfig cfg) 
    : cfg_(std::move(cfg)) {
    recv_buffer_.resize(cfg_.buffer_size);
    PrintUDP("Transport created - " + channel());
}

UDPTransport::~UDPTransport() {
    close();
}

Error UDPTransport::setup_socket() {
    // Create UDP socket
    sock_fd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd_ < 0) {
        PrintUDP("Failed to create socket");
        return Error::IO_ERROR;
    }
    
    // Set socket options
    int reuse = 1;
    if (setsockopt(sock_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        PrintUDP("Failed to set SO_REUSEADDR");
        close();
        return Error::IO_ERROR;
    }
    
    // Set receive buffer size
    int rcvbuf = static_cast<int>(cfg_.buffer_size);
    if (setsockopt(sock_fd_, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)) < 0) {
        PrintUDP("Failed to set receive buffer size");
    }
    
    // Set non-blocking for poll with timeout
    int flags = fcntl(sock_fd_, F_GETFL, 0);
    if (flags < 0 || fcntl(sock_fd_, F_SETFL, flags | O_NONBLOCK) < 0) {
        PrintUDP("Failed to set non-blocking mode");
        close();
        return Error::IO_ERROR;
    }
    
    return Error::OK;
}

Error UDPTransport::setup_multicast() {
    if (cfg_.multicast_group.empty()) {
        return Error::OK;  // Unicast mode
    }
    
    struct ip_mreq mreq;
    memset(&mreq, 0, sizeof(mreq));
    
    // Set multicast group address
    if (inet_pton(AF_INET, cfg_.multicast_group.c_str(), &mreq.imr_multiaddr) <= 0) {
        PrintUDP("Invalid multicast group address: " + cfg_.multicast_group);
        return Error::INVALID_CONFIG;
    }
    
    // Set interface address
    if (cfg_.bind_address.empty() || cfg_.bind_address == "0.0.0.0") {
        mreq.imr_interface.s_addr = htonl(INADDR_ANY);
    } else {
        if (inet_pton(AF_INET, cfg_.bind_address.c_str(), &mreq.imr_interface) <= 0) {
            PrintUDP("Invalid bind address: " + cfg_.bind_address);
            return Error::INVALID_CONFIG;
        }
    }
    
    // Join multicast group
    if (setsockopt(sock_fd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        PrintUDP("Failed to join multicast group: " + cfg_.multicast_group);
        return Error::IO_ERROR;
    }
    
    // Set multicast TTL for sender
    if (cfg_.is_creator) {
        unsigned char ttl = static_cast<unsigned char>(cfg_.ttl);
        if (setsockopt(sock_fd_, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl)) < 0) {
            PrintUDP("Failed to set multicast TTL");
        }
        
        // Set loopback
        unsigned char loop = cfg_.multicast_loopback ? 1 : 0;
        if (setsockopt(sock_fd_, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop)) < 0) {
            PrintUDP("Failed to set multicast loopback");
        }
    }
    
    PrintUDP("Joined multicast group: " + cfg_.multicast_group);
    return Error::OK;
}

Error UDPTransport::open() {
    if (open_) {
        return Error::OK;
    }
    
    PrintUDP("Opening transport...");
    
    Error err = setup_socket();
    if (err != Error::OK) {
        return err;
    }
    
    // Setup bind address for receiver
    memset(&bind_addr_, 0, sizeof(bind_addr_));
    bind_addr_.sin_family = AF_INET;
    bind_addr_.sin_port = htons(cfg_.port);
    
    if (cfg_.bind_address.empty() || cfg_.bind_address == "0.0.0.0") {
        bind_addr_.sin_addr.s_addr = htonl(INADDR_ANY);
    } else {
        if (inet_pton(AF_INET, cfg_.bind_address.c_str(), &bind_addr_.sin_addr) <= 0) {
            PrintUDP("Invalid bind address: " + cfg_.bind_address);
            close();
            return Error::INVALID_CONFIG;
        }
    }
    
    // Bind socket (receivers need to bind, senders might not)
    if (!cfg_.is_creator) {
        if (bind(sock_fd_, (struct sockaddr*)&bind_addr_, sizeof(bind_addr_)) < 0) {
            PrintUDP("Failed to bind to port " + std::to_string(cfg_.port));
            close();
            return Error::IO_ERROR;
        }
        PrintUDP("Bound to port " + std::to_string(cfg_.port));
        
        // Setup multicast for receiver
        err = setup_multicast();
        if (err != Error::OK) {
            close();
            return err;
        }
    }
    
    // Setup send address for publisher
    memset(&send_addr_, 0, sizeof(send_addr_));
    send_addr_.sin_family = AF_INET;
    send_addr_.sin_port = htons(cfg_.port);
    
    if (cfg_.is_creator) {
        // Sender needs destination address
        if (!cfg_.multicast_group.empty()) {
            // Multicast destination
            if (inet_pton(AF_INET, cfg_.multicast_group.c_str(), &send_addr_.sin_addr) <= 0) {
                PrintUDP("Invalid multicast address: " + cfg_.multicast_group);
                close();
                return Error::INVALID_CONFIG;
            }
            PrintUDP("Multicast sender configured for " + cfg_.multicast_group + ":" + std::to_string(cfg_.port));
        } else {
            // Unicast destination - for testing on same machine, use localhost
            send_addr_.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            PrintUDP("Unicast sender configured for localhost:" + std::to_string(cfg_.port));
        }
        
        // Setup multicast for sender
        err = setup_multicast();
        if (err != Error::OK) {
            close();
            return err;
        }
    }
    
    open_ = true;
    is_active_ = true;
    subRunning_ = true;
    PrintUDP("Transport opened successfully");
    return Error::OK;
}

Error UDPTransport::close() {
    PrintUDP("Closing transport");
    subRunning_ = false;
    
    if (!open_) {
        return Error::OK;
    }
    
    if (sock_fd_ >= 0) {
        ::close(sock_fd_);
        sock_fd_ = -1;
    }
    
    open_ = false;
    is_active_ = false;
    return Error::OK;
}

bool UDPTransport::try_reconnect() {
    std::lock_guard<std::mutex> lk(reconnect_mtx_);
    if (subRunning_ == false) {
        return false;
    }
    
    PrintUDP("Attempting reconnect...");
    
    // Close existing socket
    if (sock_fd_ >= 0) {
        ::close(sock_fd_);
        sock_fd_ = -1;
    }
    open_ = false;
    
    // Retry opening
    auto retry_interval = std::chrono::milliseconds(cfg_.reconnect_retry_ms);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    
    while (subRunning_ && std::chrono::steady_clock::now() < deadline) {
        if (open() == Error::OK) {
            PrintUDP("Reconnected successfully");
            return true;
        }
        
        PrintUDP("Reconnect failed, retrying in " + std::to_string(cfg_.reconnect_retry_ms) + "ms");
        auto sleep_until = std::chrono::steady_clock::now() + retry_interval;
        while (subRunning_ && std::chrono::steady_clock::now() < sleep_until) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    
    PrintUDP("Reconnect failed after timeout");
    return false;
}

bool UDPTransport::is_open() const { 
    return open_.load(); 
}

Error UDPTransport::send_unicast(const Message& msg) {
    Bytes serialized = msg.serialize();
    
    ssize_t sent = sendto(sock_fd_, 
                          serialized.data(), 
                          serialized.size(),
                          0,
                          (struct sockaddr*)&send_addr_,
                          sizeof(send_addr_));
    
    if (sent < 0) {
        PrintUDP("Send failed");
        return Error::IO_ERROR;
    }
    
    if (static_cast<size_t>(sent) != serialized.size()) {
        PrintUDP("Partial send: " + std::to_string(sent) + " of " + std::to_string(serialized.size()));
        return Error::IO_ERROR;
    }
    
    return Error::OK;
}

Error UDPTransport::send_multicast(const Message& msg) {
    Bytes serialized = msg.serialize();
    
    ssize_t sent = sendto(sock_fd_,
                          serialized.data(),
                          serialized.size(),
                          0,
                          (struct sockaddr*)&send_addr_,
                          sizeof(send_addr_));
    
    if (sent < 0) {
        PrintUDP("Multicast send failed");
        return Error::IO_ERROR;
    }
    
    return Error::OK;
}

Error UDPTransport::send(const Message& msg) {
    if (!open_) {
        if (!try_reconnect()) {
            return Error::NOT_CONNECTED;
        }
    }
    
    if (cfg_.multicast_group.empty()) {
        return send_unicast(msg);
    } else {
        return send_multicast(msg);
    }
}

Error UDPTransport::poll(MessageCallback cb, int timeout_ms) {
        // PrintUDP("Poll opened successfully");

    
    if (!open_ || sock_fd_ < 0) {
        if (!try_reconnect()) {
            return Error::NOT_CONNECTED;
        }
        return Error::OK;
    }
    
    // Setup for select/poll with timeout
    fd_set read_fds;
    FD_ZERO(&read_fds);
    FD_SET(sock_fd_, &read_fds);
    
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    
    int ready = select(sock_fd_ + 1, &read_fds, nullptr, nullptr, 
                       timeout_ms >= 0 ? &tv : nullptr);
    
    if (ready < 0) {
        if (errno == EINTR) {
            return Error::OK;
        }
        PrintUDP("Select error");
        return Error::IO_ERROR;
    }
    
    if (ready == 0) {
        return Error::OK;  // Timeout
    }
    
    // Receive data
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);
    
    ssize_t received = recvfrom(sock_fd_,
                                recv_buffer_.data(),
                                recv_buffer_.size(),
                                0,
                                (struct sockaddr*)&from_addr,
                                &from_len);
    
    if (received < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return Error::OK;
        }
        PrintUDP("Receive failed");
        return Error::IO_ERROR;
    }
    
    if (received < static_cast<ssize_t>(sizeof(MessageHeader))) {
        PrintUDP("Received packet too small: " + std::to_string(received));
        return Error::OK;
    }
    
    // Deserialize and dispatch
    try {
        Message msg = Message::deserialize(recv_buffer_.data(), static_cast<size_t>(received));
        if (cb) {
            cb(msg);
        }
    } catch (const std::exception& e) {
        PrintUDP("Deserialization error: " + std::string(e.what()));
        return Error::OK;
    }
    
    return Error::OK;
}

} // namespace commframe