#pragma once
/// ── Flash Communication Framework v2 ── public API ───────────────────────────
///
///  Single-header include for all public Flash components.
///
///  Quick-start (CRTP node):
///
///    class MyNode : public flash::FlashNode<MyNode> {
///    public:
///        MyNode() : FlashNode("my_node") {}
///        void on_init() {
///            declare_pub<double>("/temp", flash::Scope::LocalIPC);
///            declare_sub<double>("/temp",
///                [](double v, const flash::Message&){ /* ... */ });
///        }
///        void on_tick() { pub<double>("/temp").publish(23.5); }
///    };
///    int main() { MyNode n; n.spin(); }

#include "flash/types.hpp"
#include "flash/mmap_channel.hpp"
#include "flash/tcp_transport.hpp"
#include "flash/topic_registry.hpp"
#include "flash/priority_dispatcher.hpp"
#include "flash/process_discovery.hpp"
#include "flash/stats.hpp"
#include "flash/router.hpp"
#include "flash/pub_sub.hpp"
#include "flash/serialiser.hpp"
#include "flash/node.hpp"
#include "flash/latency_timer.hpp"