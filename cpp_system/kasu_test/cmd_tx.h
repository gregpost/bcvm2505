/**
 * cmd_tx.h — отправка командных кадров КАСУ
 */
#pragma once
#include <stdint.h>

void cmd_tx_init(const char *ip, uint16_t port);
void cmd_tx_send(uint8_t desired_fuse, uint8_t cmd_seq, uint32_t op_seq);