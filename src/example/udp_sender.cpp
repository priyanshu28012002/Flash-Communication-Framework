
#include <cstdio>
#include <cstdint>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>

static const char *SUB_HOST = "127.0.0.1";
static const int   PORT     = 5001;

int main()
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(PORT);
    inet_pton(AF_INET, SUB_HOST, &addr.sin_addr);

    printf("UDP publisher sending to %s:%d\n", SUB_HOST, PORT);

    for (int value = 0; ; ++value) {
        int32_t net_val = htonl(value);
        sendto(fd, &net_val, sizeof(net_val), 0,
               (sockaddr *)&addr, sizeof(addr));

        printf("pub  value=%d\n", value);
        sleep(1);
    }

    close(fd);
}