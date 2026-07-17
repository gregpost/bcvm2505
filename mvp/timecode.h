// file: timecode.h
// Декларации функций обработки таймкодов

#ifndef TIMECODE_H
#define TIMECODE_H

#include <stdint.h>  // int32_t, uint8_t

void parse_timecode_data(const char* data, ssize_t len);
void load_timecodes(void);
int has_timecode_commands(void);
int timecode_commands_has_cmd(const char* name);
uint8_t get_timecode_byte7(const char* name);
uint8_t calc_active_byte7(void);
void load_commands_from_file(const char* filename);
void process_timecodes(int32_t elapsed_packets);
void update_active_timecodes(void);
void init_timecodes_and_schedule(void);

#endif