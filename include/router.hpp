#pragma once

#include "types.hpp"
#include "mmap_channel.hpp"
#include "tcp_transport.hpp"
#include "topic_registry.hpp"
#include "priority_dispatcher.hpp"
#include "process_discovery.hpp"
#include "stats.hpp"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace flash {

// ─── RouterConfig ─────────────────────────────────────────────────────────────
struct RouterConfig {
    std::string process_name      = "flash_process";
    uint16_t    server_port       = 7400;
    bool        auto_start_server = true;
    bool        enable_stats      = true;
    bool        strict_types      = true;  ///< reject publishes that violate declared type
};

// ─── Router ───────────────────────────────────────────────────────────────────
/// Central routing table. One Router instance per process.
class Router {
public:
    explicit Router(RouterConfig cfg = {});
    ~Router() noexcept;

    Router(const Router&)            = delete;
    Router& operator=(const Router&) = delete;

    // ── Topic declaration ──────────────────────────────────────────────────

    /// Declare a topic with full metadata. Must be done before publish/subscribe.
    void declare_topic(TopicInfo info, TopicRoute route);

    /// Convenience overload – infers TopicInfo from route + value_type.
    void declare_topic(TopicRoute route, TopicValueType vtype,
                       std::string description = {});

    // ── Publishing ─────────────────────────────────────────────────────────

    /// Publish a message. Dispatched via PriorityDispatcher.
    /// Returns false if topic unknown or type mismatch (strict mode).
    bool publish(Message msg);

    // ── Subscribing ────────────────────────────────────────────────────────

    using SubCallback = std::function<void(const Message&)>;

    /// Subscribe to a topic.
    /// Callbacks invoked from drain thread (network) or poll() (IPC).
    void subscribe(const std::string& topic, SubCallback cb);

    /// Poll IPC channels; dispatch messages to subscribers.
    void poll();

    // ── Accessors ──────────────────────────────────────────────────────────

    TopicRegistry&        registry()  noexcept { return registry_; }
    const TopicRegistry&  registry()  const noexcept { return registry_; }

    StatsCollector&       stats()     noexcept { return stats_; }
    const StatsCollector& stats()     const noexcept { return stats_; }

    ProcessDiscovery*     discovery()       noexcept { return discovery_.get(); }
    const ProcessDiscovery* discovery() const noexcept { return discovery_.get(); }

private:
    struct RouteEntry {
        TopicRoute                   route;
        std::shared_ptr<MmapChannel> ipc_tx;
        std::shared_ptr<TcpClient>   net_client;
    };

    struct SubEntry {
        std::string                  topic;
        std::shared_ptr<MmapChannel> ipc_rx;
        SubCallback                  cb;
    };

    void dispatch_local  (RouteEntry& entry, const Message& msg);
    void dispatch_network(RouteEntry& entry, const Message& msg);
    void deliver_to_subs (const Message& msg);
    void do_dispatch     (Message msg);

    static std::string ipc_shm_name(const std::string& topic, Scope scope,
                                    const std::string& process_name);

    RouterConfig                             cfg_;
    TopicRegistry                            registry_;
    StatsCollector                           stats_;
    std::unique_ptr<ProcessDiscovery>        discovery_;
    std::unique_ptr<PriorityDispatcher>      dispatcher_;
    std::shared_ptr<TcpServer>               server_;

    mutable std::mutex                       routes_mutex_;
    std::map<std::string, RouteEntry>        routes_;

    mutable std::mutex                       subs_mutex_;
    std::vector<SubEntry>                    subscribers_;

    std::atomic<uint64_t>                    seq_{0};
};

} // namespace flash