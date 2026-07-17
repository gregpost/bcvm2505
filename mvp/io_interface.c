// file: io_interface.c
// Реализация интерфейса ввода-вывода

#include <stdio.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>        // close
#include <sys/socket.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <string.h>
#include <arpa/inet.h>
#include "config.h"
#include "yav_ioctl.h"
#include "io_interface.h"
#include "yls_packet.h"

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

int init_udp_sockets(void) {
    int rcvbuf = 1024 * 1024;
    recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (recv_sock < 0) { fprintf(stderr, "recv socket() failed\n"); return 1; }
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    struct sockaddr_in trigger_addr;
    memset(&trigger_addr, 0, sizeof(trigger_addr));
    trigger_addr.sin_family = AF_INET;
    trigger_addr.sin_port = htons(LOCAL_TRIGGER_PORT);
    trigger_addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TRIGGER_PORT);
        close(recv_sock); return 1;
    }
    send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) { fprintf(stderr, "send socket() failed\n"); close(recv_sock); return 1; }
    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    struct sockaddr_in target_addr;
    memset(&target_addr, 0, sizeof(target_addr));
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(LOCAL_TARGET_PORT);
    target_addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TARGET_PORT);
        close(recv_sock); close(send_sock); return 1;
    }
    memset(&target_remote_addr, 0, sizeof(target_remote_addr));
    target_remote_addr.sin_family = AF_INET;
    target_remote_addr.sin_port = htons(REMOTE_TARGET_PORT);
    inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr);
    return 0;
}

int init_control_sock(void) {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) { fprintf(stderr, "control socket() failed\n"); close(recv_sock); close(send_sock); return -1; }
    struct sockaddr_in control_addr;
    memset(&control_addr, 0, sizeof(control_addr));
    control_addr.sin_family = AF_INET;
    control_addr.sin_port = htons(LOCAL_CONTROL_PORT);
    control_addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_CONTROL_PORT);
        close(recv_sock); close(send_sock); close(sock); return -1;
    }
    return sock;
}

int init_char_dev(int control_sock) {
    char_dev_fd = open(CHAR_DEV_PATH, O_RDWR | O_NONBLOCK);
    if (char_dev_fd < 0) {
        fprintf(stderr, "Cannot open %s: %s\n", CHAR_DEV_PATH, strerror(errno));
        close(recv_sock); close(send_sock); close(control_sock);
        if (tftp_sock >= 0) close(tftp_sock);
        fclose(log_file);
        return 1;
    }
    printf("Символьное устройство %s открыто (fd=%d)\n", CHAR_DEV_PATH, char_dev_fd);
    return 0;
}

void setup_poll_fds(int* nfds, struct pollfd* fds, int control_sock) {
    *nfds = 3 + (tftp_sock >= 0 ? 1 : 0);
    fds[0].fd = use_char_dev ? -1 : recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = use_char_dev ? -1 : send_sock;
    fds[1].events = POLLIN;
    fds[2].fd = control_sock;
    fds[2].events = POLLIN;
    if (tftp_sock >= 0) {
        fds[3].fd = tftp_sock;
        fds[3].events = POLLIN;
    }
    fprintf(log_file, "Triggers: %s:%d -> :%d, Targets: :%d -> %s:%d, Commands: any -> :%d\n",
            TRIGGER_IP, REMOTE_TRIGGER_PORT, LOCAL_TRIGGER_PORT,
            LOCAL_TARGET_PORT, TARGET_IP, REMOTE_TARGET_PORT,
            LOCAL_CONTROL_PORT);
    if (log_to_console) {
        printf("Triggers: %s:%d -> :%d, Targets: :%d -> %s:%d, Commands: any -> :%d\n",
               TRIGGER_IP, REMOTE_TRIGGER_PORT, LOCAL_TRIGGER_PORT,
               LOCAL_TARGET_PORT, TARGET_IP, REMOTE_TARGET_PORT,
               LOCAL_CONTROL_PORT);
    }
}