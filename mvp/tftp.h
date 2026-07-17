// file: tftp.h
// TFTP сервер: инициализация и обработка пакетов

#ifndef TFTP_H
#define TFTP_H

void init_tftp_sock(void);
void process_tftp_packet(void);

#endif