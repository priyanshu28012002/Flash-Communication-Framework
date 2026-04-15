#include <iostream>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstring>
#include <csignal>
#include <thread>
#include <chrono>
#include "shared_types.hpp"


volatile sig_atomic_t isRunning = 1;

// Signal handler
void handleSignal(int signal)
{
    if (signal == SIGINT)
    {
        std::cout << "\nCtrl+C detected. Stopping...\n";
        isRunning = 0;
    }
}

int main()
{
    // Register signal handler
    signal(SIGINT, handleSignal);
    const char *shm_name = "/sensor_channel";

    // 1. Open shared memory (read-only)
    int fd = shm_open(shm_name, O_RDONLY, 0666);
    if (fd == -1)
    {
        perror("shm_open failed");
        return 1;
    }

    // 2. Map shared memory
    void *ptr = mmap(0, 164, PROT_READ, MAP_SHARED, fd, 0);
    if (ptr == MAP_FAILED)
    {
        perror("mmap failed");
        close(fd);
        return 1;
    }

    while (isRunning)
    {

        SensorData *data = static_cast<SensorData *>(ptr);

        std::cout << "Message seq: " << data->seq <<" Time Stamp "<<data->timestamp_us<< std::endl;

        std::this_thread::sleep_for(std::chrono::seconds(1));

    }
    // 5. Cleanup
    munmap(ptr, sizeof(SensorData));
    close(fd);

    return 0;
}
