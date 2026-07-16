// file: udp_transport.h
// UDP-транспорт для отправки и приёма пакетов

#ifndef UDP_TRANSPORT_H
#define UDP_TRANSPORT_H

#include <stddef.h>    // size_t
#include <stdint.h>    // uint8_t
#include <netinet/in.h> // struct sockaddr_in, socklen_t

// Инициализация UDP-сокетов, возвращает 0 при успехе
int udp_transport_init(void);

// Закрытие всех UDP-сокетов
void udp_transport_close(void);

// Отправка данных через send_sock на target_remote_addr
int udp_send_to_230(const uint8_t* data, size_t len);

// Неблокирующий приём от ЯЛС (230), возвращает размер или -1
int udp_recv_from_230(uint8_t* buf, size_t buf_size,
                      struct sockaddr_in* from, socklen_t* from_len);

// Неблокирующий приём от ЯНП (240), возвращает размер или -1
int udp_recv_from_240(uint8_t* buf, size_t buf_size, struct sockaddr_in* from, socklen_t* from_len);

// Получение файловых дескрипторов для poll
int udp_get_recv_fd(void);
int udp_get_send_fd(void);
const struct sockaddr_in* udp_get_target_addr(void);

#endif // UDP_TRANSPORT_H