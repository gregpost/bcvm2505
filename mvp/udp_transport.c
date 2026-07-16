// file: udp_transport.c
// Реализация UDP-транспорта: инициализация, отправка, приём

#include "udp_transport.h"
#include <stddef.h>      // size_t (не гарантирован в stdint.h)
#include <sys/socket.h>  // struct sockaddr_in, AF_INET, SOCK_DGRAM, SOL_SOCKET, SO_RCVBUF, MSG_DONTWAIT
#include <arpa/inet.h>   // htons, inet_pton
#include <string.h>      // memset
#include <stdio.h>       // fprintf, stderr
#include <unistd.h>      // close

// Локальные константы для UDP (перенесены из main_new.c)
#define LOCAL_TRIGGER_PORT 100
#define LOCAL_TARGET_PORT 200
#define REMOTE_TARGET_PORT 101
#define TRIGGER_IP "192.168.17.240"
#define TARGET_IP "192.168.17.230"
#define UDP_RCVBUF_SIZE (1024 * 1024)

// Статические сокеты модуля
static int recv_sock = -1;   // приём от ЯНП (240)
static int send_sock = -1;   // обмен с ЯЛС (230)
static struct sockaddr_in target_remote_addr; // адрес ЯЛС для отправки

int udp_transport_init(void) {
    // ---- Сокет приёма от ЯНП (240) ----
    recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (recv_sock < 0) {
        fprintf(stderr, "udp: recv socket() failed\n");
        return -1;
    }
    int rcvbuf = UDP_RCVBUF_SIZE;
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_in trigger_addr;
    memset(&trigger_addr, 0, sizeof(trigger_addr));
    trigger_addr.sin_family = AF_INET;
    trigger_addr.sin_port = htons(LOCAL_TRIGGER_PORT);
    trigger_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) {
        fprintf(stderr, "udp: bind() failed on port %d\n", LOCAL_TRIGGER_PORT);
        close(recv_sock); recv_sock = -1;
        return -1;
    }

    // ---- Сокет обмена с ЯЛС (230) ----
    send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) {
        fprintf(stderr, "udp: send socket() failed\n");
        close(recv_sock); recv_sock = -1;
        return -1;
    }
    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_in target_addr;
    memset(&target_addr, 0, sizeof(target_addr));
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(LOCAL_TARGET_PORT);
    target_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) {
        fprintf(stderr, "udp: bind() failed on port %d\n", LOCAL_TARGET_PORT);
        close(recv_sock); recv_sock = -1;
        close(send_sock); send_sock = -1;
        return -1;
    }

    // Запоминаем адрес ЯЛС
    memset(&target_remote_addr, 0, sizeof(target_remote_addr));
    target_remote_addr.sin_family = AF_INET;
    target_remote_addr.sin_port = htons(REMOTE_TARGET_PORT);
    inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr);

    return 0;
}

void udp_transport_close(void) {
    if (recv_sock >= 0) { close(recv_sock); recv_sock = -1; }
    if (send_sock >= 0) { close(send_sock); send_sock = -1; }
}

int udp_send_to_230(const uint8_t* data, size_t len) {
    if (send_sock < 0) return -1;
    ssize_t sent = sendto(send_sock, data, len, 0,
                   (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
    return (sent == (ssize_t)len) ? 0 : -1;
}

int udp_recv_from_230(uint8_t* buf, size_t buf_size, struct sockaddr_in* from, socklen_t* from_len) {
    if (send_sock < 0) return -1;
    ssize_t recvd = recvfrom(send_sock, buf, buf_size, MSG_DONTWAIT,
                      (struct sockaddr*)from, from_len);
    return (recvd > 0) ? (int)recvd : -1;
}

int udp_recv_from_240(uint8_t* buf, size_t buf_size, struct sockaddr_in* from, socklen_t* from_len) {
    if (recv_sock < 0) return -1;
    ssize_t recvd = recvfrom(recv_sock, buf, buf_size, MSG_DONTWAIT,
                      (struct sockaddr*)from, from_len);
    return (recvd > 0) ? (int)recvd : -1;
}

int udp_get_recv_fd(void) { return recv_sock; }
int udp_get_send_fd(void) { return send_sock; }
const struct sockaddr_in* udp_get_target_addr(void) { return &target_remote_addr; }