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
#include "mmap_transport.hpp"


namespace commframe
{
        class MmapTransport;  // Forward declaration


    struct Subscription
    {
        TopicId topic;
        MessageCallback callback;
    };

    // ─────────────────────────────────────────────
    //  Broker
    //
    //  Central message router:
    //    • Holds N transports (MMAP / TCP / UDP / SERIAL)
    //    • start() opens every transport then spawns ONE dedicated
    //      thread per transport — they block independently on their
    //      own I/O and never stall each other
    //    • Received messages are routed to topic subscribers
    //    • publish() sends on the matching transport kind,
    //      or on ALL transports when transport field == 0
    // ─────────────────────────────────────────────
    class Broker
    {
    public:
        Broker();
        ~Broker();

        // ── Transport management ──────────────────────────────────────────
        void add_transport(std::shared_ptr<ITransport> t);
        void remove_transport(TransportKind kind);
        std::shared_ptr<ITransport> get_transport(TransportKind kind) const;

        // ── Lifecycle ─────────────────────────────────────────────────────
        Error start(); ///< open all transports, spawn one thread per transport
        Error stop();  ///< signal threads to stop, join them, close transports

        // ── Publish ───────────────────────────────────────────────────────
        /// Send msg on the transport matching msg.header.transport,
        /// or on ALL transports if transport == 0.
        Error publish(Message msg);
        int transport_count();
        // ── Subscribe ─────────────────────────────────────────────────────
        /// Register a callback for messages on `topic`.
        /// Returns a subscription id — pass it to unsubscribe() to remove.
        /// Topic == 0 is a wildcard: receives every message on every topic.
        uint32_t subscribe(TopicId topic, MessageCallback cb);
        void unsubscribe(uint32_t sub_id);
        void pollThreadEntry(std::shared_ptr<ITransport> t);


        // ── Status ────────────────────────────────────────────────────────
        bool is_running() const { return running_.load(); }

    private:
        // ── Internal ──────────────────────────────────────────────────────

        /// Runs on one dedicated thread per transport.
        /// Blocks inside transport->poll() with a 10 ms timeout so it
        /// wakes quickly when running_ goes false (clean shutdown).
        void poll_loop_for(std::shared_ptr<ITransport> t);

        /// Route an incoming message to all matching topic subscribers.
        /// Called from poll_loop_for() — may fire from any transport thread.
        void dispatch(const Message &msg);

        // ── Transport list ────────────────────────────────────────────────
        std::vector<std::shared_ptr<ITransport>> transports_;
        mutable std::mutex trans_mtx_;

        // ── Subscriber map  topic → [(sub_id, callback), …] ──────────────
        std::unordered_map<TopicId,
                           std::vector<std::pair<uint32_t, MessageCallback>>>
            subs_;
        std::mutex subs_mtx_;
        uint32_t next_sub_id_{1};

        // ── One thread per transport (replaces the old single poll_thread_) ──
        std::vector<std::thread> poll_threads_;
        std::atomic<bool> running_{false};

        void createThreadForSubscriber();
    };

} // namespace commframe