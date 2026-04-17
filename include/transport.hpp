#pragma once

#include "types.hpp"
#include "message.hpp"
#include <atomic>

namespace commframe
{

    // ─────────────────────────────────────────────
    //  ITransport  – pure abstract base
    // ─────────────────────────────────────────────
    class ITransport
    {
    public:
        virtual ~ITransport() = default;

        /// Open / connect the transport
        virtual Error open() = 0;

        /// Close / disconnect
        virtual Error close() = 0;

        /// Send a message (non-blocking where possible)
        virtual Error send(const Message &msg) = 0;

        /// Poll for incoming messages, fires callback for each received msg.
        /// timeout_ms == 0  → non-blocking poll
        /// timeout_ms == -1 → block until data arrives
        virtual Error poll(MessageCallback cb, int timeout_ms = 0) = 0;

        /// Is the transport currently open/connected?
        virtual bool is_open() const = 0;

        /// Human-readable name for logging
        virtual const char *name() const = 0;
        /// Which kind is this?
        virtual TransportKind kind() const = 0;
        virtual bool try_reconnect() { return false; } // Default implementation
        virtual bool is_creator() = 0;
        virtual std::string channel() = 0;
        virtual bool is_active() = 0;
        std::atomic<bool> subRunning_{true};
    };

} // namespace commframe
