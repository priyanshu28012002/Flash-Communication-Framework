#include <iostream>
#include <cstring>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <cerrno>
#include <signal.h>

const char* SHM_NAME = "/my_ipc_mmap";
const uint32_t MAGIC = 0x4D4D4950;

struct SharedHeader {
    uint32_t magic;
    pid_t    pid;
    uint32_t data_size;
};

struct SharedData {
    uint64_t counter;
};

const size_t SHM_SIZE = sizeof(SharedHeader) + sizeof(SharedData);

bool is_process_alive(pid_t pid) {
    return (kill(pid, 0) == 0);
}

void cleanup(int& shm_fd, void*& shm_ptr) {
    if (shm_ptr != nullptr && shm_ptr != MAP_FAILED) {
        munmap(shm_ptr, SHM_SIZE);
        shm_ptr = MAP_FAILED;
    }
    if (shm_fd != -1) {
        close(shm_fd);
        shm_fd = -1;
    }
}

bool connect_to_shared_memory(int& shm_fd, void*& shm_ptr, 
                               SharedHeader*& header, SharedData*& data) {
    shm_fd = shm_open(SHM_NAME, O_RDWR, 0666);
    if (shm_fd == -1) {
        if (errno == ENOENT) {
            std::cout << "Waiting for publisher to create shared memory..." << std::endl;
        } else {
            std::cerr << "shm_open failed: " << strerror(errno) << std::endl;
        }
        return false;
    }
    
    shm_ptr = mmap(nullptr, SHM_SIZE, PROT_READ, MAP_SHARED, shm_fd, 0);
    if (shm_ptr == MAP_FAILED) {
        std::cerr << "mmap failed: " << strerror(errno) << std::endl;
        close(shm_fd);
        shm_fd = -1;
        return false;
    }
    
    header = static_cast<SharedHeader*>(shm_ptr);
    data = reinterpret_cast<SharedData*>(static_cast<char*>(shm_ptr) + sizeof(SharedHeader));
    
    if (header->magic != MAGIC) {
        std::cerr << "Invalid magic number. Retrying..." << std::endl;
        cleanup(shm_fd, shm_ptr);
        return false;
    }
    
    std::cout << "Connected to publisher (PID: " << header->pid << ")" << std::endl;
    return true;
}

int main() {
    int shm_fd = -1;
    void* shm_ptr = MAP_FAILED;
    SharedHeader* header = nullptr;
    SharedData* data = nullptr;
    uint64_t last_counter = 0;
    
    while (true) {
        while (!connect_to_shared_memory(shm_fd, shm_ptr, header, data)) {
            sleep(1);  
        }
        
        std::cout << "Start reading data..." << std::endl;
        
        while (true) {
            if (!is_process_alive(header->pid)) {
                std::cout << "Publisher process (PID " << header->pid 
                          << ") died. Reconnecting..." << std::endl;
                break; 
            }
            
            if (data->counter != last_counter) {
                std::cout << "Received: counter = " << data->counter << std::endl;
                last_counter = data->counter;
            }
            
            usleep(100000);  
        }
        
        cleanup(shm_fd, shm_ptr);
        
        sleep(1);
    }
    
    return 0;
}