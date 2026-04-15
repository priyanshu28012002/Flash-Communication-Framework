#include "mmap_transport.hpp"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cstring>
#include <stdexcept>
#include <atomic>
#include <thread>
#include <chrono>
#include <iostream>

constexpr bool terminalPrint = false;

void Print(std::string msg)
{
    if (terminalPrint)
    {
        std::cout << msg << std::endl;
    }
}

namespace commframe
{

    // ─────────────────────────────────────────────
    //  Shared memory layout
    //
    //   [MmapControlBlock]           ← fixed size, at offset 0
    //   [slot_count × slot_bytes]    ← ring data area
    //
    //  Each slot = [uint32_t used][uint32_t msg_bytes][msg_bytes data]
    //  Aligned to 64 bytes for cache-line friendliness.
    // ─────────────────────────────────────────────

    struct alignas(64) MmapTransport::MmapControlBlock
    {
        uint32_t magic{0xCFBA5E01u};
        uint32_t slot_count{0};
        uint32_t slot_bytes{0};
        std::atomic<uint32_t> write_idx{0};
        std::atomic<uint32_t> read_idx{0};
        bool append{true};  // 1 byte
        uint8_t _pad[43]{}; // 43 bytes to reach 64 total
        // Total: 4+4+4+4+4+1+43 = 64 bytes
    };

    static_assert(sizeof(MmapTransport::MmapControlBlock) == 64,
                  "MmapControlBlock must be 64 bytes");

    // ─────────────────────────────────────────────

    MmapTransport::MmapTransport(MmapConfig cfg)
        : cfg_(std::move(cfg))
    {

        size_t SLOT_SIZE =
            8                                 
            + sizeof(commframe::MessageHeader) 
            + cfg_.msg_size;

        size_t SHM_SIZE =
            64                       
            + cfg_.slot_count * SLOT_SIZE; 

        cfg_.shm_size = SHM_SIZE;
        std::cout << "MmapTransport Is Construced  Shared Name -> " << cfg_.shm_name << " Shared Size -> " << cfg_.shm_size << std::endl;
    }

    MmapTransport::~MmapTransport()
    {
        close();
    }

    MmapTransport::MmapControlBlock *MmapTransport::ctrl() const
    {
        return reinterpret_cast<MmapControlBlock *>(shm_ptr_);
    }

    uint8_t *MmapTransport::data_base() const
    {
        return reinterpret_cast<uint8_t *>(shm_ptr_) + sizeof(MmapControlBlock);
    }

    size_t MmapTransport::slot_capacity() const
    {
        return (cfg_.shm_size - sizeof(MmapControlBlock)) / cfg_.slot_count;
    }

    Error MmapTransport::open()
    {

        Print("[MmapTransport] Open");
        if (open_)
            return Error::OK;

        int flags = cfg_.is_creator
                        ? (O_CREAT | O_RDWR | O_TRUNC)
                        : O_RDWR;

        shm_fd_ = shm_open(cfg_.shm_name.c_str(), flags, 0666);
        if (shm_fd_ < 0)
            return Error::IO_ERROR;

        if (cfg_.is_creator)
        {
            if (ftruncate(shm_fd_, static_cast<off_t>(cfg_.shm_size)) < 0)
            {
                ::close(shm_fd_);
                return Error::IO_ERROR;
            }
        }

        shm_ptr_ = mmap(nullptr, cfg_.shm_size,
                        PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd_, 0);
        if (shm_ptr_ == MAP_FAILED)
        {
            ::close(shm_fd_);
            return Error::IO_ERROR;
        }

        if (cfg_.is_creator)
        {
            // std::cout<<" Slot Count -> "<<cfg_.slot_count<<std::endl;
            // Initialise control block
            auto *c = ctrl();
            new (c) MmapControlBlock{};
            c->slot_count = cfg_.slot_count;
            c->slot_bytes = static_cast<uint32_t>(slot_capacity());
            c->append = cfg_.append;
            // Zero the data area
            std::memset(data_base(), 0, cfg_.shm_size - sizeof(MmapControlBlock));
        }

        open_ = true;
        return Error::OK;
    }

    Error MmapTransport::close()
    {
        Print("[MmapTransport] Close");
        if (!open_)
            return Error::OK;

        munmap(shm_ptr_, cfg_.shm_size);
        ::close(shm_fd_);
        if (cfg_.is_creator)
            shm_unlink(cfg_.shm_name.c_str());
        shm_ptr_ = nullptr;
        shm_fd_ = -1;
        open_ = false;
        return Error::OK;
    }

    bool MmapTransport::is_open() const { return open_; }

    // ─────────────────────────────────────────────
    Error MmapTransport::send(const Message &msg)
    {
        Print("[MmapTransport] Send");

        if (!open_)
            return Error::NOT_CONNECTED;

        auto *c = ctrl();
        uint32_t slot_count = c->slot_count;
        uint32_t slotBytes = c->slot_bytes;
        uint8_t *base = data_base();

        Bytes serialised = msg.serialize();
        uint32_t payload_size = static_cast<uint32_t>(serialised.size());
        if (payload_size + 8 > slotBytes)
            return Error::BUFFER_FULL;

        // Spin-wait for a free slot (SPSC ring, so just check)
        uint32_t write_idx = c->write_idx.load(std::memory_order_relaxed);
        uint32_t read_idx = c->read_idx.load(std::memory_order_acquire);
        if ((write_idx - read_idx) >= slot_count && !c->append)
            return Error::BUFFER_FULL;
        uint32_t slot = write_idx % slot_count;
        write_idx = slot;
        // std::cout << "write_idx " << write_idx << " read_idx " << read_idx << std::endl;
        // std::cout << "Slot " << slot << " Slot Count " << slot_count << std::endl;
        uint8_t *slotPtr = base + slot * slotBytes;
        std::cout << "Addr: " << static_cast<void *>(slotPtr) << std::endl;
        // Write: [used=0 while writing][len][data] then set used=1
        std::memcpy(slotPtr + 8, serialised.data(), payload_size);
        std::memcpy(slotPtr + 4, &payload_size, 4);
        uint32_t used = 1;
        std::memcpy(slotPtr, &used, 4);

        // Increment the writer_index by one
        c->write_idx.fetch_add(1, std::memory_order_release);

        return Error::OK;
    }

    // ─────────────────────────────────────────────
    Error MmapTransport::poll(MessageCallback cb, int timeout_ms)
    {
        Print("[MmapTransport] Poll");
        if (!open_)
            return Error::NOT_CONNECTED;

        auto *c = ctrl();
        uint32_t slot_count = c->slot_count;
        uint32_t slotBytes = c->slot_bytes;
        uint8_t *base = data_base();

        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);

        bool got_one = false;
        do
        {
            uint32_t wi = c->write_idx.load(std::memory_order_acquire);
            uint32_t ri = c->read_idx.load(std::memory_order_relaxed);

            if (wi == ri)
            {
                if (timeout_ms == 0)
                    break;
                std::this_thread::sleep_for(std::chrono::microseconds(100));
                continue;
            }

            uint32_t slot = ri % slot_count;
            uint8_t *slotPtr = base + slot * slotBytes;

            uint32_t used = 0, len = 0;
            std::memcpy(&used, slotPtr, 4);
            std::memcpy(&len, slotPtr + 4, 4);

            if (used && len && len + 8 <= slotBytes)
            {
                try
                {
                    Message m = Message::deserialize(slotPtr + 8, len);
                    if (cb)
                        cb(m);
                }
                catch (...)
                {
                }
            }

            c->read_idx.fetch_add(1, std::memory_order_release);
            got_one = true;

        } while (timeout_ms < 0 ||
                 (timeout_ms > 0 &&
                  std::chrono::steady_clock::now() < deadline));

        (void)got_one;
        return Error::OK;
    }

} // namespace commframe