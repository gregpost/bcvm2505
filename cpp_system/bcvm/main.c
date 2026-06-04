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

#define PROGRAM_VERSION "1.0.31"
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
    const char* name;
    uint8_t byte7;
};

static const struct TimecodeCommand timecode_commands[] = {
    {"TIMECODE_1", 0x00},
    {"TIMECODE_2", 0x01},
    {"TIMECODE_3", 0x03},
    {"TIMECODE_4", 0x07},
    {"TIMECODE_5", 0x0F},
    {"TIMECODE_6", 0x1F},
    {"TIMECODE_7", 0x3F},
    {"TIMECODE_8", 0x7F},
    {"TIMECODE_9", 0xFF},
    {"TIMECODE_10", 0xFE},
    {"TIMECODE_11", 0xFC},
    {"TIMECODE_12", 0xF8},
    {"TIMECODE_13", 0xF0},
    {"TIMECODE_14", 0xE0},
    {"TIMECODE_15", 0xC0},
    {"TIMECODE_16", 0x80},
    {"TIMECODE_17", 0x00},
    {"TIMECODE_18", 0x80},
    {"TIMECODE_19", 0xC0},
    {"TIMECODE_20", 0xE0},
    {"TIMECODE_21", 0xF0},
    {"TIMECODE_22", 0xF8},
    {"TIMECODE_23", 0xFC},
    {"TIMECODE_24", 0xFE},
    {"TIMECODE_25", 0xFF},
    {"TIMECODE_26", 0x7F},
    {"TIMECODE_27", 0x3F},
    {"TIMECODE_28", 0x1F},
    {"TIMECODE_29", 0x0F},
    {"TIMECODE_30", 0x07},
    {"TIMECODE_31", 0x03},
    {"TIMECODE_32", 0x01},
    {"TIMECODE_33", 0x00}
};

static const int timecode_command_count = sizeof(timecode_commands) / sizeof(timecode_commands[0]);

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
static int32_t schedule_delay_ms = 0;
static int timecode_sending = 0;
static int msb_set = 0;
static int first_timecode_offset_ms = 0;
static time_t first_timecode_time = 0;
static time_t timecode_start_time = 0;
static int cmd_sent_counter = 0;
static int command_duration_ms = COMMAND_DURATION_MS_DEFAULT;
static uint8_t cmd_accumulated_byte7 = 0;
static int cmd_play_index = 0;
static int cmd_play_count = 0;
#define MAX_PRECALC 256
struct DiodeState {
    uint8_t is_on;
    int32_t on_time;
    int32_t off_time;
};
static struct DiodeState diodes[8];
static uint8_t precalc_masks[MAX_PRECALC];
static int32_t precalc_times[MAX_PRECALC];
static int debug_mode = 0;
static int debug2_mode = 0;
static int no_accumulate = 0;
static int precalc_mode = 0;
static time_t last_debug_print = 0;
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

void load_timecodes(void) {
    printf("Чтение файла таймкодов: %s\n", timecode_file);
    if (log_file) {
        fprintf(log_file, "Чтение файла таймкодов: %s\n", timecode_file);
        fflush(log_file);
    }
    if (!timecode_file) {
        printf("Использование встроенных таймкодов по умолчанию (%d шт)\n", default_timecode_count);
        for (int i = 0; i < default_timecode_count; i++) {
            strncpy(timecodes[i].name, default_timecodes[i].name, MAX_TIMECODE_NAME - 1);
            timecodes[i].offset_ms = default_timecodes[i].offset_ms;
        }
        timecode_count = default_timecode_count;
        first_timecode_offset_ms = default_timecodes[0].offset_ms;
        goto print_timecodes;
    }
    
    FILE* f = fopen(timecode_file, "r");
    if (!f) {
        printf("Файл таймкодов не найден: %s\n", timecode_file);
        if (log_file) {
            fprintf(log_file, "Файл таймкодов не найден: %s\n", timecode_file);
            fflush(log_file);
        }
        return;
    }
    char line[MAX_LINE];
    timecode_count = 0;
    first_timecode_offset_ms = 0;
    while (fgets(line, sizeof(line), f) && timecode_count < MAX_TIMECODES) {
        // trim newline
        size_t len = strlen(line);
        if (len > 0 && line[len-1] == '\n') line[len-1] = '\0';
        char name[MAX_TIMECODE_NAME];
        int32_t offset;
        if (sscanf(line, " %63[^=]= %d", name, &offset) == 2) {
            // обрезаем пробелы справа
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
    fclose(f);
print_timecodes:
    printf("Загружено таймкодов: %d\n", timecode_count);
    if (log_file) {
        fprintf(log_file, "Загружено таймкодов: %d\n", timecode_count);
        fflush(log_file);
    }
    printf("\n=== Полный список таймкодов ===\n");
    if (log_file) fprintf(log_file, "\n=== Полный список таймкодов ===\n");
    for (int i = 0; i < timecode_count; i++) {
        int32_t ms = timecodes[i].offset_ms;
        printf("  %2d. %s | %d мс (%d.%03d сек)\n", i + 1, timecodes[i].name, ms, ms / 1000, abs(ms) % 1000);
        if (log_file) fprintf(log_file, "  %2d. %s | %d мс (%d.%03d сек)\n", i + 1, timecodes[i].name, ms, ms / 1000, abs(ms) % 1000);
    }

    // стартовый таймкод — выводим всегда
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

static void build_precalc(void) {
    cmd_play_count = 0;
    cmd_play_index = 0;
    cmd_accumulated_byte7 = 0;
    uint8_t accum = 0;

    // Инициализируем состояние всех диодов
    for (int b = 0; b < 8; b++) {
        diodes[b].is_on = 0;
        diodes[b].on_time = 0;
        diodes[b].off_time = 0;
    }

    int32_t base_ms = 0;
    if (timecode_count > 0) base_ms = timecodes[0].offset_ms;

    int start_reached = 0; // флаг: достигнут ли таймкод 0 (старт)

    for (int i = 0; i < timecode_count; i++) {
        int32_t t = timecodes[i].offset_ms - base_ms;

        // проверяем, достигли ли мы таймкода со смещением 0 (старт)
        if (!start_reached && timecodes[i].offset_ms >= 0) {
            start_reached = 1;
        }

        uint8_t byte7 = get_timecode_byte7(timecodes[i].name);

        // добавляем старший бит только после старта
        if (start_reached) {
            byte7 |= 0x80;
        }

        if (byte7 != (start_reached ? 0x80 : 0)) {
            for (int b = 0; b < 8; b++) {
                if (byte7 & (1 << b)) {
                    // Устанавливаем время включения и выключения для диода
                    diodes[b].is_on = 1;
                    diodes[b].on_time = t;
                    diodes[b].off_time = t + command_duration_ms;
                    accum |= (1 << b);

                    // Добавляем событие выключения в прекалькуляцию
                    if (cmd_play_count < MAX_PRECALC - 1) {
                        precalc_masks[cmd_play_count] = accum;
                        precalc_times[cmd_play_count] = t;
                        cmd_play_count++;

                        // Добавляем событие выключения
                        precalc_masks[cmd_play_count] = accum & ~(1 << b);
                        precalc_times[cmd_play_count] = diodes[b].off_time;
                        cmd_play_count++;
                    }
                }
            }
        }

        for (int b = 0; b < 8; b++) {
            if ((accum & (1 << b)) && off_times[b] != 0 && t >= off_times[b]) {
                accum &= ~(1 << b);
                off_times[b] = 0;
                if (cmd_play_count < MAX_PRECALC) {
                    precalc_masks[cmd_play_count] = accum;
            precalc_times[cmd_play_count] = t;
            cmd_play_count++;
                }
            }
        }
    }

    if (debug_mode) {
        printf("\n=== Предварительный расчёт масок ===\n");
        for (int i = 0; i < cmd_play_count; i++) {
            uint8_t mask = precalc_masks[i];
            char bitmask[9] = {0};
            for (int b = 7; b >= 0; b--) {
                bitmask[7 - b] = (mask & (1 << b)) ? '1' : '0';
            }
            printf("  t=%d мс: 0x%02X (%s)\n", precalc_times[i], mask, bitmask);
        }

        printf("Применить? (y/n): ");
        fflush(stdout);
        char c = getchar();
        if (c != 'y' && c != 'Y') {
            cmd_play_count = 0;
            printf("Отменено.\n");
        } else {
            printf("Принято.\n");
        }
        while (getchar() != '\n') {}
    }
}

static void check_diode_timeouts(int32_t current_time_ms) {
    for (int b = 0; b < 8; b++) {
        if (diodes[b].is_on && current_time_ms >= diodes[b].off_time) {
            diodes[b].is_on = 0;
            cmd_accumulated_byte7 &= ~(1 << b);
        }
    }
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
            } else {
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d ms) | команды нет", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms);
            }
            log_event(msg);
            timecode_sending = (byte7 != 0) ? 1 : 0;
            if (timecodes[current_timecode_index].offset_ms == 0) {
                log_event("Старт");
            }
        }
    }
}

int main(int argc, char* argv[]) {
    int i;

    printf("yav_client v%s\n", PROGRAM_VERSION);

    time_t startup_time = time(NULL);
    struct tm* utc_tm = gmtime(&startup_time);
    printf("Startup UTC: %04d-%02d-%02d %02d:%02d:%02d\n",
           utc_tm->tm_year + 1900, utc_tm->tm_mon + 1, utc_tm->tm_mday,
           utc_tm->tm_hour, utc_tm->tm_min, utc_tm->tm_sec);

    log_file = fopen("log.txt", "w");
    if (!log_file) {
        fprintf(stderr, "Cannot open log.txt for writing\n");
        return 1;
    }
    setvbuf(log_file, NULL, _IONBF, 0);
    load_timecodes();

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("yav_client v%s\n\n", PROGRAM_VERSION);
            printf("Использование: yav_client [опции]\n\n");
            printf("Опции:\n");
            printf("  -h, --help           Показать эту справку\n");
            printf("  -l, --log-console    Дублировать логи в консоль\n");
            printf("  -n, --no-log         Отключить логирование пакетов\n");
            printf("  -d, --debug          Включить отладочный вывод\n");
            printf("  -d2, --debug2        Вывод текущей команды byte7 4 раза/сек\n");
            printf("  -na, --no-accumulate Не суммировать маски светодиодов\n");
            printf("  -f <Гц>              Частота отправки пакетов (0 = по триггеру)\n");
            printf("  -p <мс>              Длительность горения светодиодов в мс\n");
            printf("  -c <октет>           Последний октет IP для команд (192.168.17.X)\n");
            printf("  -i                   Немедленный старт по команде\n");
            printf("  -s                   Включить отправку при старте\n");
            printf("  -tc <файл>           Файл таймкодов\n");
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
        } else if (strcmp(argv[i], "--debug") == 0 || strcmp(argv[i], "-d") == 0) {
            debug_mode = 1;
        } else if (strcmp(argv[i], "--debug2") == 0 || strcmp(argv[i], "-d2") == 0) {
            debug2_mode = 1;
        } else if (strcmp(argv[i], "--no-accumulate") == 0 || strcmp(argv[i], "-na") == 0) {
            no_accumulate = 1;
        } else if (strcmp(argv[i], "-tc") == 0 && (i + 1) < argc) {
            timecode_file = argv[++i];
        }
    }

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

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

    int control_sock = socket(AF_INET, SOCK_DGRAM, 0);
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

    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    struct pollfd fds[3];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;
    fds[1].events = POLLIN;
    fds[2].fd = control_sock;
    fds[2].events = POLLIN;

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
            build_precalc();
            send_enabled = 1;
            scheduled_start = 0;
            countdown_mode = 0;
            pattern_phase = 0;
            pattern_packet_count = 0;
            timecode_active = 1;
            timecode_start_time = now;
            timecode_elapsed_ms = first_timecode_offset_ms;
            current_timecode_index = -1;
            msb_set = 0;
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

        int ret = poll(fds, 3, (countdown_mode || (!send_enabled && !scheduled_start)) ? 100 : 0);
        if (ret < 0) continue;


        if (timecode_active) {
            timecode_elapsed_ms = first_timecode_offset_ms + (int32_t)(now - timecode_start_time) * 1000;
            process_timecodes(timecode_elapsed_ms);
            check_diode_timeouts(timecode_elapsed_ms); // Проверяем таймауты диодов            
            if (debug_mode && (now - last_debug_print) >= 1) {
                printf("[DEBUG] elapsed_ms=%d, index=%d", timecode_elapsed_ms, current_timecode_index);
                if (current_timecode_index >= 0) {
                    printf(", tc=%s (%d ms)", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms);
                }
                printf("\n");
                last_debug_print = now;
            }
            if (debug2_mode && cmd_play_count > 0) {
                struct timespec ts;
                clock_gettime(CLOCK_MONOTONIC, &ts);
                int tick = ts.tv_nsec / 250000000;
                if (tick != last_debug_byte7_print) {
                    printf("[DEBUG2] byte7=0x%02X, index=%d/%d\n", cmd_accumulated_byte7, cmd_play_index, cmd_play_count);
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
                    if (timecode_active && timecode_elapsed_ms >= 0) {
                        msb_set = 1;
                    }
                if (cmd_play_count > 0) {
                    int32_t elapsed = (int32_t)(now - timecode_start_time) * 1000;
                    while (cmd_play_index < cmd_play_count && elapsed >= precalc_times[cmd_play_index]) {
                        cmd_accumulated_byte7 = precalc_masks[cmd_play_index];
                        cmd_play_index++;
                    }
                    byte7_value = cmd_accumulated_byte7;
                }
                }

                fill_response_packet(&last_response_pkt, trigger_tact, byte7_value);
                has_last_pkt = 1;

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

        if (fds[2].revents & POLLIN) {
            ssize_t recvd = recvfrom(control_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;

            if (allowed_control_ip != 0 && from_addr.sin_addr.s_addr != allowed_control_ip) continue;

            if (recvd >= 4) {
                uint8_t cmd = buffer[0];
                uint8_t hour = buffer[1];
                uint8_t minute = buffer[2];
                uint8_t second = buffer[3];

                if (cmd == 0) {
                    struct YVToYLSPacket stop_pkt;
                    fill_response_packet(&stop_pkt, 0, 0);
                    sendto(send_sock, &stop_pkt, sizeof(stop_pkt), 0,
                           (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
                    send_enabled = 0;
                    scheduled_start = 0;
                    countdown_mode = 0;
                    pattern_phase = 0;
                    pattern_packet_count = 0;
                    timecode_active = 0;
                    timecode_sending = 0;
                    has_last_pkt = 0;
                    msb_set = 0;
                    cmd_play_count = 0;
                    cmd_play_index = 0;
                    log_event("Остановка");
                } else if (cmd == 3) {
                    if (immediate_start) {
                        build_precalc();
                        send_enabled = 1;
                        scheduled_start = 0;
                        countdown_mode = 0;
                        pattern_phase = 0;
                        pattern_packet_count = 0;
                        timecode_active = 1;
                        timecode_elapsed_ms = first_timecode_offset_ms;
                        schedule_delay_ms = 0;
                        timecode_start_time = now;
                        current_timecode_index = -1;
                        msb_set = 0;
                    } else {
                        time_t now = time(NULL);
                        struct tm tm_now;
                        localtime_r(&now, &tm_now);
                        tm_now.tm_hour = hour;
                        tm_now.tm_min = minute;
                        tm_now.tm_sec = second;
                        schedule_time = mktime(&tm_now);
                        schedule_delay_ms = (schedule_time - now) * 1000;
                        first_timecode_time = schedule_time + (first_timecode_offset_ms / 1000);
                        schedule_time = first_timecode_time;
                        schedule_delay_ms = (schedule_time - now) * 1000;

                        if (schedule_time > now) {
                            scheduled_start = 1;
                            countdown_mode = 1;
                            last_countdown_print = 0;
                            send_enabled = 0;
                            timecode_active = 0;
                            printf("\n");
                            printf("Запланирован первый таймкод на %02d:%02d:%02d (старт на %02d:%02d:%02d)\n",
                                   hour, minute, second, hour, minute, second);
                        } else {
                            build_precalc();
                            send_enabled = 1;
                            scheduled_start = 0;
                            countdown_mode = 0;
                            pattern_phase = 0;
                            pattern_packet_count = 0;
                            timecode_active = 1;
                            timecode_elapsed_ms = first_timecode_offset_ms;
                            schedule_delay_ms = 0;
                            timecode_start_time = now;
                            current_timecode_index = -1;
                            msb_set = 0;
                            printf("\n");
                        }
                    }
                    has_last_pkt = 0;
                }
            }
        }
    }

    fclose(log_file);
    close(recv_sock);
    close(send_sock);
    close(control_sock);
    return 0;
}