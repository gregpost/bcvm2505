/**
 * network.h — приём UDP-пакетов на порту 15000
 */
#pragma once
#include <stdint.h>

void udp_init(void);
int udp_recv(uint8_t *buf, int max_len);