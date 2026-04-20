## Objective
clt tool to moniter the data flow in the chnals
logger
procpuse singla ctrl + c to brocker


poll thread (background)
│
├─ Broker::poll_loop_for(mmap_transport)
│   │
│   └─ MmapTransport::poll(callback, 10ms)
│       │
│       └─ reads ring slot → Message::deserialize()
│           │
│           └─ callback(msg)          ← the lambda
│               │
│               └─ Broker::dispatch(msg)
│                   │
│                   └─ subs_[100] lookup
│                       │
│                       └─ on_sensor_data(msg)   ← YOUR FUNCTION
│                           │
│                           └─ SensorChannel::decode()
│                               │
│                               └─ memcpy → SensorData


# TCP

// sender machine  (169.254.118.118)
std::string source_ip = "169.254.118.118";
std::string target_ip = "0.0.0.0";

// receiver machine  (169.254.254.232)
std::string source_ip = "169.254.254.232";
std::string target_ip = "169.254.118.118";

On Same Mechine 

sender:
cppstd::string source_ip = "127.0.0.1";   // same machine test
std::string target_ip = "0.0.0.0";     // accept from anyone
receiver:
cppstd::string source_ip = "127.0.0.1";   // same machine test
std::string target_ip = "127.0.0.1";   // sender is on same machine 


# IPC



Size of the shared Memeory Buffer 

── How the ring buffer uses memory ───────────────────────────────

 Each slot holds:
   [4 bytes: used flag]
   [4 bytes: message length]
   [N bytes: MessageHeader + SensorData payload]

 So one slot needs:
   8 + sizeof(MessageHeader) + sizeof(SensorData)

 Total SHM = control block (64 bytes) + slot_count × slot_size




 Looking at your `mmap_transport.cpp`, let me explain what `auto *c = ctrl();` does:

## What `ctrl()` Does

```cpp
// In mmap_transport.hpp (declaration)
MmapControlBlock* ctrl() const;

// In mmap_transport.cpp (definition)
MmapTransport::MmapControlBlock *MmapTransport::ctrl() const
{
    return reinterpret_cast<MmapControlBlock *>(shm_ptr_);
}
```

**It returns a pointer to the control block at the VERY BEGINNING of your shared memory segment.**

## Memory Layout in Your Code

Your shared memory has this exact layout:

```
Offset 0:  ┌─────────────────────────────────┐
           │  MmapControlBlock (64 bytes)    │  ← ctrl() points here
           │  - magic (0xCFBA5E01u)          │
           │  - slot_count                   │
           │  - slot_bytes                   │
           │  - write_idx (atomic)           │
           │  - read_idx (atomic)            │
           │  - padding (44 bytes)           │
           └─────────────────────────────────┘
Offset 64: ┌─────────────────────────────────┐
           │  Slot 0                         │
           │  [used][len][data...]           │
           └─────────────────────────────────┘
           ┌─────────────────────────────────┐
           │  Slot 1                         │
           └─────────────────────────────────┘
           ...
           ┌─────────────────────────────────┐
           │  Slot N-1                       │
           └─────────────────────────────────┘
```

## What `auto *c = ctrl();` Does in Context

When you see this in your code:

```cpp
Error MmapTransport::send(const Message &msg)
{
    auto *c = ctrl();  // ← Gets pointer to control block
    uint32_t sc = c->slot_count;     // Read how many slots
    uint32_t sbytes = c->slot_bytes; // Read size of each slot
    uint8_t *base = data_base();     // Points to first slot (offset 64)
    
    // Then it uses these to write to the ring buffer:
    uint32_t wi = c->write_idx.load(...);  // Current write position
    uint32_t ri = c->read_idx.load(...);   // Current read position
    
    uint32_t slot = wi % sc;               // Which slot to write to
    uint8_t *sptr = base + slot * sbytes;  // Where in memory to write
}
```

## Real Example with Your Numbers

From your `publisher_shared_type.cpp`:

```cpp
static constexpr uint32_t SLOT_COUNT = 1;     // Only 1 slot
static constexpr size_t SLOT_SIZE = 8 + sizeof(MessageHeader) + sizeof(SensorData);
static constexpr size_t SHM_SIZE = 64 + SLOT_COUNT * SLOT_SIZE;
```

**Memory layout becomes:**
```
Address      Content
0x0000-0x003F: MmapControlBlock (64 bytes)
               - slot_count = 1
               - slot_bytes = 8 + 28 + sizeof(SensorData)
0x0040-0x????: Slot 0 (only one slot)
               - bytes 0-3: used flag
               - bytes 4-7: length
               - bytes 8+: actual message data
```

## Why This Design?

1. **Single source of truth** - Both reader and writer processes map the same memory, so they both see the same control block

2. **Lock-free coordination** - The `write_idx` and `read_idx` atomics let processes coordinate without mutexes

3. **Process recovery** - If a process crashes, the control block persists in shared memory

4. **Runtime configuration** - The slot count and size are stored in the shared memory itself, so both processes agree

## What `c` Gives You Access To

```cpp
auto *c = ctrl();  // c now points to this structure:

struct MmapControlBlock {
    uint32_t magic;                    // Validation: 0xCFBA5E01u
    uint32_t slot_count;               // Number of ring buffer slots
    uint32_t slot_bytes;               // Bytes per slot
    std::atomic<uint32_t> write_idx;   // Where writer puts next message
    std::atomic<uint32_t> read_idx;    // Where reader takes next message
    uint8_t _pad[44];                  // Cache-line padding
};
```

So `c->write_idx.fetch_add(1)` atomically increments the write position, and `c->read_idx.load()` reads the current read position - all lock-free!

This is the heart of your shared memory IPC - the control block that lets two processes communicate without any kernel involvement after initial setup.

## What `data_base()` Does

This function returns a pointer to the **start of the ring buffer data area** in your shared memory, skipping over the control block header.

### Visual Memory Layout

```
Your shared memory (shm_ptr_ points to the beginning):

shm_ptr_ ──┐
           │
           ▼
    ┌─────────────────────────────────────────────────────┐
    │  MmapControlBlock (64 bytes)                        │  ← sizeof(MmapControlBlock) = 64
    │  - magic                                            │
    │  - slot_count                                       │
    │  - slot_bytes                                       │
    │  - write_idx                                        │
    │  - read_idx                                         │
    │  - flags                                            │
    │  - padding                                          │
    └─────────────────────────────────────────────────────┘
    │                                                     │
    │  RING BUFFER DATA AREA STARTS HERE                  │  ← data_base() points here
    │                                                     │
    │  ┌─────────────────────────────────────────────┐   │
    │  │ Slot 0: [used][len][payload...]             │   │
    │  ├─────────────────────────────────────────────┤   │
    │  │ Slot 1: [used][len][payload...]             │   │
    │  ├─────────────────────────────────────────────┤   │
    │  │ Slot 2: [used][len][payload...]             │   │
    │  ├─────────────────────────────────────────────┤   │
    │  │ ...                                         │   │
    │  └─────────────────────────────────────────────┘   │
    └─────────────────────────────────────────────────────┘
```

### Code 

```cpp
uint8_t *MmapTransport::data_base() const
{
    // shm_ptr_ = pointer to start of shared memory (offset 0)
    // sizeof(MmapControlBlock) = 64 bytes
    // So we add 64 to skip the control block and point to the data area
    
    return reinterpret_cast<uint8_t *>(shm_ptr_) + sizeof(MmapControlBlock);
}
```
So in simple terms: **`data_base()` returns a pointer to where your actual message data lives, skipping over the bookkeeping header at the beginning of shared memory.**


# errors
[SUB] seq=16 temp=27.2538°C press=1014.12 hPa latency=2726635us

[SUB] seq=17 temp=27.35°C press=1014.11 hPa latency=1726549us

[SUB] seq=18 temp=27.4402°C press=1014.09 hPa latency=726459us

[SUB] seq=16 temp=27.2538°C press=1014.12 hPa latency=2726656us

[SUB] seq=17 temp=27.35°C press=1014.11 hPa latency=1726570us

[SUB] seq=18 temp=27.4402°C press=1014.09 hPa latency=726484us

[SUB] seq=16 temp=27.2538°C press=1014.12 hPa latency=2726681us

[SUB] seq=17 temp=27.35°C press=1014.11 hPa latency=1726595us


[SUB] seq=18 temp=27.4402°C press=1014.09 hPa latency=726503us

[SUB] seq=16 temp=27.2538°C press=1014.12 hPa latency=2726700us


[SUB] seq=17 temp=27.35°C press=1014.11 hPa latency=1726615us

[SUB] seq=18 temp=27.4402°C press=1014.09 hPa latency=726525us

[SUB] seq=16 temp=27.2538°C press=1014.12 hPa latency=2726723us

[SUB] seq=17 temp=27.35°C press=1014.11 hPa latency=1726637us

[SUB] seq=18 temp=27.4402°C press=1014.09 hPa latency=726547us

[SUB] seq=19 temp=27.5244°C press=1014.08 hPa latency=144us




# Conflit 
void Broker::poll_loop_for(std::shared_ptr<ITransport> t)
    {

        PrintBroker("Poll_loop_for");

        while (running_ && t->subRunning_)
        {

            // Guard against a transport that failed to open or was closed
            // externally — sleep briefly and retry rather than tight-spinning
            if (!t->is_active()) // need to true for ipc and fasle for the udp
            {
                PrintBroker("is_active");

                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            // Block here (up to 10 ms) waiting for data on THIS transport only.
            // When a message arrives the lambda fires dispatch() which routes
            // it to the correct topic subscribers.
            t->poll([this](const Message &m)
                    { dispatch(m); }, /*timeout_ms=*/10);
        }
    }