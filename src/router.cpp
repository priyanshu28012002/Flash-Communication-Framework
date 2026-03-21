#include "flash/router.hpp"

#include <chrono>
#include <stdexcept>

namespace flash {

// ─── shm name helper ─────────────────────────────────────────────────────────
std::string Router::ipc_shm_name(const std::string& topic, Scope scope,
                                  const std::string& process_name) {
    std::string s = topic;
    for (char& c : s) if (c == '/') c = '_';
    std::string suffix;
    if (scope == Scope::LocalProcess)
        suffix = "_" + process_name;
    return "/flash" + s + suffix;
}

// ─── Ctor ─────────────────────────────────────────────────────────────────────
Router::Router(RouterConfig cfg)
    : cfg_(std::move(cfg))
{
    // Priority dispatcher → calls do_dispatch on drain thread
    dispatcher_ = std::make_unique<PriorityDispatcher>(
        [this](Message msg) { do_dispatch(std::move(msg)); });

    // Process discovery
    try {
        discovery_ = std::make_unique<ProcessDiscovery>(
            cfg_.process_name, cfg_.server_port);
    } catch (...) { /* degraded: no discovery */ }

    // TCP server
    if (cfg_.auto_start_server) {
        try {
            server_ = std::make_shared<TcpServer>(cfg_.server_port);
            server_->set_callback([this](const Message& msg) {
                deliver_to_subs(msg);
                if (cfg_.enable_stats)
                    stats_.record_rx(msg.topic, msg.topic.size() + 16);
            });
            server_->start();
        } catch (...) { /* degraded: no TCP server */ }
    }
}

Router::~Router() noexcept {
    if (dispatcher_) dispatcher_->stop();
    if (server_)     server_->stop();
}

// ─── declare_topic ───────────────────────────────────────────────────────────
void Router::declare_topic(TopicInfo info, TopicRoute route) {
    registry_.declare(info);

    RouteEntry entry;
    entry.route = route;

    switch (route.scope) {
        case Scope::LocalIPC:
        case Scope::LocalProcess: {
            std::string shm = ipc_shm_name(route.topic, route.scope, cfg_.process_name);
            entry.ipc_tx = std::make_shared<MmapChannel>(shm, /*create=*/true);
            break;
        }
        default: break;  // TCP client lazily created on first publish
    }

    std::lock_guard<std::mutex> lk(routes_mutex_);
    routes_.emplace(route.topic, std::move(entry));
}

void Router::declare_topic(TopicRoute route, TopicValueType vtype,
                            std::string description) {
    TopicInfo info;
    info.name        = route.topic;
    info.value_type  = vtype;
    info.scope       = route.scope;
    info.priority    = route.priority;
    info.description = std::move(description);
    declare_topic(std::move(info), std::move(route));
}

// ─── publish ─────────────────────────────────────────────────────────────────
bool Router::publish(Message msg) {
    // Type validation
    if (cfg_.strict_types) {
        std::string reason;
        if (!registry_.validate(msg, reason)) return false;
    }

    msg.seq = seq_.fetch_add(1, std::memory_order_relaxed);
    msg.timestamp = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch());

    dispatcher_->push(std::move(msg));
    return true;
}

// ─── do_dispatch (called from drain thread) ───────────────────────────────────
void Router::do_dispatch(Message msg) {
    std::lock_guard<std::mutex> lk(routes_mutex_);
    auto it = routes_.find(msg.topic);
    if (it == routes_.end()) {
        if (cfg_.enable_stats) stats_.record_drop(msg.topic);
        return;
    }

    RouteEntry& entry = it->second;
    switch (entry.route.scope) {
        case Scope::LocalIPC:
        case Scope::LocalProcess:
            dispatch_local(entry, msg);
            break;
        case Scope::NetworkGlobal:
        case Scope::NetworkProcess:
            dispatch_network(entry, msg);
            break;
    }

    if (cfg_.enable_stats)
        stats_.record_tx(msg.topic, msg.topic.size() + 16);

    // In-process delivery (all scopes)
    deliver_to_subs(msg);
}

// ─── dispatch_local ──────────────────────────────────────────────────────────
void Router::dispatch_local(RouteEntry& entry, const Message& msg) {
    if (entry.ipc_tx) entry.ipc_tx->write(msg);
}

// ─── dispatch_network ────────────────────────────────────────────────────────
void Router::dispatch_network(RouteEntry& entry, const Message& msg) {
    if (!entry.net_client) {
        const auto& r = entry.route;
        // If NetworkProcess → use declared remote host; else try discovery
        std::string host = r.remote_host;
        if (host.empty() && discovery_) {
            // broadcast: connect to each alive peer
            for (const auto& peer : discovery_->alive_peers()) {
                auto cli = std::make_shared<TcpClient>(
                    std::string(peer.host),
                    peer.tcp_port > 0 ? peer.tcp_port : cfg_.server_port);
                cli->connect();
                cli->send(msg);
            }
            return;
        }
        if (host.empty()) host = "127.0.0.1";
        uint16_t port = r.remote_port > 0 ? r.remote_port : cfg_.server_port;
        entry.net_client = std::make_shared<TcpClient>(host, port);
        entry.net_client->connect();
    }
    entry.net_client->send(msg);
}

// ─── subscribe ───────────────────────────────────────────────────────────────
void Router::subscribe(const std::string& topic, SubCallback cb) {
    SubEntry se;
    se.topic = topic;
    se.cb    = std::move(cb);

    {
        std::lock_guard<std::mutex> lk(routes_mutex_);
        auto it = routes_.find(topic);
        if (it != routes_.end()) {
            const auto& r = it->second.route;
            if (r.scope == Scope::LocalIPC || r.scope == Scope::LocalProcess) {
                std::string shm = ipc_shm_name(topic, r.scope, cfg_.process_name);
                try {
                    se.ipc_rx = std::make_shared<MmapChannel>(shm, /*create=*/false);
                } catch (...) {}
            }
        }
    }

    std::lock_guard<std::mutex> lk(subs_mutex_);
    subscribers_.push_back(std::move(se));
}

// ─── poll ────────────────────────────────────────────────────────────────────
void Router::poll() {
    std::lock_guard<std::mutex> lk(subs_mutex_);
    for (auto& sub : subscribers_) {
        if (!sub.ipc_rx) continue;
        Message msg;
        while (sub.ipc_rx->read(msg)) {
            if (cfg_.enable_stats)
                stats_.record_rx(msg.topic, msg.topic.size() + 16);
            if (sub.cb) sub.cb(msg);
        }
    }
}

// ─── deliver_to_subs ─────────────────────────────────────────────────────────
void Router::deliver_to_subs(const Message& msg) {
    std::lock_guard<std::mutex> lk(subs_mutex_);
    for (auto& sub : subscribers_) {
        if (sub.topic == msg.topic && sub.cb) sub.cb(msg);
    }
}

} // namespace flash