// udp_socket.c — Реализация UDP сокета на BSD-сокетах
#include "udp_socket.h"                  // udp_socket_init, udp_socket_send, udp_socket_recv, udp_socket_close

#include <sys/socket.h>                  // socket, AF_INET, SOCK_DGRAM, sockaddr_in, sendto, recvfrom
#include <arpa/inet.h>                   // inet_pton, htons
#include <unistd.h>                      // close

int32_t udp_socket_init(const char *src_ip, uint16_t src_port) {
    int32_t sock_fd = socket(AF_INET, SOCK_DGRAM, 0); // Создание UDP сокета
    if (sock_fd < 0) {
        return -1;                       // Ошибка создания сокета
    }

    struct sockaddr_in src_addr;         // Структура адреса источника
    src_addr.sin_family = AF_INET;       // Семейство IPv4
    src_addr.sin_port = htons(src_port); // Порт в сетевом порядке байт
    if (inet_pton(AF_INET, src_ip, &src_addr.sin_addr) != 1) { // Преобразование IP
        close(sock_fd);                  // Закрыть сокет при ошибке адреса
        return -1;                       // Ошибка преобразования IP
    }

    if (bind(sock_fd, (struct sockaddr *)&src_addr, sizeof(src_addr)) < 0) { // Привязка к адресу
        close(sock_fd);                  // Закрыть сокет при ошибке bind
        return -1;                       // Ошибка привязки
    }

    return sock_fd;                      // Возврат дескриптора сокета
}
// ...