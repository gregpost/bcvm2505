// file: log_utils.h
// Функции логирования, вывода countdown, signal_handler

#ifndef LOG_UTILS_H
#define LOG_UTILS_H

#include <stdio.h>   // FILE
#include <stdint.h>  // uint16_t, uint8_t

void log_bytes(FILE* out, uint16_t size, const uint8_t* data);
void log_event(const char* msg);
void log_packet_received(void);
void print_countdown(void);
void print_flight_countdown(void);
const char* get_system_state(void);
void signal_handler(int sig);
void print_help(void);
void print_loss_stats(void);
void check_start_conditions(void);
void update_flight_countdown(void);
void process_control_packet(int control_sock, uint8_t* buffer, struct sockaddr_in* from_addr, socklen_t* from_len);

#endif