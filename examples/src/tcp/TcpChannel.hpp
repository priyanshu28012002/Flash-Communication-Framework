#pragma once

// ─────────────────────────────────────────────────────────────────
//  TcpChannel.hpp
//
//  Wraps commframe Node + TcpTransport for SensorData.
//  Include in BOTH sender (server) and receiver (client).
//
//  Key difference from MMAP and UDP:
//    - TCP is CONNECTION-ORIENTED — sender must start first
//    - Sender  = server  (binds port, accepts connections)
//    - Receiver = client (connects to server IP:port)
//    - Reliable, ordered delivery — no data loss
//    - Works across machines and subnets (unlike broadcast UDP)
//    - No own-message filter needed (no loopback problem)
//
//  Sender (server) usage:
//    TcpChannel ch(TcpChannel::Mode::SERVER, 1, "tcp_sender");
//    ch.start();            // binds port, waits for client
//    ch.send(data);         // sends to all connected clients
//
//  Receiver (client) usage:
//    TcpChannel ch(TcpChannel::Mode::CLIENT, 2, "tcp_receiver");
//    ch.set_server_ip("127.0.0.1");   // where is the server?
//    ch.start();            // connects to server
//    ch.subscribe(on_sensor_data);
// ─────────────────────────────────────────────────────────────────

#include "commframe.hpp"
#include "shared_types.hpp"
#include <cstring>
#include <stdexcept>
#include <iostream>
#include <string>

class TcpChannel
{
public:
    // ── Mode ──────────────────────────────────────────────────────
    enum class Mode { SERVER, CLIENT };

    // ── Network config ────────────────────────────────────────────
    static constexpr uint16_t PORT = 9200;   // change if in use

    // ── Packet size check ─────────────────────────────────────────
    //  TCP has no datagram size limit but we document what we send
    static constexpr size_t PACKET_SIZE =
          sizeof(commframe::MessageHeader)   // 28 bytes
        + sizeof(SensorData);               // 64 bytes = 92 total

    // ── Construction ──────────────────────────────────────────────
    explicit TcpChannel(Mode mode,
                        uint32_t    node_id   = 1,
                        const char* node_name = "tcp_node")
        : mode_(mode)
        , node_(node_id, node_name)
        , server_ip_("127.0.0.1")
    {
        commframe::TcpConfig cfg;
        cfg.port      = PORT;
        cfg.is_server = (mode_ == Mode::SERVER);
        cfg.nodelay   = true;      // disable Nagle — send immediately
        cfg.keepalive = true;      // detect dead connections
        cfg.host      = server_ip_;
        cfg.opts.connect_timeout = std::chrono::milliseconds(5000);

        node_.add_transport(
            std::make_shared<commframe::TcpTransport>(cfg)
        );
    }

    // ── Server IP (client mode only) ──────────────────────────────
    //  Call BEFORE start().
    //  Default is "127.0.0.1" (same machine).
    //  Change to the server machine's IP for cross-machine use.
    void set_server_ip(const std::string& ip)
    {
        server_ip_ = ip;
    }

    // ── Lifecycle ─────────────────────────────────────────────────
    void start()
    {
        if (node_.start() != commframe::Error::OK) {
            if (mode_ == Mode::SERVER)
                throw std::runtime_error(
                    "TcpChannel: server failed to bind port "
                    + std::to_string(PORT));
            else
                throw std::runtime_error(
                    "TcpChannel: client failed to connect to "
                    + server_ip_ + ":" + std::to_string(PORT)
                    + "  — is the server running?");
        }
        print_config();
    }

    void stop() { node_.stop(); }

    // ── Sender API (server mode) ──────────────────────────────────
    //  Sends to ALL currently connected clients
    commframe::Error send(const SensorData& data)
    {
        return node_.publish(
            Topics::SENSOR_DATA,
            &data,
            sizeof(SensorData),
            0,                               // dst=0 → all clients
            commframe::Priority::NORMAL,
            commframe::TransportKind::TCP
        );
    }

    // ── Receiver API (client mode) ────────────────────────────────
    //  Pass a plain free function: void fn(const commframe::Message&)
    uint32_t subscribe(commframe::MessageCallback cb)
    {
        return node_.subscribe(Topics::SENSOR_DATA, cb);
    }

    void unsubscribe(uint32_t sub_id)
    {
        node_.unsubscribe(sub_id);
    }

    // ── Helper: decode raw Message → SensorData ───────────────────
    static bool decode(const commframe::Message& msg, SensorData& out)
    {
        if (msg.payload.size() != sizeof(SensorData))
            return false;
        std::memcpy(&out, msg.payload.data(), sizeof(SensorData));
        return true;
    }

    Mode        mode()    const { return mode_; }
    uint32_t    node_id() const { return node_.id(); }

private:
    Mode            mode_;
    commframe::Node node_;
    std::string     server_ip_;

    void print_config() const
    {
        if (mode_ == Mode::SERVER)
            std::cout << "[TcpChannel] mode       = SERVER\n"
                      << "[TcpChannel] listening  = 0.0.0.0:" << PORT << "\n";
        else
            std::cout << "[TcpChannel] mode       = CLIENT\n"
                      << "[TcpChannel] connecting = "
                      << server_ip_ << ":" << PORT << "\n";

        std::cout << "[TcpChannel] node_id    = " << node_.id()   << "\n"
                  << "[TcpChannel] packet     = " << PACKET_SIZE  << " bytes"
                  << " (header=" << sizeof(commframe::MessageHeader)
                  << " + data=" << sizeof(SensorData) << ")\n\n";
    }
};
