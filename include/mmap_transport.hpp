#pragma once

#include "transport.hpp"
#include "message.hpp"
#include <string>
#include <iostream>

#include <cstddef>

namespace commframe {

// ─────────────────────────────────────────────
//  MmapTransport – shared memory ring-buffer IPC
//
//  Two processes share a POSIX shared memory segment.
//  Layout:
//    [MmapHeader][ring-buffer slots…]
//
//  Each slot: [uint32_t len][raw Message bytes…]
//  Writer advances write_idx, reader advances read_idx.
//  Lock-free via atomic indices (single-producer / single-consumer).
// ─────────────────────────────────────────────
struct MmapConfig {
    std::string shm_name   { "/commframe_default"  }; ///< POSIX shm name
    size_t      shm_size   { 4 * 1024 * 1024       }; ///< total segment bytes (default 4 MB)
    uint32_t    slot_count { 256                   }; ///< ring-buffer slots
    bool        is_creator { true                  }; ///< true = create, false = attach
    bool        append     { true                  };
    size_t      msg_size   {4 * 1024 * 1024        };
    int         node_id    {99                     };
    std::string node_name  {"Null"                 };

    
};

class MmapTransport : public ITransport {
public:
    // Internal control block (defined in .cpp) — must be public for static_assert
    struct MmapControlBlock;

    explicit MmapTransport(MmapConfig cfg);
    ~MmapTransport() override;

    Error open()  override;
    Error close() override;
    Error send(const Message& msg) override;
    Error poll(MessageCallback cb, int timeout_ms = 0) override;
    bool  is_open()  const override;
    const char* name()  const override { return "mmap"; }
    TransportKind kind() const override { return TransportKind::MMAP; }

private:
    MmapConfig  cfg_;
    void*       shm_ptr_  { nullptr };
    int         shm_fd_   { -1      };
    bool        open_     { false   };

    // Internal helpers
    MmapControlBlock* ctrl() const;
    uint8_t*          data_base() const;
    size_t            slot_capacity() const;
};

} // namespace commframe