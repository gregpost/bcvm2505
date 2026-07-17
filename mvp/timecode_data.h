// file: timecode_data.h
// Данные таймкодов: массивы команд, таблица таймкодов по умолчанию

#ifndef TIMECODE_DATA_H
#define TIMECODE_DATA_H

#include "config.h"  // struct Timecode, struct TimecodeCommand, MAX_TIMECODES

extern struct TimecodeCommand timecode_commands[];
extern int timecode_command_count;
extern struct Timecode timecodes[MAX_TIMECODES];
extern const struct Timecode default_timecodes[];
extern const int default_timecode_count;

const char* get_current_command_name(void);

#endif