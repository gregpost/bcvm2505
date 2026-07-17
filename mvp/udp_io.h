// file: udp_io.h
// Обёртки UDP/СУ обмена: отправка 80 байт, приём 1432 и 100 байт

#ifndef UDP_IO_H
#define UDP_IO_H

#include <stdint.h>  // uint8_t, size_t
#include "yls_packet.h"  // YlsRequestPacket

int send_to_230(const YlsRequestPacket* req);
int recv_from_230(uint8_t* buf, size_t buf_size);
int recv_from_240(uint8_t* buf, size_t buf_size);

#endif