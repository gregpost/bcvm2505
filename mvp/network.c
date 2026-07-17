// file: network.c
// Реализация сетевых обёрток: UDP / ioctl

#include "network.h"
#include "yav_ioctl.h"
#include <sys/socket.h>
#include <unistd.h>
#include <stdio.h>
#include <errno.h>
#include <sys/ioctl.h>

int use_char_dev = 0;
int char_dev_fd = -1;
int recv_sock = -1;
int send_sock = -1;
struct sockaddr_in target_remote_addr;

int send_to_230(const YlsRequestPacket* req) {
    if (use_char_dev) {
        if (ioctl(char_dev_fd, YAV_IOCTL_WRITE_80, req) < 0) {
            perror("ioctl YAV_IOCTL_WRITE_80 failed");
            return -1;
        }
        return 0;
    } else {
        ssize_t sent = sendto(send_sock, req, sizeof(*req), 0,
               (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
        return (sent == sizeof(*req)) ? 0 : -1;
    }
}

int recv_from_230(uint8_t* buf, size_t buf_size) {
    if (use_char_dev) {
        if (ioctl(char_dev_fd, YAV_IOCTL_READ_1432, buf) < 0) {
            if (errno != EAGAIN) perror("ioctl YAV_IOCTL_READ_1432 failed");
            return -1;
        }
        return RCV_BUF_1432;
    } else {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        ssize_t recvd = recvfrom(send_sock, buf, buf_size, MSG_DONTWAIT,
                          (struct sockaddr*)&from, &from_len);
        return (recvd > 0) ? (int)recvd : -1;
    }
}

int recv_from_240(uint8_t* buf, size_t buf_size) {
    if (use_char_dev) {
        if (ioctl(char_dev_fd, YAV_IOCTL_READ_100, buf) < 0) {
            if (errno == EAGAIN) return -1;
            perror("ioctl YAV_IOCTL_READ_100 failed");
            return -1;
        }
        return RCV_BUF_100;
    } else {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        ssize_t recvd = recvfrom(recv_sock, buf, buf_size, MSG_DONTWAIT,
                          (struct sockaddr*)&from, &from_len);
        return (recvd > 0) ? (int)recvd : -1;
    }
}