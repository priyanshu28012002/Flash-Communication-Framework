// udp_sub.cpp  —  subscribe to ints over UDP
// build:  g++ -std=c++17 -O2 udp_sub.cpp -o udp_sub
// run:    ./udp_sub
#include <cstdio>
#include <cstdint>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

static const int PORT = 5001;

int main()
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(PORT);

    if (bind(fd, (sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }
    printf("UDP subscriber listening on port %d\n", PORT);

    while (true) {
        int32_t net_val = 0;
        int n = recv(fd, &net_val, sizeof(net_val), 0);
        if (n <= 0) break;

        int value = ntohl(net_val);
        printf("sub  value=%d\n", value);
    }

    close(fd);
}