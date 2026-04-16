#include <iostream>
#include <cstring>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <signal.h>
#include <cerrno>

// Shared memory object name (must start with '/')
const char* SHM_NAME = "/my_ipc_mmap";

// Magic number to identify our protocol
const uint32_t MAGIC = 0x4D4D4950;  // "MMIP"

// Structure of the shared memory header
struct SharedHeader {
    uint32_t magic;      // protocol identifier
    pid_t    pid;        // current publisher's PID
    uint32_t data_size;  // size of the data area following the header
};

// Structure of the data area (example: a simple counter)
struct SharedData {
    uint64_t counter;
    // add more fields as needed
};

// Total size of shared memory: header + data area
const size_t SHM_SIZE = sizeof(SharedHeader) + sizeof(SharedData);

// Check if a process with given PID is alive
bool is_process_alive(pid_t pid) {
    // kill(pid, 0) returns 0 if process exists and we can signal it
    return (kill(pid, 0) == 0);
}

int main() {
    // Try to open existing shared memory first (without O_CREAT)
    int shm_fd = shm_open(SHM_NAME, O_RDWR, 0666);
    bool existing = (shm_fd != -1);

    if (!existing) {
        // No existing segment – create a new one
        shm_fd = shm_open(SHM_NAME, O_RDWR | O_CREAT | O_EXCL, 0666);
        if (shm_fd == -1) {
            std::cerr << "Failed to create shared memory: " << strerror(errno) << std::endl;
            return 1;
        }
        // Set size
        if (ftruncate(shm_fd, SHM_SIZE) == -1) {
            std::cerr << "ftruncate failed: " << strerror(errno) << std::endl;
            close(shm_fd);
            shm_unlink(SHM_NAME);
            return 1;
        }
        std::cout << "Created new shared memory segment." << std::endl;
    } else {
        std::cout << "Opened existing shared memory segment." << std::endl;
    }

    // Map shared memory
    void* shm_ptr = mmap(nullptr, SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    if (shm_ptr == MAP_FAILED) {
        std::cerr << "mmap failed: " << strerror(errno) << std::endl;
        close(shm_fd);
        if (!existing) shm_unlink(SHM_NAME);
        return 1;
    }

                            std::cout <<shm_ptr << std::endl;

    // FIXED: Proper pointer arithmetic with static_cast
    SharedHeader* header = static_cast<SharedHeader*>(shm_ptr);
    SharedData*   data   = reinterpret_cast<SharedData*>(static_cast<char*>(shm_ptr) + sizeof(SharedHeader));

    // Check if the segment already contains valid data
    if (existing && header->magic == MAGIC) {
        // Another publisher might be running – check its PID
        if (is_process_alive(header->pid)) {
            std::cerr << "Another publisher is already running (PID " << header->pid << "). Exiting." << std::endl;
            munmap(shm_ptr, SHM_SIZE);
            close(shm_fd);
            return 1;
        } else {
            // Previous publisher died – take over, increment epoch
            std::cout << "Previous publisher (PID " << header->pid << ") is dead. Taking over." << std::endl;
            header->pid = getpid();
            // Data area may contain stale data; we will overwrite it immediately
        }
    } else if (existing && header->magic != MAGIC) {
        // Corrupted or incompatible segment – reinitialize
        std::cout << "Existing segment has invalid magic. Reinitializing." << std::endl;
        header->magic = MAGIC;
        header->pid = getpid();
        header->data_size = sizeof(SharedData);
        // Clear data area
        memset(data, 0, sizeof(SharedData));
    } else {
        // Brand new segment – initialize header
        header->magic = MAGIC;
        header->pid = getpid();
        header->data_size = sizeof(SharedData);
        memset(data, 0, sizeof(SharedData));
    }

    std::cout << ", PID " << getpid() << std::endl;

    // Main loop: update data every second
    uint64_t counter = 0;
    while (true) {
        counter++;
        data->counter = counter;
        // std::cout << "Published: counter = " << counter << std::endl;
        sleep(1);
    }

    munmap(shm_ptr, SHM_SIZE);
    close(shm_fd);
    return 0;
}