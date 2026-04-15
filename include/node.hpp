#pragma once

#include "broker.hpp"
#include "message.hpp"
#include "types.hpp"
#include <string>
#include <memory>
#include "mmap_transport.hpp"



namespace commframe
{

    // ─────────────────────────────────────────────
    //  Node  – high-level user API
    //
    //  Each process / component creates one Node.
    //  Node owns a Broker and provides ergonomic
    //  publish / subscribe / request-reply helpers.
    //
    //  Example:
    //    commframe::Node node(42 /*id*/, "sensor_proc");
    //    node.add_transport(std::make_shared<MmapTransport>(cfg));
    //    node.start();
    //    node.subscribe(TOPIC_SENSOR, [](auto& m){ ... });
    //    node.publish(TOPIC_CMD, "start");
    // ─────────────────────────────────────────────
    class Node
    {
    public:
        Node(NodeId id, std::string name);
        ~Node();

        NodeId id() const { return id_; }
        const std::string &name() const { return name_; }

        // ── Transport helpers ─────────────────────
        void add_transport(std::shared_ptr<ITransport> t);

        // ── Lifecycle ─────────────────────────────
        Error start( MmapConfig cfg);
        Error stop();

        // ── Publish ───────────────────────────────

        /// Publish raw bytes on topic to optional dst (0 = broadcast)
        Error publish(TopicId topic, const void *data, size_t len,
                      NodeId dst = 0,
                      Priority prio = Priority::NORMAL,
                      TransportKind tk = TransportKind::MMAP);

        /// Publish string payload
        Error publish(TopicId topic, const std::string &text,
                      NodeId dst = 0,
                      Priority prio = Priority::NORMAL,
                      TransportKind tk = TransportKind::MMAP);

        /// Publish pre-built message
        Error publish(Message msg);

        // ── Subscribe ─────────────────────────────
        uint32_t subscribe(TopicId topic, MessageCallback cb);
        void unsubscribe(uint32_t sub_id);

        // ── Direct access to broker ───────────────
        Broker &broker() { return broker_; }
        int transport_count();

    private:
        NodeId id_;
        std::string name_;
        Broker broker_;
    };

} // namespace commframe
