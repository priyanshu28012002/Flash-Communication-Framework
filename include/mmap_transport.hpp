#pragma once

#include "transport.hpp"
#include <atomic>
#include <cstdint>
#include <string>
#include <memory>
#include <mutex>

namespace commframe
{

    struct MmapConfig
    {
        std::string shm_name{"/commframe_default"}; ///< POSIX shm name
        size_t shm_size{4 * 1024 * 1024};           ///< total segment bytes (default 4 MB)
        uint32_t slot_count{256};                   ///< ring-buffer slots
        bool is_creator{true};                      ///< true = create, false = attach
        bool append{true};
        size_t msg_size{4 * 1024 * 1024};
        int node_id{99};
        std::string node_name{"Null"};
        int reconnect_retry_ms{1000}; // Retry interval for reconnection
    };

    class MmapTransport : public ITransport
    {
    public:
        struct MmapControlBlock;

        explicit MmapTransport(MmapConfig cfg);
        ~MmapTransport() override;

        const char *name() const override { return "mmap"; }
        TransportKind kind() const override { return TransportKind::MMAP; }

        Error open() override;
        Error close() override;
        Error send(const Message &msg) override;
        Error poll(MessageCallback cb, int timeout_ms) override;
        bool is_open() const override;
        bool is_creator() override { return cfg_.is_creator; }
        bool is_active() override { return is_active_; }
        std::string channel() override { return cfg_.shm_name; }
        int count = 0;
        // in mmap_transport.hpp, private section:
        uint32_t cached_generation_{0};                           // what generation we connected to
        std::chrono::steady_clock::time_point last_dead_check_{}; // throttle kill() calls
        bool try_reconnect();

    private:
        bool is_creator_;
        bool is_active_ = false;

        MmapConfig cfg_;
        int shm_fd_{-1};
        void *shm_ptr_{nullptr};

        std::atomic<bool> open_{false};
        std::atomic<bool> publisher_dead_{false};
        pid_t cached_publisher_pid_{0};
        mutable std::mutex reconnect_mtx_;

        MmapControlBlock *ctrl() const;
        uint8_t *data_base() const;
        size_t slot_capacity() const;
    };

} // namespace commframe