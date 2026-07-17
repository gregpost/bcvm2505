// file: timecode.h
// Таймкоды: словарь команд, загрузка, обработка, активные маски

#ifndef TIMECODE_H
#define TIMECODE_H

#include "config.h"

// Словарь команд (timecode -> byte7)
extern struct TimecodeCommand timecode_commands[];
extern int timecode_command_count;

// Таймкоды циклограммы
extern struct Timecode timecodes[MAX_TIMECODES];
extern int timecode_count;
extern int timecode_active;
extern int32_t timecode_elapsed_packets;
extern int current_timecode_index;
extern const char* timecode_file;
extern const char* commands_file;
extern int64_t start_delay_packets;
extern int64_t schedule_delay_packets;
extern int start_time_h, start_time_m, start_time_s;
extern int timecode_sending;
extern int msb_set;
extern int64_t first_timecode_offset_packets;
extern uint64_t first_timecode_packet;
extern uint64_t timecode_start_packet;

// Активные таймкоды (маски)
extern struct { const char* name; int32_t lifetime_packets; uint8_t byte7; } active_timecodes[MAX_ACTIVE_TIMECODES];
extern int active_timecode_count;

// Функции
uint8_t get_timecode_byte7(const char* name);
int timecode_commands_has_cmd(const char* name);
int has_timecode_commands(void);
void load_commands_from_file(const char* filename);
void load_timecodes(void);
void parse_timecode_data(const char* data, ssize_t len);
void process_timecodes(int32_t elapsed_packets);
void update_active_timecodes(void);
uint8_t calc_active_byte7(void);
const char* get_system_state(void);

#endif // TIMECODE_H