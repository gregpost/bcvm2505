// file: kasu_handler.h
// Обработка команд и диагностики КАСУ

#ifndef KASU_HANDLER_H
#define KASU_HANDLER_H

#include <stdint.h>  // uint8_t, uint32_t

void kasu_process_incoming(void);
void kasu_send_diag_if_fresh(int yls_fresh_this_tact, uint8_t last_command);
void kasu_update_step_and_flags(void);
void init_kasu_sock(void);
void cleanup(int control_sock);

#endif