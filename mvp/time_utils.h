// file: time_utils.h
// Утилиты времени: форматирование, сохранение/загрузка смещения

#ifndef TIME_UTILS_H
#define TIME_UTILS_H

#include <stdint.h>  // uint32_t, uint64_t, int32_t
#include <stddef.h>  // size_t

uint64_t get_packet_time(void);
void format_time(uint32_t packet_no, char* buf, size_t bufsz);
void save_time_offset(void);
void load_time_offset(void);

#endif