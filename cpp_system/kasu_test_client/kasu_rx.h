/**
 * kasu_rx.h — приём командных кадров КАСУ
 */
#pragma once
#include <stdint.h>

void kasu_rx_init(uint16_t port);
void kasu_rx_poll(void);