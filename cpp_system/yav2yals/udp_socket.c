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

int32_t udp_socket_send(int32_t sock_fd, const char *dst_ip, uint16_t dst_port,
                        const uint8_t *data, uint16_t data_len) {
    struct sockaddr_in dst_addr;         // Структура адреса назначения
    dst_addr.sin_family = AF_INET;       // Семейство IPv4
    dst_addr.sin_port = htons(dst_port); // Порт в сетевом порядке байт
    if (inet_pton(AF_INET, dst_ip, &dst_addr.sin_addr) != 1) { // Преобразование IP
        return -1;                       // Ошибка преобразования IP
    }

    // Отправка датаграммы
    int32_t sent = sendto(sock_fd, data, data_len, 0,
                          (struct sockaddr *)&dst_addr, sizeof(dst_addr));
    return sent;                         // Количество отправленных байт или -1
}

int32_t udp_socket_recv(int32_t sock_fd, uint8_t *buf, uint16_t buf_len) {
    // Приём датаграммы, адрес отправителя не сохраняем
    int32_t received = recvfrom(sock_fd, buf, buf_len, 0, NULL, NULL);
    return received;                     // Количество принятых байт или -1
}

void udp_socket_close(int32_t sock_fd) {
    close(sock_fd);                      // Закрытие сокета
}