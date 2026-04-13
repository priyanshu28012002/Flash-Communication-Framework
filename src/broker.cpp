#include "broker.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>

namespace commframe {

Broker::Broker()  = default;
Broker::~Broker() { stop(); }


void Broker::add_transport(std::shared_ptr<ITransport> t) {
    std::lock_guard<std::mutex> lk(trans_mtx_);
    transports_.push_back(std::move(t));
}

void Broker::remove_transport(TransportKind kind) {
    std::lock_guard<std::mutex> lk(trans_mtx_);
    transports_.erase(
        std::remove_if(transports_.begin(), transports_.end(),
            [kind](const auto& t){ return t->kind() == kind; }),
        transports_.end());
}

std::shared_ptr<ITransport> Broker::get_transport(TransportKind kind) const {
    std::lock_guard<std::mutex> lk(trans_mtx_);
    for (auto& t : transports_)
        if (t->kind() == kind) return t;
    return nullptr;
}


Error Broker::start() {
    if (running_) return Error::OK;

    // Step 1 — open every transport (bind sockets, map SHM, open TTY …)
    {
        std::lock_guard<std::mutex> lk(trans_mtx_);
        for (auto& t : transports_) {
            Error e = t->open();
            if (e != Error::OK) return e;   // abort on first failure
        }
    }

    // Step 2 — mark as running BEFORE spawning threads so poll_loop_for()
    //           sees running_ == true from the very first iteration
    running_ = true;

    // Step 3 — one dedicated thread per transport
    //
    //   WHY one thread per transport?
    //   If all transports shared one poll thread (old design), a slow TCP
    //   recv() would stall MMAP and SERIAL.  With dedicated threads each
    //   transport blocks only on its own I/O and wakes exactly when data
    //   arrives, giving the lowest possible latency on every channel.
    {
        std::lock_guard<std::mutex> lk(trans_mtx_);
        for (auto& t : transports_) {
            // Capture t by value (shared_ptr copy) so the lambda owns a
            // reference and the transport stays alive for the thread lifetime
            poll_threads_.emplace_back([this, t]{
                poll_loop_for(t);
            });
        }
    }

    return Error::OK;
}

Error Broker::stop() {
    if (!running_) return Error::OK;

    // Signal all poll threads to exit their loops
    running_ = false;

    // Wait for every transport thread to finish cleanly.
    // Each thread's poll() has a 10 ms timeout so this returns quickly.
    for (auto& th : poll_threads_)
        if (th.joinable()) th.join();
    poll_threads_.clear();

    // Close all transports now that their threads are done
    std::lock_guard<std::mutex> lk(trans_mtx_);
    for (auto& t : transports_) t->close();

    return Error::OK;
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
void Broker::dispatch(const Message& msg) {
    std::lock_guard<std::mutex> lk(subs_mtx_);

    auto it = subs_.find(msg.header.topic);
    if (it == subs_.end()) {
        it = subs_.find(0);           // wildcard
        if (it == subs_.end()) return;
    }

    for (auto& [id, cb] : it->second)
        if (cb) cb(msg);
}

// ─────────────────────────────────────────────
//  publish()  –  send a message on the appropriate transport(s)
//
//  msg.header.transport == 0     → send on ALL transports
//  msg.header.transport == kind  → send only on that transport kind
// ─────────────────────────────────────────────
Error Broker::publish(Message msg) {
    if (!running_) return Error::NOT_CONNECTED;

    TransportKind target = static_cast<TransportKind>(msg.header.transport);

    // Snapshot the transport list so we don't hold the mutex during send()
    std::vector<std::shared_ptr<ITransport>> snap;
    {
        std::lock_guard<std::mutex> lk(trans_mtx_);
        snap = transports_;
    }

    for (auto& t : snap) {
        if (msg.header.transport == 0 || t->kind() == target) {
            // Stamp the actual transport kind into the header before sending
            msg.header.transport = static_cast<uint8_t>(t->kind());
            t->send(msg);
        }
    }
    return Error::OK;
}

// ─────────────────────────────────────────────
//  subscribe / unsubscribe
// ─────────────────────────────────────────────

uint32_t Broker::subscribe(TopicId topic, MessageCallback cb) {
    std::lock_guard<std::mutex> lk(subs_mtx_);
    uint32_t id = next_sub_id_++;
    subs_[topic].emplace_back(id, std::move(cb));
    return id;   // caller stores this to unsubscribe later
}


void Broker::unsubscribe(uint32_t sub_id) {
    std::lock_guard<std::mutex> lk(subs_mtx_);
    for (auto& [topic, vec] : subs_) {
        vec.erase(
            std::remove_if(vec.begin(), vec.end(),
                [sub_id](const auto& p){ return p.first == sub_id; }),
            vec.end());
    }
}

} // namespace commframe