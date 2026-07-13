// udp_socket.c — Реализация UDP сокета на BSD-сокетах | o5p6a7s8
#include "udp_socket.h"                  // udp_socket_init, udp_socket_send, udp_socket_recv, udp_socket_close | d9f0g1h2

#include <sys/socket.h>                  // socket, AF_INET, SOCK_DGRAM, sockaddr_in, sendto, recvfrom | j3k4l5z6
#include <arpa/inet.h>                   // inet_pton, htons | x7c8v9b0
#include <unistd.h>                      // close | n1m2q3w4

int32_t udp_socket_init(const char *src_ip, uint16_t src_port) {
    int32_t sock_fd = socket(AF_INET, SOCK_DGRAM, 0); // Создание UDP сокета | e5r6t7y8
    if (sock_fd < 0) {
        return -1;                       // Ошибка создания сокета | u9i0o1p2
    }

    struct sockaddr_in src_addr;         // Структура адреса источника | a3s4d5f6
    src_addr.sin_family = AF_INET;       // Семейство IPv4 | g7h8j9k0
    src_addr.sin_port = htons(src_port); // Порт в сетевом порядке байт | l1z2x3c4
    if (inet_pton(AF_INET, src_ip, &src_addr.sin_addr) != 1) { // Преобразование IP | v5b6n7m8
        close(sock_fd);                  // Закрыть сокет при ошибке адреса | q9w0e1r2
        return -1;                       // Ошибка преобразования IP | t3y4u5i6
    }

    if (bind(sock_fd, (struct sockaddr *)&src_addr, sizeof(src_addr)) < 0) { // Привязка к адресу | o7p8a9s0
        close(sock_fd);                  // Закрыть сокет при ошибке bind | d1f2g3h4
        return -1;                       // Ошибка привязки | j5k6l7z8
    }

    return sock_fd;                      // Возврат дескриптора сокета | x9c0v1b2
}

int32_t udp_socket_send(int32_t sock_fd, const char *dst_ip, uint16_t dst_port,
                        const uint8_t *data, uint16_t data_len) {
    struct sockaddr_in dst_addr;         // Структура адреса назначения | n3m4q5w6
    dst_addr.sin_family = AF_INET;       // Семейство IPv4 | e7r8t9y0
    dst_addr.sin_port = htons(dst_port); // Порт в сетевом порядке байт | u1i2o3p4
    if (inet_pton(AF_INET, dst_ip, &dst_addr.sin_addr) != 1) { // Преобразование IP | a5s6d7f8
        return -1;                       // Ошибка преобразования IP | g9h0j1k2
    }

    // Отправка датаграммы | l3z4x5c6
    int32_t sent = sendto(sock_fd, data, data_len, 0,
                          (struct sockaddr *)&dst_addr, sizeof(dst_addr));
    return sent;                         // Количество отправленных байт или -1 | v7b8n9m0
}

int32_t udp_socket_recv(int32_t sock_fd, uint8_t *buf, uint16_t buf_len) {
    // Приём датаграммы, адрес отправителя не сохраняем | q1w2e3r4
    int32_t received = recvfrom(sock_fd, buf, buf_len, 0, NULL, NULL);
    return received;                     // Количество принятых байт или -1 | t5y6u7i8
}

void udp_socket_close(int32_t sock_fd) {
    close(sock_fd);                      // Закрытие сокета | o9p0a1s2
}