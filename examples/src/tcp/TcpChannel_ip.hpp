#pragma once

// ─────────────────────────────────────────────────────────────────
//  TcpChannel.hpp
//
//  Both source_ip and target_ip are set explicitly.
//
//  source_ip  = the machine THIS process runs on
//               → server binds to this IP
//               → client local address (logged only)
//
//  target_ip  = the machine we want to TALK TO
//               → server: "0.0.0.0" = accept from anyone
//               → client: IP of the server machine
//
//  ── Same machine testing (no args needed) ────────────────────
//
//    TcpChannel ch(TcpChannel::Mode::SERVER);   // uses 127.0.0.1
//    TcpChannel ch(TcpChannel::Mode::CLIENT);   // uses 127.0.0.1
//
//  ── Two real machines ─────────────────────────────────────────
//
//    Sender   on 169.254.118.118:
//      TcpChannel ch(TcpChannel::Mode::SERVER,
//                    "169.254.118.118",   // source = this machine
//                    "0.0.0.0",           // target = accept anyone
//                    1, "tcp_sender");
//
//    Receiver on 169.254.254.232:
//      TcpChannel ch(TcpChannel::Mode::CLIENT,
//                    "169.254.254.232",   // source = this machine
//                    "169.254.118.118",   // target = server machine
//                    2, "tcp_receiver");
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

    // ── Port ──────────────────────────────────────────────────────
    static constexpr uint16_t PORT = 9200;

    // ── Default IPs — loopback so same-machine test works ─────────
    static constexpr const char* DEFAULT_SOURCE_SERVER = "127.0.0.1";
    static constexpr const char* DEFAULT_TARGET_SERVER = "0.0.0.0";
    static constexpr const char* DEFAULT_SOURCE_CLIENT = "127.0.0.1";
    static constexpr const char* DEFAULT_TARGET_CLIENT = "127.0.0.1";

    // ── Packet size ───────────────────────────────────────────────
    static constexpr size_t PACKET_SIZE =
          sizeof(commframe::MessageHeader)
        + sizeof(SensorData);

    // ── Construction ──────────────────────────────────────────────
    //
    //  Pass "" (empty string) for source_ip / target_ip to use
    //  the loopback defaults — useful for same-machine testing.
    //
    TcpChannel(Mode        mode,
                        std::string source_ip = "",
                        std::string target_ip = "",
                        uint32_t    node_id   = 1,
                        const char* node_name = "tcp_node")
        : mode_ (mode)
        , node_ (node_id, node_name)
    {
        // ── Fill defaults for empty strings ───────────────────────
        if (mode_ == Mode::SERVER) {
            source_ip_ = source_ip.empty()
                         ? DEFAULT_SOURCE_SERVER   // "127.0.0.1"
                         : source_ip;
            target_ip_ = target_ip.empty()
                         ? DEFAULT_TARGET_SERVER   // "0.0.0.0"
                         : target_ip;
        } else {
            source_ip_ = source_ip.empty()
                         ? DEFAULT_SOURCE_CLIENT   // "127.0.0.1"
                         : source_ip;
            target_ip_ = target_ip.empty()
                         ? DEFAULT_TARGET_CLIENT   // "127.0.0.1"
                         : target_ip;
        }

        // ── Build TcpConfig ───────────────────────────────────────
        commframe::TcpConfig cfg;
        cfg.port      = PORT;
        cfg.nodelay   = true;
        cfg.keepalive = true;
        cfg.opts.connect_timeout = std::chrono::milliseconds(5000);

        if (mode_ == Mode::SERVER) {
            cfg.is_server = true;
            cfg.host      = source_ip_;   // bind to this IP
        } else {
            cfg.is_server = false;
            cfg.host      = target_ip_;   // connect to this IP
        }

        node_.add_transport(
            std::make_shared<commframe::TcpTransport>(cfg)
        );
    }

    // ── Lifecycle ─────────────────────────────────────────────────
    void start()
    {
        if (node_.start() != commframe::Error::OK) {
            if (mode_ == Mode::SERVER)
                throw std::runtime_error(
                    "TcpChannel SERVER: failed to bind "
                    + source_ip_ + ":" + std::to_string(PORT));
            else
                throw std::runtime_error(
                    "TcpChannel CLIENT: failed to connect to "
                    + target_ip_ + ":" + std::to_string(PORT)
                    + "  (is the server running?)");
        }
        print_config();
    }

    void stop() { node_.stop(); }

    // ── Sender API ────────────────────────────────────────────────
    commframe::Error send(const SensorData& data)
    {
        return node_.publish(
            Topics::SENSOR_DATA,
            &data,
            sizeof(SensorData),
            0,
            commframe::Priority::NORMAL,
            commframe::TransportKind::TCP
        );
    }

    // ── Receiver API ──────────────────────────────────────────────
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

    const std::string& source_ip() const { return source_ip_; }
    const std::string& target_ip() const { return target_ip_; }
    Mode               mode()      const { return mode_;       }
    uint32_t           node_id()   const { return node_.id();  }

private:
    Mode            mode_;
    std::string     source_ip_;
    std::string     target_ip_;
    commframe::Node node_;

    void print_config() const
    {
        std::cout << "[TcpChannel] mode      = "
                  << (mode_==Mode::SERVER ? "SERVER" : "CLIENT") << "\n"
                  << "[TcpChannel] source_ip = " << source_ip_   << "\n"
                  << "[TcpChannel] target_ip = " << target_ip_   << "\n"
                  << "[TcpChannel] port      = " << PORT          << "\n"
                  << "[TcpChannel] node_id   = " << node_.id()    << "\n"
                  << "[TcpChannel] packet    = " << PACKET_SIZE
                  << " bytes\n\n";
    }
};