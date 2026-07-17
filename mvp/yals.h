// file: yals.h
// Обработка ответов ЯЛС: частотная отправка и приём ответов от 230

#ifndef YALS_H
#define YALS_H

#include <poll.h>            // struct pollfd
#include <sys/socket.h>      // struct sockaddr_in
#include "yls_packet.h"      // YlsRequestPacket

void process_freq_send(YlsRequestPacket* pkt, int* has_pkt);
int process_yls_response(struct sockaddr_in from_addr, struct pollfd* fds_yls);

#endif