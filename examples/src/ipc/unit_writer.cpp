#include <iostream>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstring>
#include <csignal>
#include <thread>
#include <chrono>

struct SharedData
{
    int message_type;
    char payload[256];
};

// MUST be signal-safe type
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
    const char *shm_name = "/shared_buffer";

    // Register signal handler
    signal(SIGINT, handleSignal);

    // 1. Create or open shared memory
    int fd = shm_open(shm_name, O_CREAT | O_RDWR, 0666);
    if (fd == -1)
    {
        perror("shm_open failed");
        return 1;
    }

    // 2. Set size
    if (ftruncate(fd, sizeof(SharedData)) == -1)
    {
        perror("ftruncate failed");
        close(fd);
        return 1;
    }

    // 3. Map memory
    void *ptr = mmap(0, sizeof(SharedData),
                     PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);

    if (ptr == MAP_FAILED)
    {
        perror("mmap failed");
        close(fd);
        return 1;
    }

    SharedData *data = static_cast<SharedData *>(ptr);

    int count = 0;

    while (isRunning)
    {
        data->message_type = count++;

        strncpy(data->payload, "Hello from writer", sizeof(data->payload) - 1);
        data->payload[sizeof(data->payload) - 1] = '\0'; // safety

        std::cout << "Written message_type = " << data->message_type << std::endl;

        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    // Cleanup
    munmap(ptr, sizeof(SharedData));
    close(fd);

    std::cout << "Writer stopped cleanly.\n";

    return 0;
}