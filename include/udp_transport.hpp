#pragma once

#include "transport.hpp"
#include <string>
#include <atomic>

namespace commframe {

// ─────────────────────────────────────────────
//  UdpConfig
// ─────────────────────────────────────────────
struct UdpConfig {
    std::string bind_addr    { "0.0.0.0"         };
    uint16_t    bind_port    { 9001               };
    std::string target_addr  { "255.255.255.255"  };  ///< broadcast or multicast
    uint16_t    target_port  { 9001               };
    bool        enable_bcast { true               };   ///< SO_BROADCAST
    std::string mcast_group  { ""                 };   ///< if set, join multicast group
    std::string iface        { ""                 };   ///< bind interface (optional)
    int         ttl          { 1                  };   ///< multicast TTL
    int         recv_buf_size{ 2 * 1024 * 1024    };
};

// ─────────────────────────────────────────────
//  UdpTransport
//
//  Supports:
//    - Directed unicast
//    - Subnet broadcast  (255.255.255.255 or x.x.x.255)
//    - IP multicast group join + send
// ─────────────────────────────────────────────
class UdpTransport : public ITransport {
public:
    explicit UdpTransport(UdpConfig cfg);
    ~UdpTransport() override;

    Error open()  override;
    Error close() override;
    Error send(const Message& msg) override;
    Error poll(MessageCallback cb, int timeout_ms = 0) override;
    bool  is_open()  const override;
    const char* name()  const override { return "udp"; }
    TransportKind kind() const override { return TransportKind::UDP; }

    /// Send to an explicit target (overrides config target_addr/port)
    Error send_to(const std::string& addr, uint16_t port, const Message& msg);

private:
    UdpConfig         cfg_;
    int               sock_fd_ { -1    };
    std::atomic<bool> open_    { false };

    Error join_multicast();
};

} // namespace commframe
