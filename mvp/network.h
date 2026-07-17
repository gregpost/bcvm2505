// file: network.h
// Обёртки для отправки/приёма через UDP или символьное устройство

#ifndef NETWORK_H
#define NETWORK_H

#include "config.h"
#include "yls_packet.h"

int send_to_230(const YlsRequestPacket* req);
int recv_from_230(uint8_t* buf, size_t buf_size);
int recv_from_240(uint8_t* buf, size_t buf_size);

#endif // NETWORK_H