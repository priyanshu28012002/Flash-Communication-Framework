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

constexpr bool terminalPrint = false;

void Print(std::string msg)
{
    if (terminalPrint)
    {
        std::cout << "[MmapTransport] " + msg << std::endl;
    }
}

namespace commframe
{

    bool MmapTransport::is_process_alive(pid_t pid)
    {
        Print("Is Process alive");

        if (pid <= 0)
        {
            is_active_ = false;
            return false;
        }
        return (kill(pid, 0) == 0);
    }

    struct alignas(128) MmapTransport::MmapControlBlock
    {
        uint32_t magic{0xCFBA5E01u};
        uint32_t slot_count{0};
        uint32_t slot_bytes{0};
        std::atomic<uint32_t> write_idx{0};
        std::atomic<uint32_t> read_idx{0};
        bool append{true};
        pid_t publisher_pid{0};
        uint8_t _pad[43]{};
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
        // std::cout << "[MMAP] Transport created - " << cfg_.shm_name
        //           << " (creator=" << cfg_.is_creator << ")" << std::endl;
    }

    MmapTransport::~MmapTransport()
    {
        close();
    }

    // bool MmapTransport::is_creator(){
    //     return is_creator_;
    // }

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

    void MmapTransport::reset_connection_state()
    {
        Print("Reset Connection State");

        std::lock_guard<std::mutex> lock(reconnect_mtx_);
        if (shm_ptr_ && shm_ptr_ != MAP_FAILED)
        {
            munmap(shm_ptr_, cfg_.shm_size);
        }
        if (shm_fd_ != -1)
        {
            ::close(shm_fd_);
        }
        shm_ptr_ = nullptr;
        shm_fd_ = -1;
        open_ = false;
        publisher_dead_ = false;
        cached_publisher_pid_ = 0;
    }

    bool MmapTransport::is_publisher_alive() const
    {
        if (!open_ || cfg_.is_creator)
            return true;
        if (cached_publisher_pid_ == 0)
            return false;
        // return is_process_alive(cached_publisher_pid_);
        return true;
    }

    bool MmapTransport::try_reconnect()
    {
        Print("Try Reconnect");

        if (cfg_.is_creator)
            return true; // Publisher doesn't need reconnect

        std::lock_guard<std::mutex> lock(reconnect_mtx_);

        // Close existing connection if any
        if (open_)
        {
            if (shm_ptr_ && shm_ptr_ != MAP_FAILED)
            {
                munmap(shm_ptr_, cfg_.shm_size);
            }
            if (shm_fd_ != -1)
            {
                ::close(shm_fd_);
            }
            open_ = false;
        }

        // Try to open with retry
        int retry_count = 0;
        const int max_retries = 3;

        while (retry_count < max_retries)
        {
            int flags = O_RDWR;
            shm_fd_ = shm_open(cfg_.shm_name.c_str(), flags, 0666);

            if (shm_fd_ >= 0)
            {
                shm_ptr_ = mmap(nullptr, cfg_.shm_size, PROT_READ | PROT_WRITE,
                                MAP_SHARED, shm_fd_, 0);

                if (shm_ptr_ != MAP_FAILED)
                {
                    auto *c = ctrl();
                    if (c->magic == 0xCFBA5E01u && c->publisher_pid > 0)
                    {
                        cached_publisher_pid_ = c->publisher_pid;
                        open_ = true;
                        publisher_dead_ = false;
                        Print("Reconnected to publisher (PID: " + std::to_string(cached_publisher_pid_));

                        return true;
                    }
                    munmap(shm_ptr_, cfg_.shm_size);
                    shm_ptr_ = nullptr;
                }
                ::close(shm_fd_);
                shm_fd_ = -1;
            }

            retry_count++;
            if (retry_count < max_retries)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(cfg_.reconnect_retry_ms / max_retries));
            }
        }

        return false;
    }

    Error MmapTransport::open()
    {
        Print("Open");
        if (open_)
            return Error::OK;

        int flags = cfg_.is_creator ? (O_CREAT | O_RDWR | O_TRUNC) : O_RDWR;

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
            auto *c = ctrl();
            new (c) MmapControlBlock{};
            c->slot_count = cfg_.slot_count;
            c->slot_bytes = static_cast<uint32_t>(slot_capacity());
            c->append = cfg_.append;
            c->publisher_pid = getpid();
            std::memset(data_base(), 0, cfg_.shm_size - sizeof(MmapControlBlock));

            Print("Created as publisher (PID:" + std::to_string(getpid()));
            // std::cout << "[MMAP] Created as publisher (PID: " << getpid() << ")" << std::endl;
        }
        else
        {
            auto *c = ctrl();
            if (c->magic != 0xCFBA5E01u)
            {
                std::cerr << "Invalid magic - publisher not ready" << std::endl;
                munmap(shm_ptr_, cfg_.shm_size);
                ::close(shm_fd_);
                return Error::IO_ERROR;
            }
            cached_publisher_pid_ = c->publisher_pid;
            Print("Connected to publisher (PID: " + std::to_string(cached_publisher_pid_));
        }

        open_ = true;
        publisher_dead_ = false;
        return Error::OK;
    }

    Error MmapTransport::close()
    {
        Print("Close");
        if (!open_)
            return Error::OK;

        reset_connection_state();
        return Error::OK;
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
        // Print("[MmapTransport] Pool");

        // if (!open_)
        //     return Error::NOT_CONNECTED;

        // For subscribers: check if publisher is still alive
        if (!cfg_.is_creator && !is_publisher_alive())
        {
            // if (!publisher_dead_)
            // {
            //     std::cout << "[MMAP] Publisher died, will auto-reconnect..." << std::endl;
            //     publisher_dead_ = true;
            //     break;
            // }

            open_ = false; // Mark as closed so poll_loop will trigger reconnect
            std::cout << "H_______________" << std::endl;

            return Error::NOT_CONNECTED;
        }

        is_active_ = true;
        auto *c = ctrl();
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