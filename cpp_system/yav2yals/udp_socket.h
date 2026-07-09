// udp_socket.h — Интерфейс работы с UDP сокетом
#ifndef UDP_SOCKET_H
#define UDP_SOCKET_H

#include <stdint.h>                      // uint8_t, int32_t

// Инициализация UDP сокета, возвращает дескриптор или -1 при ошибке
int32_t udp_socket_init(const char *src_ip, uint16_t src_port);

// Отправка датаграммы на указанный адрес и порт
int32_t udp_socket_send(int32_t sock_fd, const char *dst_ip, uint16_t dst_port,
                        const uint8_t *data, uint16_t data_len);

// Приём датаграммы в буфер, возвращает количество принятых байт или -1
int32_t udp_socket_recv(int32_t sock_fd, uint8_t *buf, uint16_t buf_len);

// Закрытие сокета
void udp_socket_close(int32_t sock_fd);

#endif // UDP_SOCKET_H