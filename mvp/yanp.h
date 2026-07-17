// file: yanp.h
// Обработка триггеров ЯНП: приём и обработка пакетов от 240

#ifndef YANP_H
#define YANP_H

#include <stdint.h>       // uint8_t, uint32_t
#include <sys/socket.h>   // struct sockaddr_in
#include "yls_packet.h"   // YlsRequestPacket

int process_trigger(uint8_t* buffer, struct sockaddr_in* from_addr,
                    YlsRequestPacket* last_response_pkt, int* has_last_pkt);

#endif