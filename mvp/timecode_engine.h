// file: timecode_engine.h
// Модуль обработки таймкодов и команд

#ifndef TIMECODE_ENGINE_H
#define TIMECODE_ENGINE_H

#include <stdint.h>                 // uint8_t, int32_t, int64_t
#include <sys/types.h>              // ssize_t
#include <string.h>                 // memcpy, strcmp, strlen

#define MAX_TIMECODES 64
#define MAX_TIMECODE_NAME 128
#define MAX_LINE 256
#define MAX_ACTIVE_TIMECODES 64

// Структура одного таймкода
struct Timecode {
    char name[MAX_TIMECODE_NAME];
    int32_t offset_ms;
};

// Структура команды таймкода (имя -> byte7)
struct TimecodeCommand {
    char name[MAX_TIMECODE_NAME];
    uint8_t byte7;
};

// Структура активного таймкода (используется в get_current_command_name)
struct ActiveTimecode {
    const char* name;
    int32_t lifetime_packets;
    uint8_t byte7;
};

// Публичные поля (extern — определены в .c файле)
extern struct Timecode timecodes[MAX_TIMECODES];
extern int timecode_count;
extern int current_timecode_index;
extern int timecode_active;
extern int active_timecode_count;
extern struct ActiveTimecode active_timecodes[MAX_ACTIVE_TIMECODES];
extern int command_duration_packets;
extern int debug_mode;
extern int stop_activated;
extern int flight_countdown_mode;
extern int timecode_sending;
extern int64_t first_timecode_offset_packets;
extern int64_t start_delay_packets;
extern int start_time_h, start_time_m, start_time_s;
extern uint64_t timecode_start_packet; // приведено к uint64_t как в main

// Прототипы публичных функций
uint8_t get_timecode_byte7(const char* name);                 // получить byte7 по имени таймкода из словаря | da5g
int timecode_commands_has_cmd(const char* name);              // проверка наличия команды в словаре | da5g
int has_timecode_commands(void);                              // проверка: есть ли команды среди загруженных таймкодов | da5g
void parse_timecode_data(const char* data, ssize_t len);      // парсинг файла таймкодов из буфера | da5g
void load_commands_from_file(const char* filename);           // загрузка словаря команд из файла | da5g
void load_timecodes(FILE* log_file, const char* commands_file); // инициализация: загрузка команд и сброс состояния таймкодов | da5g
void process_timecodes(int32_t elapsed_packets);              // обработка таймкодов по истекшим пакетам | da5g
void update_active_timecodes(void);                           // обновление времени жизни активных таймкодов | da5g
uint8_t calc_active_byte7(void);                              // вычисление суммарной маски активных команд | da5g
const char* get_system_state(void);                           // возвращает текстовое состояние системы | da5g
const char* get_current_command_name(void);                   // возвращает имя текущей активной команды | da5g
void print_countdown(uint32_t current_trigger_tact,           // вывод обратного отсчёта до старта | da5g
                     uint64_t first_timecode_packet,          // пакет первой команды | da5g
                     uint64_t schedule_packet,                // пакет запланированного старта | da5g
                     uint64_t packet_counter,                 // текущий счётчик пакетов | da5g
                     void (*format_time_cb)(uint32_t, char*, size_t)); // callback форматирования времени | da5g
void print_flight_countdown(uint32_t current_trigger_tact,    // вывод полётного времени после старта | da5g
                            uint64_t schedule_packet,         // пакет запланированного старта | da5g
                            uint64_t packet_counter,          // текущий счётчик пакетов | da5g
                            void (*format_time_cb)(uint32_t, char*, size_t)); // callback форматирования времени | da5g

#endif // TIMECODE_ENGINE_H