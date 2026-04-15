## Objective
1 objective ipc chanal bw the same .hpp struct
2 clt tool to moniter the data flow in the chnals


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