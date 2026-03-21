// tcp_sub.cpp  —  subscribe to ints over TCP
// build:  g++ -std=c++17 -O2 tcp_sub.cpp -o tcp_sub
// run:    ./tcp_sub
#include <cstdio>
#include <cstdint>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

static const char *HOST = "127.0.0.1";
static const int   PORT = 5000;

int main()
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(PORT);
    inet_pton(AF_INET, HOST, &addr.sin_addr);

    if (connect(fd, (sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect (start tcp_pub first)");
        return 1;
    }
    printf("TCP subscriber connected to %s:%d\n", HOST, PORT);

    while (true) {
        int32_t net_val = 0;
        int n = recv(fd, &net_val, sizeof(net_val), MSG_WAITALL);
        if (n <= 0) {
            printf("Publisher disconnected\n");
            break;
        }
        int value = ntohl(net_val);
        printf("sub  value=%d\n", value);
    }

    close(fd);
}