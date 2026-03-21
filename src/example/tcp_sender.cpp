// tcp_pub.cpp  —  publish ints over TCP
// build:  g++ -std=c++17 -O2 tcp_pub.cpp -o tcp_pub
// run:    ./tcp_pub
#include <cstdio>
#include <cstdint>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

static const int   PORT = 5000;

int main()
{
    // create listening socket
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(PORT);

    bind(server_fd, (sockaddr *)&addr, sizeof(addr));
    listen(server_fd, 1);

    printf("TCP publisher listening on port %d  (waiting for subscriber...)\n", PORT);

    int client_fd = accept(server_fd, nullptr, nullptr);
    printf("Subscriber connected\n");

    for (int value = 0; ; ++value) {
        int32_t net_val = htonl(value);          // network byte order
        if (send(client_fd, &net_val, sizeof(net_val), 0) <= 0) {
            printf("Subscriber disconnected\n");
            break;
        }
        printf("pub  value=%d\n", value);
        sleep(1);
    }

    close(client_fd);
    close(server_fd);
}