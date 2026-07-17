// file: timecode_engine.c
// Реализация движка обработки таймкодов и команд

#include "timecode_engine.h"
#include <stdio.h>                  // sscanf, printf, fopen, fclose, fgets, snprintf

// ===== Приватные данные модуля =====

// Встроенный словарь команд (timecode_name -> byte7)
static struct TimecodeCommand timecode_commands[] = {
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
static int timecode_command_count = sizeof(timecode_commands) / sizeof(timecode_commands[0]);

// Активные таймкоды с временем жизни
struct ActiveTimecode active_timecodes[MAX_ACTIVE_TIMECODES]; // публичный массив

// ===== Публичные переменные модуля =====
struct Timecode timecodes[MAX_TIMECODES];
int timecode_count = 0;
int current_timecode_index = -1;
int timecode_active = 0;
int active_timecode_count = 0;
int command_duration_packets = 500 / 10; // COMMAND_DURATION_MS_DEFAULT / 10
int debug_mode = 0;
int stop_activated = 0;
int flight_countdown_mode = 0;
int timecode_sending = 0;
int64_t first_timecode_offset_packets = 0;
int64_t start_delay_packets = -1;
int start_time_h = -1, start_time_m = -1, start_time_s = -1;
uint64_t timecode_start_packet = 0; // соответствие типу в main и .h

// ===== Реализация публичных функций =====

uint8_t get_timecode_byte7(const char* name) {
    for (int i = 0; i < timecode_command_count; i++) {
        if (strcmp(timecode_commands[i].name, name) == 0) return timecode_commands[i].byte7;
    }
    return 0;
}

int timecode_commands_has_cmd(const char* name) {
    for (int i = 0; i < timecode_command_count; i++) {
        if (strcmp(timecode_commands[i].name, name) == 0) return 1;
    }
    return 0;
}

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
                // <DEBUG>
                // Обработка SET_UTC_TIME требует доступа к time_offset_sec и current_trigger_tact
                // Эти переменные остались в main_new.c, их обработка временно отключена
                // </DEBUG>
                if (sscanf(line, " SET_UTC_TIME = %d : %d : %d", &h, &m, &s) == 3) {
                    printf("[TC_ENGINE] SET_UTC_TIME: %02d:%02d:%02d (обработка в main)\n", h, m, s);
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
    // <DEBUG>
    printf("[TC_ENGINE] parse_timecode_data: загружено %d таймкодов\n", timecode_count);
    // </DEBUG>
}

void load_commands_from_file(const char* filename) {
    FILE* f = fopen(filename, "r");
    if (!f) {
        printf("Файл команд не найден: %s, использую встроенный словарь\n", filename);
        // <DEBUG>
        printf("[TC_ENGINE] load_commands_from_file: файл %s не найден\n", filename);
        // </DEBUG>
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
    // <DEBUG>
    printf("[TC_ENGINE] load_commands_from_file: загружено %d команд из %s\n", count, filename);
    // </DEBUG>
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
            uint8_t byte7 = get_timecode_byte7(timecodes[current_timecode_index].name);
            int has_cmd = timecode_commands_has_cmd(timecodes[current_timecode_index].name);
            if (has_cmd) {
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) {
                    active_timecodes[active_timecode_count].name = timecodes[current_timecode_index].name;
                    active_timecodes[active_timecode_count].lifetime_packets = (byte7 == 0x00) ? 0x7FFFFFFF : command_duration_packets;
                    active_timecodes[active_timecode_count].byte7 = (byte7 == 0x00) ? 0x00 : byte7;
                    active_timecode_count++;
                }
                if (debug_mode) {
                    printf("[DEBUG] ADD timecode: %s byte7=0x%02X lifetime=%d packets, active_count=%d, new_mask=0x%02X\n",
                           timecodes[current_timecode_index].name, (byte7 == 0x00) ? 0x00 : byte7,
                           (byte7 == 0x00) ? 0x7FFFFFFF : command_duration_packets,
                           active_timecode_count, calc_active_byte7());
                }
            }
            timecode_sending = has_cmd ? 1 : 0;
            if (timecodes[current_timecode_index].offset_ms == 0) {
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
            }
            // <DEBUG>
            printf("[TC_ENGINE] process_timecodes: timecode=%s elapsed=%d\n",
                   timecodes[current_timecode_index].name, elapsed_packets);
            // </DEBUG>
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
    // <DEBUG>
    if (debug_mode) {
        printf("[TC_ENGINE] update_active_timecodes: active_count=%d\n", active_timecode_count);
    }
    // </DEBUG>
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

int has_timecode_commands(void) {                              // проверяет, есть ли хотя бы одна команда в загруженных таймкодах | da5g
    for (int i = 0; i < timecode_count; i++) {                 // перебор всех загруженных таймкодов | da5g
        if (timecode_commands_has_cmd(timecodes[i].name)) return 1; // нашли команду — возвращаем истину | da5g
    }                                                          // | da5g
    return 0;                                                  // команд не найдено | da5g
}                                                              // | da5g

const char* get_system_state(void) {                           // возвращает строку состояния для журналирования | da5g
    if (timecode_count == 0) return "ОЖИДАНИЕ_ФАЙЛА";          // таймкоды ещё не загружены | da5g
    if (!timecode_active) return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА";  // таймкоды загружены, но старт ещё не произошёл | da5g
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) { // есть активный таймкод | da5g
        static char state_buf[64];                             // статический буфер для возврата строки | da5g
        snprintf(state_buf, sizeof(state_buf), "ТАЙМКОД_%s", timecodes[current_timecode_index].name); // форматируем имя | da5g
        return state_buf;                                      // возвращаем указатель на статический буфер | da5g
    }                                                          // | da5g
    return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА";                        // состояние по умолчанию | da5g
}                                                              // | da5g

const char* get_current_command_name(void) {                   // возвращает имя текущей выполняемой команды | da5g
    if (active_timecode_count > 0) {                           // есть активные таймкоды с ненулевым временем жизни | da5g
        for (int i = active_timecode_count - 1; i >= 0; i--) { // ищем с конца, чтобы найти последнюю добавленную команду | da5g
            if (active_timecodes[i].byte7 != 0 || strcmp(active_timecodes[i].name, "START_BIT7") != 0) { // исключаем START_BIT7 | da5g
                return active_timecodes[i].name;               // возвращаем имя найденной команды | da5g
            }                                                  // | da5g
        }                                                      // | da5g
        return active_timecodes[active_timecode_count - 1].name; // если все START_BIT7, возвращаем последнее имя | da5g
    }                                                          // | da5g
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) { // нет активных, но есть текущий таймкод | da5g
        return timecodes[current_timecode_index].name;         // возвращаем имя текущего таймкода | da5g
    }                                                          // | da5g
    return "—";                                                // нет ни активных, ни текущего — прочерк | da5g
}                                                              // | da5g

void load_timecodes(FILE* log_file, const char* commands_file) { // инициализация: загрузка команд и сброс состояния | da5g
    if (commands_file) {                                       // если указан файл команд через -cc | da5g
        load_commands_from_file(commands_file);                // загружаем команды из указанного файла | da5g
    } else {                                                   // иначе используем стандартный файл | da5g
        load_commands_from_file("commands.ini");               // загружаем команды из commands.ini | da5g
    }                                                          // | da5g
    timecode_count = 0;                                        // сбрасываем счётчик таймкодов перед ожиданием UDP/TFTP | da5g
    if (start_delay_packets >= 0) {                            // если в конфиге была задержка старта | da5g
        if (log_file) fprintf(log_file, "Задержка старта из конфига: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // лог в файл | da5g
    }                                                          // | da5g
    if (timecode_count > 0) {                                  // если таймкоды уже загружены (редкий случай) | da5g
        if (log_file) {                                        // если файл лога открыт | da5g
            fprintf(log_file, "Загружено таймкодов: %d\n", timecode_count); // пишем количество | da5g
            fprintf(log_file, "\n=== Полный список таймкодов ===\n"); // заголовок списка | da5g
            for (int i = 0; i < timecode_count; i++) {         // перебор всех таймкодов | da5g
                int32_t packets = timecodes[i].offset_ms;      // получаем смещение в пакетах | da5g
                fprintf(log_file, "  %2d. %s | %d пакетов (%d.%03d сек)\n", i + 1, timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // форматированный вывод | da5g
            }                                                  // | da5g
            int found_commands = 0;                            // флаг наличия команд | da5g
            for (int i = 0; i < timecode_count; i++) {         // перебор для поиска команд | da5g
                uint8_t byte7 = get_timecode_byte7(timecodes[i].name); // получаем byte7 команды | da5g
                if (byte7 != 0) {                              // если команда не нулевая | da5g
                    fprintf(log_file, "Команда: %s | таймкод: %d пакетов (%d.%03d сек)\n", timecodes[i].name, timecodes[i].offset_ms, timecodes[i].offset_ms / 100, abs(timecodes[i].offset_ms) % 100 * 10); // вывод команды | da5g
                    found_commands = 1;                        // отметили, что команды есть | da5g
                }                                              // | da5g
            }                                                  // | da5g
            if (!found_commands) fprintf(log_file, "В файле таймкодов не найдено ни одной команды из контейнера\n"); // предупреждение | da5g
        }                                                      // | da5g
    }                                                          // | da5g
    if (log_file) fflush(log_file);                            // сброс буфера лога на диск | da5g
}                                                              // | da5g

void print_countdown(uint32_t current_trigger_tact,            // вывод обратного отсчёта до старта | da5g
                     uint64_t first_timecode_packet,           // пакет первой команды | da5g
                     uint64_t schedule_packet,                 // пакет запланированного старта | da5g
                     uint64_t packet_counter,                  // текущий счётчик пакетов | da5g
                     void (*format_time_cb)(uint32_t, char*, size_t)) { // callback форматирования времени | da5g
    char tbuf[16];                                             // буфер для форматированного времени | da5g
    format_time_cb(current_trigger_tact, tbuf, sizeof(tbuf)); // форматируем текущее время через callback | da5g
    int64_t to_first = first_timecode_packet - packet_counter; // пакетов до первой команды | da5g
    int64_t to_start = schedule_packet - packet_counter;       // пакетов до старта | da5g
    printf("[%s] Время до первой команды: %lld сек. Время до старта: %lld сек\n", // вывод информации | da5g
           tbuf, (to_first + 99) / 100, (to_start + 99) / 100); // округление до секунд вверх | da5g
}                                                              // | da5g

void print_flight_countdown(uint32_t current_trigger_tact,     // вывод полётного времени после старта | da5g
                            uint64_t schedule_packet,          // пакет запланированного старта | da5g
                            uint64_t packet_counter,           // текущий счётчик пакетов | da5g
                            void (*format_time_cb)(uint32_t, char*, size_t)) { // callback форматирования времени | da5g
    char tbuf[16];                                             // буфер для форматированного времени | da5g
    format_time_cb(current_trigger_tact, tbuf, sizeof(tbuf)); // форматируем текущее время через callback | da5g
    int64_t to_start = schedule_packet - packet_counter;       // пакетов до старта (отрицательное после старта) | da5g
    const char* cmd = get_current_command_name();              // получаем имя текущей команды | da5g
    int64_t diff = (to_start + 99) / 100;                      // переводим в секунды с округлением | da5g
    if (stop_activated) {                                      // если активирован стоп | da5g
        diff = -diff;                                          // инвертируем знак для отображения времени полёта | da5g
    }                                                          // | da5g
    if (diff >= 0) {                                           // если ещё не стартовали | da5g
        printf("[%s] Команда %s. Время до старта: %lld сек\n", tbuf, cmd, diff); // вывод до старта | da5g
    } else {                                                   // если уже летим | da5g
        printf("[%s] Команда %s. Время полёта: %lld сек\n", tbuf, cmd, -diff); // вывод времени полёта | da5g
    }                                                          // | da5g
}                                                              // | da5g