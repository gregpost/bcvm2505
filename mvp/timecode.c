// file: timecode.c
// Обработка таймкодов: парсинг, загрузка, активация, вычисление масок

#include <stdio.h>        // printf, fprintf, fopen, fclose, sscanf, snprintf
#include <string.h>       // strlen, strncpy, memcpy, strcmp, strncmp, strstr
#include <stdint.h>       // int32_t, uint8_t, uint64_t
#include <stdlib.h>       // abs (не используется напрямую, но оставлен для совместимости)
#include "config.h"       // MAX_TIMECODES, MAX_TIMECODE_NAME, MAX_LINE, MAX_ACTIVE_TIMECODES, timecodes, timecode_count, ...
#include "timecode.h"     // собственные декларации
#include "kasu_protocol.h"// KASU_FLAG_* (для log_event может потребоваться, но log_event в main.c)

// Внешние функции из main.c, используемые здесь
extern void log_event(const char* msg);
extern void save_time_offset(void);

void parse_timecode_data(const char* data, ssize_t len) {
    timecode_count = 0;
    first_timecode_offset_packets = 0;
    start_delay_packets = -1;
    const char* p = data;
    const char* end = data + len;
    char line[MAX_LINE];
    while (p < end && timecode_count < MAX_TIMECODES) {
        const char* nl = p;
        while (nl < end && *nl != '\n' && *nl != '\r') nl++;
        size_t line_len = nl - p;
        if (line_len >= MAX_LINE) line_len = MAX_LINE - 1;
        if (line_len > 0) {
            memcpy(line, p, line_len);
            line[line_len] = '\0';
            if (strncmp(line, "SET_UTC_TIME", 12) == 0) {
                int h = 0, m = 0, s = 0;
                if (sscanf(line, " SET_UTC_TIME = %d : %d : %d", &h, &m, &s) == 3) {
                    int32_t target_sec = h * 3600 + m * 60 + s;
                    int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + overflow_compensation;
                    time_offset_sec = (int32_t)(target_sec - (abs_sec % 86400));
                    pending_target_sec = -1;
                    save_time_offset();
                    printf("Время установлено: %02d:%02d:%02d, смещение: %d сек\n", h, m, s, time_offset_sec);
                }
            } else if (strncmp(line, "START_UTC_TIME", 14) == 0) {
                sscanf(line, " START_UTC_TIME = %d : %d : %d", &start_time_h, &start_time_m, &start_time_s);
            } else if (strncmp(line, "START_DELAY_MS", 14) == 0) {
                int32_t delay_ms = 0;
                sscanf(line, " START_DELAY_MS = %d", &delay_ms);
                start_delay_packets = delay_ms / 10;
            } else {
                char name[MAX_TIMECODE_NAME];
                int32_t offset;
                if (sscanf(line, " %63[^=]= %d", name, &offset) == 2) {
                    size_t name_len = strlen(name);
                    while (name_len > 0 && name[name_len-1] == ' ') {
                        name[name_len-1] = '\0';
                        name_len--;
                    }
                    strncpy(timecodes[timecode_count].name, name, MAX_TIMECODE_NAME - 1);
                    timecodes[timecode_count].offset_ms = offset / 10;
                    if (timecode_count == 0) first_timecode_offset_packets = offset / 10;
                    timecode_count++;
                }
            }
        }
        p = nl;
        while (p < end && (*p == '\n' || *p == '\r')) p++;
    }
}

void load_timecodes(void) {
    if (commands_file) {
        load_commands_from_file(commands_file);
    } else {
        load_commands_from_file("commands.ini");
    }
    printf("Ожидание UDP пакета на порту %d\n", LOCAL_CONTROL_PORT);
    timecode_count = 0;

    if (timecode_count > 0) {
        printf("Загружено таймкодов: %d\n", timecode_count);
        if (log_file) {
            fprintf(log_file, "Загружено таймкодов: %d\n", timecode_count);
            fflush(log_file);
        }
    }
    if (start_delay_packets >= 0) {
        printf("Задержка старта из конфига: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10);
        if (log_file) fprintf(log_file, "Задержка старта из конфига: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10);
    }
    if (timecode_count > 0) {
        printf("\n=== Полный список таймкодов ===\n");
        if (log_file) fprintf(log_file, "\n=== Полный список таймкодов ===\n");
        for (int i = 0; i < timecode_count; i++) {
            int32_t packets = timecodes[i].offset_ms;
            printf("  %2d. %s | %d пакетов (%d.%03d сек)\n", i + 1, timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10);
            if (log_file) fprintf(log_file, "  %2d. %s | %d пакетов (%d.%03d сек)\n", i + 1, timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10);
        }

        int32_t packets = timecodes[0].offset_ms;
        printf("Стартовый таймкод: %s | таймкод: %d пакетов (%d.%03d сек)\n",
               timecodes[0].name, packets, packets / 100, abs(packets) % 100 * 10);
        fprintf(log_file, "Стартовый таймкод: %s | таймкод: %d пакетов (%d.%03d сек)\n",
                timecodes[0].name, packets, packets / 100, abs(packets) % 100 * 10);

        int found_commands = 0;
        for (int i = 0; i < timecode_count; i++) {
            uint8_t byte7 = get_timecode_byte7(timecodes[i].name);
            if (byte7 != 0) {
                packets = timecodes[i].offset_ms;
                printf("Команда: %s | таймкод: %d пакетов (%d.%03d сек)\n",
                       timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10);
                fprintf(log_file, "Команда: %s | таймкод: %d пакетов (%d.%03d сек)\n",
                        timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10);
                found_commands = 1;
            }
        }
        if (!found_commands) {
            fprintf(log_file, "В файле таймкодов не найдено ни одной команды из контейнера\n");
            printf("В файле таймкодов не найдено ни одной команды из контейнера\n");
        }
    }
    fflush(log_file);
}

int has_timecode_commands(void) {
    for (int i = 0; i < timecode_count; i++) {
        if (timecode_commands_has_cmd(timecodes[i].name)) return 1;
    }
    return 0;
}

int timecode_commands_has_cmd(const char* name) {
    for (int i = 0; i < timecode_command_count; i++) {
        if (strcmp(timecode_commands[i].name, name) == 0) return 1;
    }
    return 0;
}

uint8_t get_timecode_byte7(const char* name) {
    for (int i = 0; i < timecode_command_count; i++) {
        if (strcmp(timecode_commands[i].name, name) == 0) return timecode_commands[i].byte7;
    }
    return 0;
}

void load_commands_from_file(const char* filename) {
    FILE* f = fopen(filename, "r");
    if (!f) {
        printf("Файл команд не найден: %s, использую встроенный словарь\n", filename);
        return;
    }
    char line[MAX_LINE];
    int count = 0;
    while (fgets(line, sizeof(line), f) && count < MAX_TIMECODES) {
        size_t len = strlen(line);
        if (len > 0 && line[len-1] == '\n') line[len-1] = '\0';
        char name[MAX_TIMECODE_NAME];
        int byte7;
        if (sscanf(line, " %63[^=]= %x", name, &byte7) == 2) {
            size_t name_len = strlen(name);
            while (name_len > 0 && name[name_len-1] == ' ') {
                name[name_len-1] = '\0';
                name_len--;
            }
            strncpy(timecode_commands[count].name, name, MAX_TIMECODE_NAME - 1);
            timecode_commands[count].byte7 = (uint8_t)byte7;
            count++;
        }
    }
    fclose(f);
    timecode_command_count = count;
    printf("Загружено команд из файла: %d\n", count);
}

void process_timecodes(int32_t elapsed_packets) {
    int found = -1;
    for (int i = 0; i < timecode_count; i++) {
        if (elapsed_packets >= timecodes[i].offset_ms) {
            if (i + 1 >= timecode_count || elapsed_packets < timecodes[i + 1].offset_ms) {
                found = i; break;
            }
        } else {
            break;
        }
    }
    while (current_timecode_index < found) {
        current_timecode_index++;
        if (current_timecode_index >= 0) {
            char msg[128];
            uint8_t byte7 = get_timecode_byte7(timecodes[current_timecode_index].name);
            int has_cmd = (timecode_commands_has_cmd(timecodes[current_timecode_index].name));
            if (has_cmd) {
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d packets) | байт7: 0x%02X", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms, byte7);
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) {
                    active_timecodes[active_timecode_count].name = timecodes[current_timecode_index].name;
                    active_timecodes[active_timecode_count].lifetime_packets = (byte7 == 0x00) ? 0x7FFFFFFF : command_duration_packets;
                    active_timecodes[active_timecode_count].byte7 = (byte7 == 0x00) ? 0x00 : byte7;
                    active_timecode_count++;
                    if (debug_mode) {
                        printf("[DEBUG] ADD timecode: %s byte7=0x%02X lifetime=%d packets, active_count=%d, new_mask=0x%02X\n",
                               timecodes[current_timecode_index].name, (byte7 == 0x00) ? 0x00 : byte7,
                               (byte7 == 0x00) ? 0x7FFFFFFF : command_duration_packets,
                               active_timecode_count, calc_active_byte7());
                    }
                }
            } else {
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d packets) | команды нет", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms);
            }
            log_event(msg);
            timecode_sending = has_cmd ? 1 : 0;
            if (timecodes[current_timecode_index].offset_ms == 0) {
                log_event("СТАРТ");
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) {
                    active_timecodes[active_timecode_count].name = "START_BIT7";
                    active_timecodes[active_timecode_count].lifetime_packets = 0x7FFFFFFF;
                    active_timecodes[active_timecode_count].byte7 = 0x80;
                    active_timecode_count++;
                }
            }
            if (byte7 == 0x00 && has_cmd) {
                stop_activated = 1;
                flight_countdown_mode = 0;
                last_idle_print = 0;
            }
        }
    }
}

void update_active_timecodes(void) {
    int new_count = 0;
    for (int i = 0; i < active_timecode_count; i++) {
        active_timecodes[i].lifetime_packets--;
        if (active_timecodes[i].lifetime_packets > 0) {
            active_timecodes[new_count++] = active_timecodes[i];
        } else if (debug_mode) {
            printf("[DEBUG] EXPIRED timecode: %s, new_mask=0x%02X\n",
                   active_timecodes[i].name, calc_active_byte7() & ~active_timecodes[i].byte7);
        }
    }
    active_timecode_count = new_count;
}

void init_timecodes_and_schedule(void) {
    load_timecodes();
    if (timecode_count > 0) {
        if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) {
            int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s;
            int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation;
            int32_t current_sec = (int32_t)(abs_sec % 86400);
            int32_t diff_sec = target_sec - current_sec;
            if (diff_sec < 0) diff_sec += 86400;
            schedule_packet = packet_counter + diff_sec * 100;
            schedule_delay_packets = diff_sec * 100;
            first_timecode_packet = schedule_packet + first_timecode_offset_packets;
            scheduled_start = 1;
            countdown_mode = 1;
            last_countdown_print = 0;
            send_enabled = 0;
            timecode_active = 0;
            char tbuf[16];
            format_time(current_trigger_tact, tbuf, sizeof(tbuf));
            printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n",
                   tbuf, start_time_h, start_time_m, start_time_s, diff_sec,
                   (first_timecode_packet - packet_counter + 99) / 100);
        } else if (start_delay_packets >= 0) {
            schedule_packet = packet_counter + start_delay_packets;
            schedule_delay_packets = start_delay_packets;
            first_timecode_packet = schedule_packet + first_timecode_offset_packets;
            scheduled_start = 1;
            countdown_mode = 1;
            last_countdown_print = 0;
            send_enabled = 0;
            timecode_active = 0;
            char tbuf[16];
            format_time(current_trigger_tact, tbuf, sizeof(tbuf));
            printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n",
                   tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100);
        } else {
            schedule_packet = packet_counter + 1000;
            schedule_delay_packets = 1000;
            first_timecode_packet = schedule_packet + first_timecode_offset_packets;
            scheduled_start = 1;
            countdown_mode = 1;
            last_countdown_print = 0;
            send_enabled = 0;
            timecode_active = 0;
            char tbuf[16];
            format_time(current_trigger_tact, tbuf, sizeof(tbuf));
            printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n",
                   tbuf, (int64_t)10, (first_timecode_packet - packet_counter + 99) / 100);
        }
    }
}

uint8_t calc_active_byte7(void) {
    uint8_t result = 0;
    for (int i = 0; i < active_timecode_count; i++) {
        result |= active_timecodes[i].byte7;
    }
    uint8_t stop_mask = 0;
    for (int i = 0; i < active_timecode_count; i++) {
        if (active_timecodes[i].byte7 == 0x00) stop_mask = 0x80;
    }
    result &= ~stop_mask;
    return result;
}