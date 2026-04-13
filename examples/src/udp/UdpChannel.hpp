#pragma once

// ─────────────────────────────────────────────────────────────────
//  UdpChannel.hpp
//
//  Wraps commframe Node + UdpTransport for SensorData.
//  Include in BOTH sender and receiver — same file, same config.
//
//  Key difference from MmapChannel:
//    - No is_creator — both sides are fully symmetric
//    - Both sides can start in any order
//    - Messages travel over the network (or loopback on same machine)
//    - Max payload = UDP_MAX = 65507 bytes (SensorData is 64 bytes, fine)
//
//  Sender usage:
//    UdpChannel ch;
//    ch.start();
//    ch.send(data);            // broadcasts to all on same subnet
//
//  Receiver usage:
//    UdpChannel ch;
//    ch.start();
//    ch.subscribe(on_sensor_data);
// ─────────────────────────────────────────────────────────────────

#include "commframe.hpp"
#include "shared_types.hpp"
#include <cstring>
#include <stdexcept>
#include <iostream>

class UdpChannel
{
public:
    // ── Network config ────────────────────────────────────────────
    //  All nodes on the same subnet share these values.
    //  Change BIND_PORT if another service is using 9100.
    static constexpr uint16_t    BIND_PORT     = 9100;
    static constexpr const char* BROADCAST_IP  = "255.255.255.255";
    static constexpr const char* BIND_ADDR     = "0.0.0.0";

    // ── Packet size sanity check ──────────────────────────────────
    //  One UDP datagram = MessageHeader(28) + SensorData(N)
    //  Must stay below 65507 bytes (UDP max payload)
    static constexpr size_t PACKET_SIZE =
          sizeof(commframe::MessageHeader)
        + sizeof(SensorData);

    static_assert(PACKET_SIZE < 65507,
        "SensorData too large for a single UDP datagram");

    // ── Construction ──────────────────────────────────────────────
    //  node_id: unique per machine on the subnet (sender=1, receiver=2, etc.)
    explicit UdpChannel(uint32_t node_id = 1,
                        const char* node_name = "udp_node")
        : node_(node_id, node_name)
    {
        commframe::UdpConfig cfg;
        cfg.bind_addr    = BIND_ADDR;
        cfg.bind_port    = BIND_PORT;
        cfg.target_addr  = BROADCAST_IP;
        cfg.target_port  = BIND_PORT;
        cfg.enable_bcast = true;            // SO_BROADCAST

        node_.add_transport(
            std::make_shared<commframe::UdpTransport>(cfg)
        );
    }

    // ── Lifecycle ─────────────────────────────────────────────────
    void start()
    {
        if (node_.start() != commframe::Error::OK)
            throw std::runtime_error(
                "UdpChannel: failed to bind UDP socket on port "
                + std::to_string(BIND_PORT)
                + " — is another process using this port?"
            );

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
            0,                                  // dst=0 → broadcast
            commframe::Priority::NORMAL,
            commframe::TransportKind::UDP
        );
    }

    // ── Receiver API ──────────────────────────────────────────────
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
    //  Returns false if sizes do not match (struct changed on one side)
    static bool decode(const commframe::Message& msg, SensorData& out)
    {
        if (msg.payload.size() != sizeof(SensorData))
            return false;
        std::memcpy(&out, msg.payload.data(), sizeof(SensorData));
        return true;
    }

    uint32_t node_id() const { return node_.id(); }

private:
    commframe::Node node_;

    void print_config() const
    {
        std::cout << "[UdpChannel] node_id    = " << node_.id()   << "\n"
                  << "[UdpChannel] bind       = "
                  << BIND_ADDR << ":" << BIND_PORT                << "\n"
                  << "[UdpChannel] broadcast  = "
                  << BROADCAST_IP << ":" << BIND_PORT             << "\n"
                  << "[UdpChannel] packet     = "
                  << PACKET_SIZE << " bytes"
                  << " (SensorData=" << sizeof(SensorData)
                  << " + header=" << sizeof(commframe::MessageHeader)
                  << ")\n\n";
    }
};
