// file: control.h
// Обработка управляющих пакетов: приём таймкодов по UDP

#ifndef CONTROL_H
#define CONTROL_H

#include <stdint.h>          // uint8_t
#include <sys/socket.h>      // struct sockaddr_in, socklen_t

void process_control_packet(int control_sock, uint8_t* buffer,
                            struct sockaddr_in* from_addr, socklen_t* from_len);

#endif