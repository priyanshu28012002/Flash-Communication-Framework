#include "broker.hpp"
#include <algorithm>
#include <chrono>

namespace commframe {

Broker::Broker()  = default;
Broker::~Broker() { stop(); }

// ─────────────────────────────────────────────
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

// ─────────────────────────────────────────────
Error Broker::start() {
    if (running_) return Error::OK;

    // Open all transports
    {
        std::lock_guard<std::mutex> lk(trans_mtx_);
        for (auto& t : transports_) {
            Error e = t->open();
            if (e != Error::OK) return e;
        }
    }

    running_ = true;
    poll_thread_ = std::thread([this]{ poll_loop(); });
    return Error::OK;
}

Error Broker::stop() {
    if (!running_) return Error::OK;
    running_ = false;
    if (poll_thread_.joinable()) poll_thread_.join();

    std::lock_guard<std::mutex> lk(trans_mtx_);
    for (auto& t : transports_) t->close();
    return Error::OK;
}

// ─────────────────────────────────────────────
void Broker::poll_loop() {
    while (running_) {
        std::vector<std::shared_ptr<ITransport>> snap;
        {
            std::lock_guard<std::mutex> lk(trans_mtx_);
            snap = transports_;
        }
        for (auto& t : snap) {
            if (!t->is_open()) continue;
            t->poll([this](const Message& m){ dispatch(m); }, 0);
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
}

void Broker::dispatch(const Message& msg) {
    std::lock_guard<std::mutex> lk(subs_mtx_);
    auto it = subs_.find(msg.header.topic);
    if (it == subs_.end()) {
        // Also check wildcard topic 0
        it = subs_.find(0);
        if (it == subs_.end()) return;
    }
    for (auto& [id, cb] : it->second)
        if (cb) cb(msg);
}

// ─────────────────────────────────────────────
Error Broker::publish(Message msg) {
    if (!running_) return Error::NOT_CONNECTED;

    TransportKind target = static_cast<TransportKind>(msg.header.transport);

    std::vector<std::shared_ptr<ITransport>> snap;
    {
        std::lock_guard<std::mutex> lk(trans_mtx_);
        snap = transports_;
    }

    for (auto& t : snap) {
        if (msg.header.transport == 0 || t->kind() == target) {
            msg.header.transport = static_cast<uint8_t>(t->kind());
            t->send(msg);
        }
    }
    return Error::OK;
}

// ─────────────────────────────────────────────
uint32_t Broker::subscribe(TopicId topic, MessageCallback cb) {
    std::lock_guard<std::mutex> lk(subs_mtx_);
    uint32_t id = next_sub_id_++;
    subs_[topic].emplace_back(id, std::move(cb));
    return id;
}

void Broker::unsubscribe(uint32_t sub_id) {
    std::lock_guard<std::mutex> lk(subs_mtx_);
    for (auto& [topic, vec] : subs_) {
        vec.erase(std::remove_if(vec.begin(), vec.end(),
            [sub_id](const auto& p){ return p.first == sub_id; }),
            vec.end());
    }
}

} // namespace commframe
