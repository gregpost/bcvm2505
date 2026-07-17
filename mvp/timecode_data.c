// file: timecode_data.c
// Статические данные таймкодов и таблица по умолчанию

#include "timecode_data.h"  // собственные декларации
#include "config.h"         // MAX_TIMECODES, MAX_TIMECODE_NAME, struct Timecode
#include <string.h>         // strcmp

struct TimecodeCommand timecode_commands[] = {
    {"TIMECODE_1",  0x00},
    {"TIMECODE_2",  0x01},
    {"TIMECODE_3",  0x02},
    {"TIMECODE_4",  0x04},
    {"TIMECODE_5",  0x08},
    {"TIMECODE_6",  0x10},
    {"TIMECODE_7",  0x20},
    {"TIMECODE_8",  0x40},
    {"TIMECODE_9",  0x00},
    {"TIMECODE_10", 0x01},
    {"TIMECODE_11", 0x02},
    {"TIMECODE_12", 0x04},
    {"TIMECODE_13", 0x08},
    {"TIMECODE_14", 0x10},
    {"TIMECODE_15", 0x20},
    {"TIMECODE_16", 0x40},
    {"TIMECODE_17", 0x00},
    {"TIMECODE_18", 0x01},
    {"TIMECODE_19", 0x02},
    {"TIMECODE_20", 0x04},
    {"TIMECODE_21", 0x08},
    {"TIMECODE_22", 0x10},
    {"TIMECODE_23", 0x20},
    {"TIMECODE_24", 0x40},
    {"TIMECODE_25", 0x00},
    {"TIMECODE_26", 0x01},
    {"TIMECODE_27", 0x02},
    {"TIMECODE_28", 0x04},
    {"TIMECODE_29", 0x08},
    {"TIMECODE_30", 0x10},
    {"TIMECODE_31", 0x20},
    {"TIMECODE_32", 0x40},
    {"TIMECODE_33", 0x00}
};

int timecode_command_count = sizeof(timecode_commands) / sizeof(timecode_commands[0]);

struct Timecode timecodes[MAX_TIMECODES];
int timecode_count = 0;

const struct Timecode default_timecodes[] = {
    {"TIMECODE_1", -500},
    {"TIMECODE_2", -400},
    {"TIMECODE_3", -300},
    {"TIMECODE_4", -200},
    {"TIMECODE_5", -100},
    {"TIMECODE_6", 0},
    {"TIMECODE_7", 100},
    {"TIMECODE_8", 200},
    {"TIMECODE_9", 300},
    {"TIMECODE_10", 400},
    {"TIMECODE_11", 500},
    {"TIMECODE_12", 600},
    {"TIMECODE_13", 700},
    {"TIMECODE_14", 800},
    {"TIMECODE_15", 900},
    {"TIMECODE_16", 1000},
    {"TIMECODE_17", 1100},
    {"TIMECODE_18", 1200},
    {"TIMECODE_19", 1300},
    {"TIMECODE_20", 1400},
    {"TIMECODE_21", 1500},
    {"TIMECODE_22", 1600},
    {"TIMECODE_23", 1700},
    {"TIMECODE_24", 1800},
    {"TIMECODE_25", 1900},
    {"TIMECODE_26", 2000},
    {"TIMECODE_27", 2100},
    {"TIMECODE_28", 2200},
    {"TIMECODE_29", 2300},
    {"TIMECODE_30", 2400},
    {"TIMECODE_31", 2500},
    {"TIMECODE_32", 2600},
    {"TIMECODE_33", 2700}
};

const int default_timecode_count = sizeof(default_timecodes) / sizeof(default_timecodes[0]);

const char* get_current_command_name(void) {
    extern int active_timecode_count;
    extern struct active_timecode_t active_timecodes[];
    extern int current_timecode_index;
    extern int timecode_count;
    if (active_timecode_count > 0) {
        for (int i = active_timecode_count - 1; i >= 0; i--) {
            if (active_timecodes[i].byte7 != 0 || strcmp(active_timecodes[i].name, "START_BIT7") != 0) {
                return active_timecodes[i].name;
            }
        }
        return active_timecodes[active_timecode_count - 1].name;
    }
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) {
        return timecodes[current_timecode_index].name;
    }
    return "—";
}