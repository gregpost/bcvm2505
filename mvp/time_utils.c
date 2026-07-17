// file: time_utils.c
// Реализация утилит времени

#include <stdio.h>       // printf, fprintf, fopen, fclose, fscanf
#include <stdint.h>      // uint32_t, int64_t, int32_t
#include "config.h"      // packet_counter, time_offset_sec, overflow_compensation, time_offset_file
#include "time_utils.h"  // собственные декларации

uint64_t get_packet_time(void) {
    extern uint32_t packet_counter;
    return packet_counter;
}

void format_time(uint32_t packet_no, char* buf, size_t bufsz) {
    extern int32_t time_offset_sec;
    extern int32_t overflow_compensation;
    int64_t abs_sec = (int64_t)(packet_no / 100) + time_offset_sec + overflow_compensation;
    while (abs_sec < 0) abs_sec += 86400;
    uint32_t sec = (uint32_t)(abs_sec % 86400);
    snprintf(buf, bufsz, "%02u:%02u:%02u", sec / 3600, (sec / 60) % 60, sec % 60);
}

void save_time_offset(void) {
    extern int32_t time_offset_sec;
    extern const char* time_offset_file;
    FILE* f = fopen(time_offset_file, "w");
    if (f) {
        int32_t sec = (time_offset_sec % 86400 + 86400) % 86400;
        fprintf(f, "%02d:%02d:%02d\n", sec / 3600, (sec / 60) % 60, sec % 60);
        fclose(f);
    }
}

void load_time_offset(void) {
    extern int32_t time_offset_sec;
    extern const char* time_offset_file;
    FILE* f = fopen(time_offset_file, "r");
    if (f) {
        int h = 0, m = 0, s = 0;
        if (fscanf(f, "%d:%d:%d", &h, &m, &s) == 3) {
            time_offset_sec = h * 3600 + m * 60 + s;
            printf("Загружено смещение времени: %02d:%02d:%02d (%d сек)\n", h, m, s, time_offset_sec);
        }
        fclose(f);
    }
}