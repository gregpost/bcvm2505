// file: io_interface.h
// Интерфейс ввода-вывода: UDP, символьное устройство, poll

#ifndef IO_INTERFACE_H
#define IO_INTERFACE_H

#include <stdint.h>
#include <poll.h>
#include "yls_packet.h"

int send_to_230(const YlsRequestPacket* req);
int recv_from_230(uint8_t* buf, size_t buf_size);
int recv_from_240(uint8_t* buf, size_t buf_size);
int init_udp_sockets(void);
int init_control_sock(void);
int init_char_dev(int control_sock);
void setup_poll_fds(int* nfds, struct pollfd* fds, int control_sock);

#endif