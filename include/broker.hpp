#pragma once

#include "transport.hpp"
#include "message.hpp"
#include "types.hpp"
#include <unordered_map>
#include <vector>
#include <memory>
#include <mutex>
#include <thread>
#include <atomic>
#include <functional>

namespace commframe {

// ─────────────────────────────────────────────
//  Subscription handle
// ─────────────────────────────────────────────
struct Subscription {
    TopicId         topic;
    MessageCallback callback;
};

// ─────────────────────────────────────────────
//  Broker
//
//  Central message router:
//    • Holds N transports
//    • Background thread polls all transports
//    • Routes received messages to topic subscribers
//    • publish() sends a message on the appropriate
//      transport(s) based on dst_node or all
// ─────────────────────────────────────────────
class Broker {
public:
    Broker();
    ~Broker();

    // ── Transport management ──────────────────
    void add_transport(std::shared_ptr<ITransport> t);
    void remove_transport(TransportKind kind);
    std::shared_ptr<ITransport> get_transport(TransportKind kind) const;

    // ── Lifecycle ─────────────────────────────
    Error start();  ///< open all transports, start poll thread
    Error stop();   ///< stop poll thread, close all transports

    // ── Publish / Subscribe ───────────────────

    /// Send msg on the transport matching msg.header.transport,
    /// or on ALL transports if transport == 0.
    Error publish(Message msg);

    /// Subscribe to messages arriving on a given topic.
    /// Returns subscription id for unsubscribe.
    uint32_t subscribe(TopicId topic, MessageCallback cb);

    void unsubscribe(uint32_t sub_id);

    // ── Utilities ─────────────────────────────
    bool is_running() const { return running_.load(); }

private:
    void poll_loop();
    void dispatch(const Message& msg);

    std::vector<std::shared_ptr<ITransport>>      transports_;
    mutable std::mutex                            trans_mtx_;

    std::unordered_map<TopicId,
        std::vector<std::pair<uint32_t, MessageCallback>>> subs_;
    std::mutex                                    subs_mtx_;
    uint32_t                                      next_sub_id_ { 1 };

    std::thread                                   poll_thread_;
    std::atomic<bool>                             running_ { false };
};

} // namespace commframe
