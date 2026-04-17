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
#include <signal.h>

constexpr bool terminalPrint = true;

void Print(std::string msg)
{
    if (terminalPrint)
    {
        std::cout << "[MmapTransport] " + msg << std::endl;
    }
}

namespace commframe
{

    struct alignas(128) MmapTransport::MmapControlBlock
    {
        uint32_t magic{0xCFBA5E01u};
        uint32_t slot_count{0};
        uint32_t slot_bytes{0};
        std::atomic<uint32_t> write_idx{0};
        std::atomic<uint32_t> read_idx{0};
        bool append{true};
        pid_t publisher_pid{0};
        uint32_t generation{1};
        uint8_t _pad[43]{};
        bool status{false};
    };

    static_assert(sizeof(MmapTransport::MmapControlBlock) == 128,
                  "MmapControlBlock must be 64 bytes");

    MmapTransport::MmapTransport(MmapConfig cfg)
        : cfg_(std::move(cfg))
    {
        sizeof(MmapTransport::MmapControlBlock);
        size_t SLOT_SIZE = 8 + sizeof(commframe::MessageHeader) + cfg_.msg_size;
        size_t SHM_SIZE = 128 + cfg_.slot_count * SLOT_SIZE;
        cfg_.shm_size = SHM_SIZE;
        is_creator_ = cfg.is_creator;
        Print("Transport created - " + cfg_.shm_name);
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
        if (open_)
            return Error::OK;

        int flags = cfg_.is_creator ? (O_CREAT | O_RDWR | O_TRUNC) : O_RDWR;

        shm_fd_ = shm_open(cfg_.shm_name.c_str(), flags, 0666);
        Print("shm_fd_: " + std::to_string(shm_fd_));

        if (shm_fd_ < 0)
        {
            shm_ptr_ = nullptr;
            if (!cfg_.is_creator && errno == ENOENT)
                return Error::NOT_CONNECTED; // ← publisher not up yet, not a real error
            return Error::IO_ERROR;          // ← real error
        }

        if (shm_fd_ < 0)
            return Error::IO_ERROR;
        Print("Created as publisher PID:");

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
            shm_fd_ = -1;
            shm_ptr_ = nullptr;
            return Error::IO_ERROR;
        }
        Print("Opened Shared Memory" + std::to_string(*static_cast<int *>(shm_ptr_)) + " " + std::to_string(shm_fd_));

        if (cfg_.is_creator)
        {
            auto *c = ctrl();
            new (c) MmapControlBlock{};
            c->slot_count = cfg_.slot_count;
            c->slot_bytes = static_cast<uint32_t>(slot_capacity());
            c->append = cfg_.append;
            c->publisher_pid = getpid();
            // in open(), is_creator branch:
            c->generation = static_cast<uint32_t>(getpid()) ^
                            static_cast<uint32_t>(time(nullptr)); // unique per restart
            cached_generation_ = c->generation;
            c->status = true;
            std::memset(data_base(), 0, cfg_.shm_size - sizeof(MmapControlBlock));

            Print("Created as publisher PID:" + std::to_string(getpid()) + std::to_string(*static_cast<int *>(shm_ptr_)) + " " + std::to_string(shm_fd_));
        }
        else
        {
            auto *c = ctrl();
            if (c->magic != 0xCFBA5E01u)
            {
                std::cerr << "Invalid magic - publisher not ready" << std::endl;
                munmap(shm_ptr_, cfg_.shm_size);
                ::close(shm_fd_);
                shm_ptr_ = nullptr;
                shm_fd_ = -1;
                return Error::IO_ERROR;
            }
            cached_publisher_pid_ = c->publisher_pid;
            cached_generation_ = c->generation;
            Print("Connected to publisher (PID: " + std::to_string(cached_publisher_pid_));
        }

        open_ = true;
        publisher_dead_ = false;
        subRunning_ =true;
        return Error::OK;
    }

    Error MmapTransport::close()
    {
        Print("Close");
        subRunning_ = false;
        if (!open_)
            return Error::OK;
        if (cfg_.is_creator)
        {
            auto *c = ctrl();
            c->status = false;
        }

        munmap(shm_ptr_, cfg_.shm_size);
        ::close(shm_fd_);

        if (cfg_.is_creator)
            shm_unlink(cfg_.shm_name.c_str());

        shm_ptr_ = nullptr;
        shm_fd_ = -1;
        open_ = false;
        return Error::OK;
    }

    // mmap_transport.cpp
    bool MmapTransport::try_reconnect()
    {
        std::lock_guard<std::mutex> lk(reconnect_mtx_);
        if (subRunning_ == false)
            return false;

        Print("Reconnecting to " + cfg_.shm_name + " ...");

        // Teardown old mapping
        if (shm_ptr_ != nullptr)
            munmap(shm_ptr_, cfg_.shm_size);
        if (shm_fd_ >= 0)
            ::close(shm_fd_);
        shm_ptr_ = nullptr;
        shm_fd_ = -1;
        open_ = false;

        // Retry loop using reconnect_retry_ms
        auto retry_interval = std::chrono::milliseconds(cfg_.reconnect_retry_ms);
        auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::seconds(5);

        while (subRunning_ && std::chrono::steady_clock::now() < deadline)
        {
            if (open() == Error::OK)
            {
                Print("Reconnected! New generation=" +
                      std::to_string(cached_generation_));
                return true;
            }
            Print("Publisher not ready, retrying in " +
                  std::to_string(cfg_.reconnect_retry_ms) + "ms");

            auto sleep_until = std::chrono::steady_clock::now() + retry_interval;
            while (subRunning_ && std::chrono::steady_clock::now() < sleep_until)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        if (!subRunning_)
        {
            Print("Reconnect stopped");
            return false;
        }

        Print("Reconnect failed after timeout");
        publisher_dead_ = true;
        return false;
    }
    bool MmapTransport::is_open() const { return open_.load(); }

    Error MmapTransport::send(const Message &msg)
    {
        Print("Send");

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

        uint32_t write_idx = c->write_idx.load(std::memory_order_relaxed);
        uint32_t read_idx = c->read_idx.load(std::memory_order_acquire);
        if ((write_idx - read_idx) >= slot_count && !c->append)
            return Error::BUFFER_FULL;
        uint32_t slot = write_idx % slot_count;

        uint8_t *slotPtr = base + slot * slotBytes;
        std::memcpy(slotPtr + 8, serialised.data(), payload_size);
        std::memcpy(slotPtr + 4, &payload_size, 4);
        uint32_t used = 1;
        std::memcpy(slotPtr, &used, 4);

        c->write_idx.fetch_add(1, std::memory_order_release);
        return Error::OK;
    }


    Error MmapTransport::poll(MessageCallback cb, int timeout_ms)
    {
        if (!open_ || shm_ptr_ == nullptr)
        {
            if (!try_reconnect())
                return Error::NOT_CONNECTED; 
            return Error::OK;
        }

        auto *c = ctrl();
        if (c == nullptr || c->status == false)
        {
            if (!try_reconnect())
                return Error::NOT_CONNECTED; 
            return Error::OK;
        }
         
        uint32_t slot_count = c->slot_count;
        uint32_t slotBytes = c->slot_bytes;
        uint8_t *base = data_base();
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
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
        } while (timeout_ms < 0 ||
                 (timeout_ms > 0 &&
                  std::chrono::steady_clock::now() < deadline));
        return Error::OK;
    }

} // namespace commframe
