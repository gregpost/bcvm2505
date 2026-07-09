/**
 * network.c — реализация UDP-сокета
 */
#include "network.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <fcntl.h>

static int sock = -1;

void udp_init(void) {
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    fcntl(sock, F_SETFL, O_NONBLOCK);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(15000);
    addr.sin_addr.s_addr = INADDR_ANY;
    bind(sock, (struct sockaddr *)&addr, sizeof(addr));
}

#include <stdio.h>              // printf (отладка)

int udp_recv(uint8_t *buf, int max_len) {
    struct sockaddr_in from;
    socklen_t from_len = sizeof(from);
    int len = recvfrom(sock, buf, max_len, 0, (struct sockaddr *)&from, &from_len);
    if (len > 0 && ntohs(from.sin_port) == 12345) {
        printf("[DEBUG] udp_recv got %d bytes from port 12345\n", len);
        fflush(stdout);
        return len;
    }
    return 0;
}