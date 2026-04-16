#include "broker.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include "mmap_transport.hpp"

constexpr bool terminalPrint = false;

void PrintBroker(std::string msg)
{
    if (terminalPrint)
    {
        std::cout << "[Broker] " << msg << std::endl;
    }
}

namespace commframe
{

    Broker::Broker()
    {
        // std::cout<<"Broker Is Construced" <<std::endl;
    }
    Broker::~Broker() { stop(); }

    int Broker::transport_count()
    {
        return transports_.size();
    }

    void Broker::add_transport(std::shared_ptr<ITransport> t)
    {
                PrintBroker("Add Transport");

        std::lock_guard<std::mutex> lk(trans_mtx_);
        transports_.push_back(std::move(t));
    }

    void Broker::remove_transport(TransportKind kind)
    {
        std::lock_guard<std::mutex> lk(trans_mtx_);
        transports_.erase(
            std::remove_if(transports_.begin(), transports_.end(),
                           [kind](const auto &t)
                           { return t->kind() == kind; }),
            transports_.end());
        // std::cout<<"Remove Transport to the Node "<<std::endl;
    }

    std::shared_ptr<ITransport> Broker::get_transport(TransportKind kind) const
    {
        std::lock_guard<std::mutex> lk(trans_mtx_);
        for (auto &t : transports_)
            if (t->kind() == kind)
                return t;
        return nullptr;
    }

    Error Broker::start()
    {
        PrintBroker("Start");

        // Prevent double start
        if (running_)
            return Error::OK;

        // ------------------------------------------------------------
        // Step 1 — Open all transports
        // Each transport initializes its own resource:
        //  - TCP → bind/connect
        //  - SHM → mmap
        //  - SERIAL → open tty
        // Abort immediately if any transport fails
        // ------------------------------------------------------------

        {
            std::lock_guard<std::mutex> lk(trans_mtx_);
            for (auto &t : transports_)
            {
                Error e = t->open();
                if (e != Error::OK)
                    return e;
            }
        }

        // ------------------------------------------------------------
        // Step 2 — Mark system as running
        // IMPORTANT:
        // This must be set BEFORE starting threads,
        // otherwise poll_loop_for() may exit immediately
        // ------------------------------------------------------------
        running_ = true;

        // ------------------------------------------------------------
        // Step 3 — Spawn one thread per transport
        //
        // Design rationale:
        // Each transport gets a dedicated thread to avoid blocking:
        //  - TCP blocking recv() does not affect SHM
        //  - SERIAL delays do not stall TCP
        //
        // This improves latency and isolation between channels
        // ------------------------------------------------------------

        createThreadForSubscriber();

        // std::cout << "Node Started" << std::endl;

        return Error::OK;
    }

    void Broker::createThreadForSubscriber()
    {
        PrintBroker("Create Thread For Subscriber");
        std::lock_guard<std::mutex> lk(trans_mtx_);

        for (auto &t : transports_)
        {
            // Create thread using member function instead of lambda
            // Pass shared_ptr<Transport> safely to thread

            PrintBroker("Looking for " + t->channel());

            if (!t->is_creator()&& !t->is_active())
            {
                poll_threads_.emplace_back(
                    &Broker::pollThreadEntry, // function pointer
                    this,                     // object instance
                    t                         // transport (shared_ptr copy)
                );
            }
        }
    }

    void Broker::pollThreadEntry(std::shared_ptr<ITransport> t)
    {
        // This function replaces the lambda:
        // [this, t] { poll_loop_for(t); }

        poll_loop_for(t);
    }

    // ─────────────────────────────────────────────
    //  Per-transport poll loop  (runs on its own thread)
    //
    //  Calls transport->poll() with a 10 ms blocking timeout.
    //
    //  10 ms is a deliberate balance:
    //    • Short enough that the thread notices running_==false within ~10 ms
    //      of stop() being called (clean shutdown, no hang)
    //    • Long enough that the thread sleeps in the kernel most of the time
    //      when there is no data, consuming near-zero CPU
    //    • For MMAP the ring-buffer has its own µs-level spin so latency is
    //      not affected by this outer timeout
    // ─────────────────────────────────────────────
    void Broker::poll_loop_for(std::shared_ptr<ITransport> t) {

        PrintBroker("Poll_loop_for");

        while (running_) {

            // Guard against a transport that failed to open or was closed
            // externally — sleep briefly and retry rather than tight-spinning
            if (!t->is_open()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }

            // Block here (up to 10 ms) waiting for data on THIS transport only.
            // When a message arrives the lambda fires dispatch() which routes
            // it to the correct topic subscribers.
            t->poll([this](const Message& m){ dispatch(m); }, /*timeout_ms=*/10);
        }
    }

    // Updated poll_loop_for in broker.cpp
    // void Broker::poll_loop_for(std::shared_ptr<ITransport> t)
    // {

    //     PrintBroker("Poll loop for " + t->channel());

    //     while (running_)
    //     {
    //         // If transport is closed, try to reconnect automatically
    //         if (!t->is_open())
    //         {
    //             PrintBroker("Transport closed, attempting auto-reconnect...");

    //             // // For mmap transport, try to reconnect
    //             // if (t->kind() == TransportKind::MMAP)
    //             // {
    //             //     auto mmap_transport = std::dynamic_pointer_cast<MmapTransport>(t);
    //             //     if (mmap_transport && mmap_transport->try_reconnect())
    //             //     {
    //             //         PrintBroker("Auto-reconnect successful!");
    //             //         continue; // Continue to poll with reconnected transport
    //             //     }
    //             //     else
    //             //     {
    //             //         // Reconnect failed, wait before retry
    //             //         std::this_thread::sleep_for(std::chrono::milliseconds(500));
    //             //         continue;
    //             //     }
    //             // }
    //             // else
    //             // {
    //             //     // For other transport types, just wait
    //             //     std::this_thread::sleep_for(std::chrono::milliseconds(5));
    //             //     continue;
    //             // }
    //         }

    //         // Block here waiting for data on THIS transport only.
    //         // t->poll([this](const Message &m)
    //         //         { dispatch(m); }, /*timeout_ms=*/10);
    //     }
    // }

    // ─────────────────────────────────────────────
    //  dispatch()  –  route an incoming message to subscribers
    //
    //  Called from poll_loop_for() which may run on ANY transport thread.
    //  The subs_mtx_ protects the subscriber map against concurrent access.
    //
    //  Lookup order:
    //    1. exact topic match
    //    2. wildcard topic 0  (receives every message on every topic)
    // ─────────────────────────────────────────────
    void Broker::dispatch(const Message &msg)
    {
        std::lock_guard<std::mutex> lk(subs_mtx_);

        auto it = subs_.find(msg.header.topic);
        if (it == subs_.end())
        {
            it = subs_.find(0); // wildcard
            if (it == subs_.end())
                return;
        }

        for (auto &[id, cb] : it->second)
            if (cb)
                cb(msg);
    }

    // ─────────────────────────────────────────────
    //  publish()  –  send a message on the appropriate transport(s)
    //
    //  msg.header.transport == 0     → send on ALL transports
    //  msg.header.transport == kind  → send only on that transport kind
    // ─────────────────────────────────────────────
    Error Broker::publish(Message msg)
    {

        // std::cout<<"Ready To Publish -> "<<msg.header.topic<<std::endl;
        if (!running_)
            return Error::NOT_CONNECTED;

        TransportKind target = static_cast<TransportKind>(msg.header.transport);

        // Snapshot the transport list so we don't hold the mutex during send()
        std::vector<std::shared_ptr<ITransport>> snap;
        {
            std::lock_guard<std::mutex> lk(trans_mtx_);
            snap = transports_;
        }

        int count = 0;
        for (auto &t : snap)
        {
            count++;
            if (msg.header.transport == 0 || t->kind() == target)
            {
                // Stamp the actual transport kind into the header before sending
                msg.header.transport = static_cast<uint8_t>(t->kind());
                t->send(msg);
            }
            // std::cout<<"t->send(msg) "<<count<<std::endl;
        }
        return Error::OK;
    }

    // ─────────────────────────────────────────────
    //  subscribe / unsubscribe
    // ─────────────────────────────────────────────

    uint32_t Broker::subscribe(TopicId topic, MessageCallback cb)
    {
        std::lock_guard<std::mutex> lk(subs_mtx_);
        uint32_t id = next_sub_id_++;
        subs_[topic].emplace_back(id, std::move(cb));
        return id; // caller stores this to unsubscribe later
    }

    Error Broker::stop()
    {
        if (!running_)
            return Error::OK;

        // Signal all poll threads to exit their loops
        running_ = false;

        // Wait for every transport thread to finish cleanly.
        // Each thread's poll() has a 10 ms timeout so this returns quickly.
        for (auto &th : poll_threads_)
            if (th.joinable())
                th.join();
        poll_threads_.clear();

        // Close all transports now that their threads are done
        std::lock_guard<std::mutex> lk(trans_mtx_);
        for (auto &t : transports_)
            t->close();
        std::cout << "Node Stoped" << std::endl;

        return Error::OK;
    }
    void Broker::unsubscribe(uint32_t sub_id)
    {
        std::lock_guard<std::mutex> lk(subs_mtx_);
        for (auto &[topic, vec] : subs_)
        {
            vec.erase(
                std::remove_if(vec.begin(), vec.end(),
                               [sub_id](const auto &p)
                               { return p.first == sub_id; }),
                vec.end());
        }
    }

} // namespace commframe