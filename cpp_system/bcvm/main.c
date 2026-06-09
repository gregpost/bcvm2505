// file: main.c
// UDP trigger handler with dynamic source filtering, scheduled start, timecode file, and alternating byte7 pattern

#include <arpa/inet.h>              // htonl, ntohl, inet_ntop, inet_pton
#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t
#include <string.h>                 // memset, strcmp, strncpy, strtok
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM
#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF
#include <unistd.h>                 // close, usleep
#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose, sscanf
#include <poll.h>                   // pollfd, poll, POLLIN
#include <time.h>                   // time, localtime, tm, gmtime, mktime
#include <stdlib.h>                 // abs

#define PROGRAM_VERSION "1.6.4"
#define BUFFER_SIZE 65536
#define TRIGGER_IP "192.168.17.240"
#define LOCAL_TRIGGER_PORT 100
#define REMOTE_TRIGGER_PORT 200
#define TARGET_IP "192.168.17.230"
#define LOCAL_TARGET_PORT 200
#define REMOTE_TARGET_PORT 101
#define LOCAL_CONTROL_PORT 4000
#define PAYLOAD_SIZE 152
#define PATTERN_PHASE1_PACKETS_DEFAULT 50
#define COMMAND_DURATION_MS_DEFAULT 500
#define BYTE7_PHASE1 0x1F
#define BYTE7_PHASE2 0xE0
#define MAX_TIMECODES 64
#define MAX_TIMECODE_NAME 128
#define MAX_LINE 256

struct YVToYLSPacket {
    uint8_t  yls_index;
    uint8_t  command;
    uint32_t counter;
    uint8_t  yps_mask_BKHO_A;
    uint8_t  yps_mask[12];
    int16_t  ykp_angel[12][2];
    uint8_t  yaz_data[12];
    uint32_t trigger_number;
    uint8_t  reserv[69];
} __attribute__((packed));

struct Timecode {
    char name[MAX_TIMECODE_NAME];
    int32_t offset_ms;
};

struct TimecodeCommand {
    char name[MAX_TIMECODE_NAME];
    uint8_t byte7;
};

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

static volatile sig_atomic_t running = 1;
static volatile sig_atomic_t send_enabled = 0;
static volatile sig_atomic_t scheduled_start = 0;
static time_t schedule_time = 0;
static int log_to_console = 0;
static int no_log = 0;
static FILE* log_file = NULL;
static int freq_interval_us = 0;
static uint32_t allowed_control_ip = 0;
static int immediate_start = 0;
static int pattern_phase = 0;
static int pattern_packet_count = 0;
static int pattern_phase1_duration = PATTERN_PHASE1_PACKETS_DEFAULT;
static int countdown_mode = 0;
static time_t last_countdown_print = 0;
static time_t last_idle_print = 0;
static int send_sock = -1;
static struct sockaddr_in target_remote_addr;

static struct Timecode timecodes[MAX_TIMECODES];
static int timecode_count = 0;
static int timecode_active = 0;
static int32_t timecode_elapsed_ms = 0;
static int current_timecode_index = -1;
static const char* timecode_file = NULL;
static int tc_flag = 0;
static const char* commands_file = NULL;
static int start_hour = -1;
static int start_min = -1;
static int start_sec = -1;
static int start_time_parsed = 0;
static int start_delay_ms = -1;
static int32_t schedule_delay_ms = 0;
static int timecode_sending = 0;
static int msb_set = 0;
static int first_timecode_offset_ms = 0;
static time_t first_timecode_time = 0;
static time_t timecode_start_time = 0;
static struct timespec timecode_start_mono;
static struct timespec program_start_mono;
static struct timespec journal_start_mono;
static uint32_t packet_counter = 0;
#define MAX_JOURNAL_ENTRIES 1000000
static char journal[MAX_JOURNAL_ENTRIES][256];
static int journal_count = 0;
static int cmd_sent_counter = 0;
static int command_duration_ms = COMMAND_DURATION_MS_DEFAULT;
static int debug_mode = 0;
static int debug_full = 0;
static int save_timecodes_enabled = 0;
static const char* save_timecodes_file = NULL;
static int no_accumulate = 0;
#define MAX_ACTIVE_TIMECODES 64
static struct {
    const char* name;
    int32_t lifetime_ms;
    uint8_t byte7;
} active_timecodes[MAX_ACTIVE_TIMECODES];
static int active_timecode_count = 0;
static time_t last_debug_print = 0;
static time_t last_active_debug_print = 0;
static time_t last_debug_byte7_print = 0;
static int test_mode = 0;
static int test_byte7_toggle = 0;
static uint32_t test_packet_counter = 0;

void signal_handler(int sig) {
    (void)sig;
    if (send_sock >= 0) {
        struct YVToYLSPacket stop_pkt;
        memset(&stop_pkt, 0, sizeof(stop_pkt));
        stop_pkt.yls_index = 1;
        stop_pkt.command = 8;
        stop_pkt.yps_mask_BKHO_A = 0xFF;
        stop_pkt.yps_mask[0] = 0;
        sendto(send_sock, &stop_pkt, sizeof(stop_pkt), 0,
               (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
        usleep(100000);
    }
    if (save_timecodes_enabled && journal_count > 0 && save_timecodes_file) {
        FILE* jf = fopen(save_timecodes_file, "w");
        if (jf) {
            int i = 0;
            while (i < journal_count) {
                int first_of_group = i;
                const char* first_line = journal[i];
                const char* state_start = strstr(first_line, "State: ");
                int j = i;
                while (j + 1 < journal_count) {
                    const char* next_state_start = strstr(journal[j + 1], "State: ");
                    if (!state_start || !next_state_start) break;
                    if (strcmp(state_start, next_state_start) != 0) break;
                    j++;
                }
                if (j > first_of_group) {
                    fprintf(jf, "%s\n", journal[first_of_group]);
                    fprintf(jf, "...\n");
                    fprintf(jf, "%s\n", journal[j]);
                } else {
                    fprintf(jf, "%s\n", journal[i]);
                }
                i = j + 1;
            }
            fclose(jf);
            printf("Журнал сохранён в %s (%d записей)\n", save_timecodes_file, journal_count);
        }
    }
    running = 0;
}

void fill_response_packet(struct YVToYLSPacket* pkt, uint32_t trigger_tact, uint8_t byte7_value) {
    memset(pkt, 0, sizeof(*pkt));
    pkt->yls_index = 1;
    pkt->command = 8;
    pkt->counter = htonl(trigger_tact);
    pkt->yps_mask_BKHO_A = 0xFF;
    pkt->yps_mask[0] = byte7_value;
    pkt->trigger_number = htonl(trigger_tact);
}

static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) {
    if (no_log) return;
    fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u\n",
            size, data[0], data[1], data[2], data[3], data[4],
            data[5], data[6], data[7], data[8], data[9], data[10]);
    fflush(out);
}

static long long get_program_elapsed_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (ts.tv_sec - program_start_mono.tv_sec) * 1000LL + (ts.tv_nsec - program_start_mono.tv_nsec) / 1000000;
}

static const char* get_system_state(void) {
    if (timecode_count == 0) return "ОЖИДАНИЕ_ФАЙЛА";
    if (!timecode_active) return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА";
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) {
        static char state_buf[64];
        snprintf(state_buf, sizeof(state_buf), "ТАЙМКОД_%s", timecodes[current_timecode_index].name);
        return state_buf;
    }
    return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА";
}

static void log_packet_received(void) {
    time_t now = time(NULL);
    struct tm utc_tm;
    gmtime_r(&now, &utc_tm);
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long long elapsed_ms = (ts.tv_sec - journal_start_mono.tv_sec) * 1000LL + (ts.tv_nsec - journal_start_mono.tv_nsec) / 1000000;
    const char* state = get_system_state();
    char msg[256];
    snprintf(msg, sizeof(msg), "PACKET#%u Elapsed: %lld ms UTC: [%04d-%02d-%02d %02d:%02d:%02d] State: %s",
             packet_counter, elapsed_ms,
             utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
             utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, state);
    if (save_timecodes_enabled && journal_count < MAX_JOURNAL_ENTRIES) {
        strncpy(journal[journal_count], msg, sizeof(journal[journal_count]) - 1);
        journal[journal_count][sizeof(journal[journal_count]) - 1] = '\0';
        journal_count++;
    }
    if (log_to_console) printf("%s\n", msg);
}

static void log_event(const char* msg) {
    time_t now = time(NULL);
    struct tm utc_tm;
    gmtime_r(&now, &utc_tm);
    fprintf(log_file, "[%04d-%02d-%02d %02d:%02d:%02d UTC] %s\n",
            utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
            utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, msg);
    fflush(log_file);
    printf("[%04d-%02d-%02d %02d:%02d:%02d UTC] %s\n",
           utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
           utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, msg);
}

static void print_countdown(time_t first_tc_time, int32_t ms_to_first) {
    time_t now = time(NULL);
    time_t diff = first_tc_time - now;
    struct tm utc_now;
    gmtime_r(&now, &utc_now);
    struct tm utc_tc;
    gmtime_r(&first_tc_time, &utc_tc);
    printf("[%04d-%02d-%02d %02d:%02d:%02d UTC] До первого таймкода: %ld.%03d сек | Первый таймкод UTC: %04d-%02d-%02d %02d:%02d:%02d\n",
           utc_now.tm_year + 1900, utc_now.tm_mon + 1, utc_now.tm_mday,
           utc_now.tm_hour, utc_now.tm_min, utc_now.tm_sec,
           (long)diff, abs(ms_to_first) % 1000,
           utc_tc.tm_year + 1900, utc_tc.tm_mon + 1, utc_tc.tm_mday,
           utc_tc.tm_hour, utc_tc.tm_min, utc_tc.tm_sec);
}

static uint8_t get_timecode_byte7(const char* name);

static const struct Timecode default_timecodes[] = {
    {"TIMECODE_1", -5000},
    {"TIMECODE_2", -4000},
    {"TIMECODE_3", -3000},
    {"TIMECODE_4", -2000},
    {"TIMECODE_5", -1000},
    {"TIMECODE_6", 0},
    {"TIMECODE_7", 1000},
    {"TIMECODE_8", 2000},
    {"TIMECODE_9", 3000},
    {"TIMECODE_10", 4000},
    {"TIMECODE_11", 5000},
    {"TIMECODE_12", 6000},
    {"TIMECODE_13", 7000},
    {"TIMECODE_14", 8000},
    {"TIMECODE_15", 9000},
    {"TIMECODE_16", 10000},
    {"TIMECODE_17", 11000},
    {"TIMECODE_18", 12000},
    {"TIMECODE_19", 13000},
    {"TIMECODE_20", 14000},
    {"TIMECODE_21", 15000},
    {"TIMECODE_22", 16000},
    {"TIMECODE_23", 17000},
    {"TIMECODE_24", 18000},
    {"TIMECODE_25", 19000},
    {"TIMECODE_26", 20000},
    {"TIMECODE_27", 21000},
    {"TIMECODE_28", 22000},
    {"TIMECODE_29", 23000},
    {"TIMECODE_30", 24000},
    {"TIMECODE_31", 25000},
    {"TIMECODE_32", 26000},
    {"TIMECODE_33", 27000}
};
static const int default_timecode_count = sizeof(default_timecodes) / sizeof(default_timecodes[0]);

static void load_commands_from_file(const char* filename);
static void parse_timecode_data(const char* data, ssize_t len);

static void parse_timecode_data(const char* data, ssize_t len) {
    timecode_count = 0;
    first_timecode_offset_ms = 0;
    start_time_parsed = 0;
    start_delay_ms = -1;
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
            if (strncmp(line, "START_UTC_TIME", 14) == 0) {
                int h = -1, m = -1, s = -1;
                if (sscanf(line, " START_UTC_TIME = %d : %d : %d", &h, &m, &s) == 3) {
                    start_hour = h; start_min = m; start_sec = s;
                    start_time_parsed = 1;
                }
            } else if (strncmp(line, "START_DELAY_MS", 14) == 0) {
                sscanf(line, " START_DELAY_MS = %d", &start_delay_ms);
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
                    timecodes[timecode_count].offset_ms = offset;
                    if (timecode_count == 0) first_timecode_offset_ms = offset;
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
    if (tc_flag) {
        if (timecode_file) {
            printf("Чтение файла таймкодов: %s\n", timecode_file);
            FILE* f = fopen(timecode_file, "r");
            if (!f) {
                printf("Файл таймкодов не найден: %s\n", timecode_file);
                if (log_file) fprintf(log_file, "Файл таймкодов не найден: %s\n", timecode_file);
                return;
            }
            fseek(f, 0, SEEK_END);
            long fsize = ftell(f);
            fseek(f, 0, SEEK_SET);
            char* fdata = (char*)malloc(fsize + 1);
            if (fdata) {
                fread(fdata, 1, fsize, f);
                fdata[fsize] = '\0';
                parse_timecode_data(fdata, fsize);
                free(fdata);
            }
            fclose(f);
        } else {
            printf("Файл таймкодов не указан, загружаю значения по умолчанию из timecodes.ini\n");
            FILE* f = fopen("timecodes.ini", "r");
            if (f) {
                fseek(f, 0, SEEK_END);
                long fsize = ftell(f);
                fseek(f, 0, SEEK_SET);
                char* fdata = (char*)malloc(fsize + 1);
                if (fdata) {
                    fread(fdata, 1, fsize, f);
                    fdata[fsize] = '\0';
                    parse_timecode_data(fdata, fsize);
                    free(fdata);
                }
                fclose(f);
            } else {
                printf("Файл timecodes.ini не найден, ожидание данных на порту %d\n", LOCAL_CONTROL_PORT);
                timecode_count = 0;
            }
        }
    } else {
        printf("Флаг -tc не указан, ожидание данных на порту %d\n", LOCAL_CONTROL_PORT);
        timecode_count = 0;
    }

    printf("Загружено таймкодов: %d\n", timecode_count);
    if (start_time_parsed) {
        printf("Время старта из конфига: %02d:%02d:%02d UTC\n", start_hour, start_min, start_sec);
    }
    if (start_delay_ms >= 0) {
        printf("Задержка старта из конфига: %d мс\n", start_delay_ms);
    }
    if (log_file) {
        fprintf(log_file, "Загружено таймкодов: %d\n", timecode_count);
        if (start_time_parsed) fprintf(log_file, "Время старта из конфига: %02d:%02d:%02d UTC\n", start_hour, start_min, start_sec);
        if (start_delay_ms >= 0) fprintf(log_file, "Задержка старта из конфига: %d мс\n", start_delay_ms);
        fflush(log_file);
    }
    printf("\n=== Полный список таймкодов ===\n");
    if (log_file) fprintf(log_file, "\n=== Полный список таймкодов ===\n");
    for (int i = 0; i < timecode_count; i++) {
        int32_t ms = timecodes[i].offset_ms;
        printf("  %2d. %s | %d мс (%d.%03d сек)\n", i + 1, timecodes[i].name, ms, ms / 1000, abs(ms) % 1000);
        if (log_file) fprintf(log_file, "  %2d. %s | %d мс (%d.%03d сек)\n", i + 1, timecodes[i].name, ms, ms / 1000, abs(ms) % 1000);
    }

    if (timecode_count > 0) {
        int32_t ms = timecodes[0].offset_ms;
        printf("Стартовый таймкод: %s | таймкод: %d мс (%d.%03d сек)\n",
               timecodes[0].name, ms, ms / 1000, abs(ms) % 1000);
        fprintf(log_file, "Стартовый таймкод: %s | таймкод: %d мс (%d.%03d сек)\n",
                timecodes[0].name, ms, ms / 1000, abs(ms) % 1000);
    }

    // выводим только команды, найденные в контейнере
    int found_commands = 0;
    for (int i = 0; i < timecode_count; i++) {
        uint8_t byte7 = get_timecode_byte7(timecodes[i].name);
        if (byte7 != 0) {
            int32_t ms = timecodes[i].offset_ms;
            printf("Команда: %s | таймкод: %d мс (%d.%03d сек)\n",
                   timecodes[i].name, ms, ms / 1000, abs(ms) % 1000);
            fprintf(log_file, "Команда: %s | таймкод: %d мс (%d.%03d сек)\n",
                    timecodes[i].name, ms, ms / 1000, abs(ms) % 1000);
            found_commands = 1;
        }
    }
    if (!found_commands && timecode_count > 0) {
        fprintf(log_file, "В файле таймкодов не найдено ни одной команды из контейнера\n");
        printf("В файле таймкодов не найдено ни одной команды из контейнера\n");
    }
    fflush(log_file);
}

static int has_timecode_commands(void) {
    for (int i = 0; i < timecode_count; i++) {
        if (get_timecode_byte7(timecodes[i].name) != 0) return 1;
    }
    return 0;
}

static uint8_t get_timecode_byte7(const char* name) {
    for (int i = 0; i < timecode_command_count; i++) {
        if (strcmp(timecode_commands[i].name, name) == 0) return timecode_commands[i].byte7;
    }
    return 0;
}

static uint8_t calc_active_byte7(void);

static void load_commands_from_file(const char* filename) {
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

static void process_timecodes(int32_t elapsed_ms) {
    int found = -1;
    for (int i = 0; i < timecode_count; i++) {
        if (elapsed_ms >= timecodes[i].offset_ms) {
            if (i + 1 >= timecode_count || elapsed_ms < timecodes[i + 1].offset_ms) {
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
            if (byte7 != 0) {
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d ms) | байт7: 0x%02X", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms, byte7);
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) {
                    active_timecodes[active_timecode_count].name = timecodes[current_timecode_index].name;
                    active_timecodes[active_timecode_count].lifetime_ms = command_duration_ms;
                    active_timecodes[active_timecode_count].byte7 = byte7;
                    active_timecode_count++;
                    if (debug_mode) {
                        printf("[DEBUG] ADD timecode: %s byte7=0x%02X lifetime=%d ms, active_count=%d, new_mask=0x%02X\n",
                               timecodes[current_timecode_index].name, byte7, command_duration_ms,
                               active_timecode_count, calc_active_byte7());
                    }
                }
            } else {
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d ms) | команды нет", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms);
            }
            log_event(msg);
            timecode_sending = (byte7 != 0) ? 1 : 0;
            if (timecodes[current_timecode_index].offset_ms == 0) {
                log_event("Старт");
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) {
                    active_timecodes[active_timecode_count].name = "START_BIT7";
                    active_timecodes[active_timecode_count].lifetime_ms = 0x7FFFFFFF;
                    active_timecodes[active_timecode_count].byte7 = 0x80;
                    active_timecode_count++;
                }
            }
        }
    }
}

static void update_active_timecodes(void) {
    int new_count = 0;
    for (int i = 0; i < active_timecode_count; i++) {
        active_timecodes[i].lifetime_ms -= 10;
        if (active_timecodes[i].lifetime_ms > 0) {
            active_timecodes[new_count++] = active_timecodes[i];
        } else if (debug_mode) {
            printf("[DEBUG] EXPIRED timecode: %s, new_mask=0x%02X\n",
                   active_timecodes[i].name, calc_active_byte7() & ~active_timecodes[i].byte7);
        }
    }
    active_timecode_count = new_count;
}

static uint8_t calc_active_byte7(void) {
    uint8_t result = 0;
    for (int i = 0; i < active_timecode_count; i++) {
        result |= active_timecodes[i].byte7;
    }
    return result;
}

int main(int argc, char* argv[]) {
    int i;

    printf("yav_client v%s\n", PROGRAM_VERSION);

    time_t startup_time = time(NULL);
    struct tm* utc_tm = gmtime(&startup_time);
    printf("Startup UTC: %04d-%02d-%02d %02d:%02d:%02d\n",
           utc_tm->tm_year + 1900, utc_tm->tm_mon + 1, utc_tm->tm_mday,
           utc_tm->tm_hour, utc_tm->tm_min, utc_tm->tm_sec);

    clock_gettime(CLOCK_MONOTONIC, &program_start_mono);
    clock_gettime(CLOCK_MONOTONIC, &journal_start_mono);
    log_file = fopen("log.txt", "w");
    if (!log_file) {
        fprintf(stderr, "Cannot open log.txt for writing\n");
        return 1;
    }
    setvbuf(log_file, NULL, _IONBF, 0);

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("yav_client v%s\n\n", PROGRAM_VERSION);
            printf("Использование: yav_client [опции]\n\n");
            printf("Опции:\n");
            printf("  -h, --help           Показать эту справку\n");
            printf("  -l, --log-console    Дублировать логи в консоль\n");
            printf("  -n, --no-log         Отключить логирование пакетов\n");
            printf("  -d, --debug          Включить отладочный вывод\n");
            printf("  -df, --debug-full    Расширенный отладочный вывод 4 раза/сек\n");
            printf("  -na, --no-accumulate Не суммировать маски светодиодов\n");
            printf("  -st, --save-timecodes [файл]  Сохранить журнал пакетов в файл (по умолчанию log.txt)\n");
            printf("  -f <Гц>              Частота отправки пакетов (0 = по триггеру)\n");
            printf("  -p <мс>              Длительность горения светодиодов в мс\n");
            printf("  -c <октет>           Последний октет IP для команд (192.168.17.X)\n");
            printf("  -i                   Немедленный старт по команде\n");
            printf("  -s                   Включить отправку при старте\n");
            printf("  -tc <файл>           Файл таймкодов\n");
            printf("  -cc <файл>           Файл словаря команд (timecode=byte7)\n");
            fclose(log_file);
            return 0;
        }
    }
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--log-console") == 0 || strcmp(argv[i], "-l") == 0) {
            log_to_console = 1;
        } else if (strcmp(argv[i], "--no-log") == 0 || strcmp(argv[i], "-n") == 0) {
            no_log = 1;
        } else if (strcmp(argv[i], "-f") == 0 && (i + 1) < argc) {
            int freq_hz = 0;
            sscanf(argv[++i], "%d", &freq_hz);
            if (freq_hz > 0) {
                freq_interval_us = 1000000 / freq_hz;
            }
        } else if (strcmp(argv[i], "-p") == 0 && (i + 1) < argc) {
            int dur_ms = 0;
            sscanf(argv[++i], "%d", &dur_ms);
            if (dur_ms > 0) {
                command_duration_ms = dur_ms;
            }
        } else if (strcmp(argv[i], "-c") == 0 && (i + 1) < argc) {
            char ip_str[16];
            int last_octet;
            sscanf(argv[++i], "%15s", ip_str);
            if (sscanf(ip_str, "%d", &last_octet) == 1 && last_octet >= 0 && last_octet <= 255) {
                char full_ip[16];
                snprintf(full_ip, sizeof(full_ip), "192.168.17.%d", last_octet);
                inet_pton(AF_INET, full_ip, &allowed_control_ip);
            }
        } else if (strcmp(argv[i], "-i") == 0) {
            immediate_start = 1;
        } else if (strcmp(argv[i], "-s") == 0) {
            send_enabled = 1;
            timecode_active = 1;
            timecode_start_time = time(NULL);
            clock_gettime(CLOCK_MONOTONIC, &timecode_start_mono);
            timecode_elapsed_ms = first_timecode_offset_ms;
            current_timecode_index = -1;
            active_timecode_count = 0;
        } else if (strcmp(argv[i], "--debug") == 0 || strcmp(argv[i], "-d") == 0) {
            debug_mode = 1;
        } else if (strcmp(argv[i], "--debug-full") == 0 || strcmp(argv[i], "-df") == 0) {
            debug_mode = 1;
            debug_full = 1;
        } else if (strcmp(argv[i], "--no-accumulate") == 0 || strcmp(argv[i], "-na") == 0) {
            no_accumulate = 1;
        } else if (strcmp(argv[i], "-tc") == 0 && (i + 1) < argc) {
            timecode_file = argv[++i];
            tc_flag = 1;
        } else if (strcmp(argv[i], "--save-timecodes") == 0 || strcmp(argv[i], "-st") == 0) {
            save_timecodes_enabled = 1;
            if ((i + 1) < argc && argv[i + 1][0] != '-') {
                save_timecodes_file = argv[++i];
            } else {
                save_timecodes_file = "log.txt";
            }
        } else if (strcmp(argv[i], "-cc") == 0 && (i + 1) < argc) {
            commands_file = argv[++i];
        }
    }

    load_timecodes();
    if (tc_flag && timecode_count == 0) {
        fprintf(stderr, "Error: failed to load timecodes from %s\n", timecode_file);
        fclose(log_file);
        return 1;
    }
    if (tc_flag && timecode_count > 0) {
        time_t now = time(NULL);
        if (start_delay_ms >= 0) {
            schedule_time = now + start_delay_ms / 1000;
            if (start_delay_ms % 1000) schedule_time++;
            schedule_delay_ms = start_delay_ms;
        } else {
            struct tm tm_now;
            gmtime_r(&now, &tm_now);
            if (start_time_parsed) {
                tm_now.tm_hour = start_hour;
                tm_now.tm_min = start_min;
                tm_now.tm_sec = start_sec;
            } else {
                tm_now.tm_sec += 10;
            }
            schedule_time = mktime(&tm_now);
            if (schedule_time <= now) {
                schedule_time = now + 10;
            }
            schedule_delay_ms = (schedule_time - now) * 1000;
        }
        first_timecode_time = schedule_time;
        scheduled_start = 1;
        countdown_mode = 1;
        last_countdown_print = 0;
        send_enabled = 0;
        timecode_active = 0;
        printf("Запланирован старт на %02d:%02d:%02d UTC (через %ld сек)\n",
               gmtime(&schedule_time)->tm_hour, gmtime(&schedule_time)->tm_min, gmtime(&schedule_time)->tm_sec,
               schedule_time - now);
    }

    int recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (recv_sock < 0) {
        fprintf(stderr, "recv socket() failed\n");
        return 1;
    }

    int rcvbuf = 1024 * 1024;
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_in trigger_addr;
    memset(&trigger_addr, 0, sizeof(trigger_addr));
    trigger_addr.sin_family = AF_INET;
    trigger_addr.sin_port = htons(LOCAL_TRIGGER_PORT);
    trigger_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TRIGGER_PORT);
        close(recv_sock);
        return 1;
    }

    send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) {
        fprintf(stderr, "send socket() failed\n");
        close(recv_sock);
        return 1;
    }

    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_in target_addr;
    memset(&target_addr, 0, sizeof(target_addr));
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(LOCAL_TARGET_PORT);
    target_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TARGET_PORT);
        close(recv_sock);
        close(send_sock);
        return 1;
    }

    memset(&target_remote_addr, 0, sizeof(target_remote_addr));
    target_remote_addr.sin_family = AF_INET;
    target_remote_addr.sin_port = htons(REMOTE_TARGET_PORT);
    inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr);

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    int control_sock = -1;
    if (!tc_flag) {
        control_sock = socket(AF_INET, SOCK_DGRAM, 0);
        if (control_sock < 0) {
            fprintf(stderr, "control socket() failed\n");
            close(recv_sock);
            close(send_sock);
            return 1;
        }
        struct sockaddr_in control_addr;
        memset(&control_addr, 0, sizeof(control_addr));
        control_addr.sin_family = AF_INET;
        control_addr.sin_port = htons(LOCAL_CONTROL_PORT);
        control_addr.sin_addr.s_addr = INADDR_ANY;
        if (bind(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
            fprintf(stderr, "bind() failed on port %d\n", LOCAL_CONTROL_PORT);
            close(recv_sock);
            close(send_sock);
            close(control_sock);
            return 1;
        }
    }

    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    int nfds = tc_flag ? 2 : 3;
    struct pollfd fds[3];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;
    fds[1].events = POLLIN;
    if (!tc_flag) {
        fds[2].fd = control_sock;
        fds[2].events = POLLIN;
    }

    fprintf(log_file, "Triggers: %s:%d -> :%d, Targets: :%d -> %s:%d, Commands: any -> :%d\n",
            TRIGGER_IP, REMOTE_TRIGGER_PORT, LOCAL_TRIGGER_PORT,
            LOCAL_TARGET_PORT, TARGET_IP, REMOTE_TARGET_PORT,
            LOCAL_CONTROL_PORT);
    if (log_to_console) {
        printf("Triggers: %s:%d -> :%d, Targets: :%d -> %s:%d, Commands: any -> :%d\n",
               TRIGGER_IP, REMOTE_TRIGGER_PORT, LOCAL_TRIGGER_PORT,
               LOCAL_TARGET_PORT, TARGET_IP, REMOTE_TARGET_PORT,
               LOCAL_CONTROL_PORT);
    }

    uint32_t trigger_counter = 0;
    struct YVToYLSPacket last_response_pkt;
    int has_last_pkt = 0;

    while (running) {
        time_t now = time(NULL);
        if (scheduled_start && now >= schedule_time) {
            send_enabled = 1;
            scheduled_start = 0;
            countdown_mode = 0;
            pattern_phase = 0;
            pattern_packet_count = 0;
            timecode_active = 1;
            timecode_start_time = now;
            clock_gettime(CLOCK_MONOTONIC, &timecode_start_mono);
            timecode_elapsed_ms = first_timecode_offset_ms;
            current_timecode_index = -1;
            msb_set = 0;
            active_timecode_count = 0;
        }

        if (!send_enabled && !scheduled_start && !countdown_mode && (now - last_idle_print) >= 1) {
            struct tm utc_tm;
            gmtime_r(&now, &utc_tm);
            if (timecode_count > 0) {
                int32_t ms_to_first = first_timecode_offset_ms;
                printf("[%04d-%02d-%02d %02d:%02d:%02d UTC] Ожидание команды | до первого таймкода: %d.%03d сек (%d мс)\n",
                       utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
                       utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec,
                       ms_to_first / 1000, abs(ms_to_first) % 1000, ms_to_first);
            } else {
                printf("[%04d-%02d-%02d %02d:%02d:%02d UTC] Ожидание команды\n",
                       utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
                       utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec);
            }
            last_idle_print = now;
        }

        if (countdown_mode && (now - last_countdown_print) >= 1) {
            int32_t ms_to_first = first_timecode_offset_ms - schedule_delay_ms;
            print_countdown(first_timecode_time, ms_to_first);
            last_countdown_print = now;
        }

        int ret = poll(fds, nfds, (countdown_mode || (!send_enabled && !scheduled_start)) ? 100 : 0);
        if (ret < 0) continue;

        if (timecode_active) {
            if (debug_mode && (now - last_debug_print) >= 1) {
                printf("[DEBUG] elapsed_ms=%d, index=%d", timecode_elapsed_ms, current_timecode_index);
                if (current_timecode_index >= 0) {
                    printf(", tc=%s (%d ms)", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms);
                }
                printf("\n");
                last_debug_print = now;
            }
            if (debug_full) {
                struct timespec ts;
                clock_gettime(CLOCK_MONOTONIC, &ts);
                int tick = ts.tv_nsec / 250000000;
                if (tick != last_debug_byte7_print) {
                    int32_t elapsed = first_timecode_offset_ms + (int32_t)(ts.tv_sec - timecode_start_mono.tv_sec) * 1000 + (ts.tv_nsec - timecode_start_mono.tv_nsec) / 1000000;
                    printf("[DEBUG-FULL] t=%ld.%03ld elapsed=%d ms byte7=0x%02X, count=%d",
                           ts.tv_sec, ts.tv_nsec / 1000000, elapsed,
                           calc_active_byte7(), active_timecode_count);
                    for (int ai = 0; ai < active_timecode_count; ai++) {
                        printf(" | %s:0x%02X:%dms", active_timecodes[ai].name, active_timecodes[ai].byte7, active_timecodes[ai].lifetime_ms);
                    }
                    printf("\n");
                    last_debug_byte7_print = tick;
                }
            }
        }

        if (fds[0].revents & POLLIN) {
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;

            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));

            if (strcmp(from_ip, TRIGGER_IP) != 0) continue;

            if (recvd >= 100) {
                packet_counter++;
                log_packet_received();
            }

            update_active_timecodes();

            if (timecode_active) {
                struct timespec ts;
                clock_gettime(CLOCK_MONOTONIC, &ts);
                int32_t elapsed = first_timecode_offset_ms + (int32_t)(ts.tv_sec - timecode_start_mono.tv_sec) * 1000 + (ts.tv_nsec - timecode_start_mono.tv_nsec) / 1000000;
                process_timecodes(elapsed);
            }

            if (debug_mode && (now - last_active_debug_print) >= 1) {
                printf("[DEBUG] === Active timecodes (%d) ===\n", active_timecode_count);
                for (int ai = 0; ai < active_timecode_count; ai++) {
                    printf("[DEBUG]   %d: %s byte7=0x%02X lifetime=%d ms\n",
                           ai, active_timecodes[ai].name, active_timecodes[ai].byte7, active_timecodes[ai].lifetime_ms);
                }
                printf("[DEBUG] calc_active_byte7=0x%02X\n", calc_active_byte7());
                last_active_debug_print = now;
            }

            if (test_mode) {
                test_packet_counter++;
                if (test_packet_counter % 100 == 0) {
                    test_byte7_toggle = !test_byte7_toggle;
                }
            }

            if (recvd >= 100) {
                log_bytes(log_file, 100, buffer);
                if (log_to_console) log_bytes(stdout, 100, buffer);
            }

            if (recvd < 4) continue;

            uint32_t trigger_tact = ntohl(*(uint32_t*)buffer);

            trigger_counter++;

            // process_timecodes теперь вызывается в основном цикле

            if (send_enabled) {
                uint8_t byte7_value = 0;
                if (test_mode) {
                    byte7_value = test_byte7_toggle ? 1 : 0;
                } else {
                    byte7_value = calc_active_byte7();
                    if (timecode_active && timecode_elapsed_ms >= 0) {
                        msb_set = 1;
                    }
                }

                fill_response_packet(&last_response_pkt, trigger_tact, byte7_value);
                has_last_pkt = 1;
                if (debug_full) {
                    struct timespec ts_send;
                    clock_gettime(CLOCK_MONOTONIC, &ts_send);
                    int32_t elapsed = first_timecode_offset_ms + (int32_t)(ts_send.tv_sec - timecode_start_mono.tv_sec) * 1000 + (ts_send.tv_nsec - timecode_start_mono.tv_nsec) / 1000000;
                    printf("[DEBUG-FULL] SEND byte7=0x%02X at %ld.%03ld elapsed=%d ms\n",
                           byte7_value, ts_send.tv_sec, ts_send.tv_nsec / 1000000, elapsed);
                }

                if (freq_interval_us == 0) {
                    sendto(send_sock, &last_response_pkt, sizeof(last_response_pkt), 0,
                           (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));

                log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
                if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
                }
            }
        }

        if (send_enabled && freq_interval_us > 0 && has_last_pkt) {
            time_t dup_start = time(NULL);
            while (time(NULL) - dup_start < 1) {
                sendto(send_sock, &last_response_pkt, sizeof(last_response_pkt), 0,
                       (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));

            log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
            if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);

                usleep(freq_interval_us);
            }
            has_last_pkt = 0;
        }

        if (fds[1].revents & POLLIN) {
            ssize_t recvd = recvfrom(send_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;

            if (recvd >= 8192) {
                log_bytes(log_file, 8192, buffer);
                fputc('\n', log_file);
                if (log_to_console) {
                    log_bytes(stdout, 8192, buffer);
                    fputc('\n', stdout);
                }
            }
        }

        if (!tc_flag && fds[2].revents & POLLIN) {
            ssize_t recvd = recvfrom(control_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;
            if (allowed_control_ip != 0 && from_addr.sin_addr.s_addr != allowed_control_ip) continue;

            if (recvd > 0) {
                printf("\n=== Принятый файл таймкодов (UDP) ===\n");
                fwrite(buffer, 1, recvd, stdout);
                printf("\n=== Конец файла ===\n\n");
                parse_timecode_data((const char*)buffer, recvd);
                if (timecode_count > 0) {
                    clock_gettime(CLOCK_MONOTONIC, &journal_start_mono);
                    printf("Принято таймкодов по UDP: %d\n", timecode_count);
                    if (start_time_parsed) {
                        printf("Время старта: %02d:%02d:%02d UTC\n", start_hour, start_min, start_sec);
                    }
                    if (start_delay_ms >= 0) {
                        printf("Задержка старта: %d мс\n", start_delay_ms);
                    }
                    time_t now2 = time(NULL);
                    if (start_delay_ms >= 0) {
                        schedule_time = now2 + start_delay_ms / 1000;
                        if (start_delay_ms % 1000) schedule_time++;
                        schedule_delay_ms = start_delay_ms;
                    } else {
                        struct tm tm_now;
                        gmtime_r(&now2, &tm_now);
                        if (start_time_parsed) {
                            tm_now.tm_hour = start_hour;
                            tm_now.tm_min = start_min;
                            tm_now.tm_sec = start_sec;
                        } else {
                            tm_now.tm_sec += 10;
                        }
                        schedule_time = mktime(&tm_now);
                        if (schedule_time <= now2) {
                            schedule_time = now2 + 10;
                        }
                        schedule_delay_ms = (schedule_time - now2) * 1000;
                    }
                    first_timecode_time = schedule_time;
                    scheduled_start = 1;
                    countdown_mode = 1;
                    last_countdown_print = 0;
                    send_enabled = 0;
                    timecode_active = 0;
                    msb_set = 0;
                    active_timecode_count = 0;
                    has_last_pkt = 0;
                    printf("Запланирован старт на %02d:%02d:%02d UTC (через %ld сек)\n",
                           gmtime(&schedule_time)->tm_hour, gmtime(&schedule_time)->tm_min, gmtime(&schedule_time)->tm_sec,
                           schedule_time - now2);
                }
            }
        }
    }

    fclose(log_file);
    close(recv_sock);
    close(send_sock);
    if (!tc_flag) close(control_sock);
    return 0;
}