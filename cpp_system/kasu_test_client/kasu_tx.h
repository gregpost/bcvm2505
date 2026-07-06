/**
 * kasu_tx.h — отправка диагностических кадров КАСУ
 */
#pragma once
#include <stdint.h>

void kasu_tx_init(const char *ip, uint16_t port);
void kasu_tx_send_diag(uint32_t tick, uint16_t step, uint8_t flags,
                       uint8_t last_cmd_seq, const uint8_t *segs, int segs_len);