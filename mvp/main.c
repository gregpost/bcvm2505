// file: main_new.c
// UDP trigger handler with dynamic source filtering, scheduled start, timecode file, and alternating byte7 pattern

#include <arpa/inet.h>              // htonl, ntohl, inet_ntop, inet_pton
#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t
#include <string.h>                 // memset, strcmp, strncpy, strtok
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM
#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF
#include <sys/mman.h>               // mmap, munmap, PROT_READ, PROT_WRITE, MAP_SHARED, MAP_FAILED | gpio_f5a0
#include <unistd.h>                 // close, usleep
#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose, sscanf
#include <poll.h>                   // pollfd, poll, POLLIN
#include <stdlib.h>                 // abs, malloc, free
#include <fcntl.h>                  // O_RDONLY, O_RDWR, O_SYNC
#include <errno.h>                  // errno, EAGAIN, EWOULDBLOCK
#include <libgen.h>                 // basename
#include <time.h>                   // clock_gettime, CLOCK_MONOTONIC (самотест по wall-clock)

#include "yls_packet.h"
#include "kasu_protocol.h"

// === GPIO userspace (A23 — импульс после отправки на 230, A25 — после приёма от 230) ===
#define GPIO_BASE_ADDR      0x38034000 // базовый адрес GPIO из /proc/iomem | gpio_f3a3
#define GPIO_BLOCK_SIZE     0x1000     // размер блока 4 КБ | gpio_f3a4
#define GPIO_SWPORTA_DR     0x00       // смещение регистра данных порта A | gpio_f3a5
#define GPIO_SWPORTA_DDR    0x04       // смещение регистра направления порта A | gpio_f3a6
#define GPIO_SWPORTA_CTL    0x08       // смещение регистра источника порта A | gpio_f3a7
#define PIN_A23_BIT         23         // бит для импульса отправки | gpio_f3a8
#define PIN_A25_BIT         25         // бит для импульса приёма | gpio_f3a9
#define PULSE_DURATION_US   50         // длительность импульса 50 мкс (тонкая палочка) | gpio_ffa2
#define PULSE_GAP_US        100        // пауза между двойными импульсами 100 мкс | gpio_ffa3

static volatile uint32_t *gpio_base = NULL; // указатель на отображённую память GPIO | gpio_f3ab
static int gpio_a23_enabled = 1;            // флаг: 1=A23 активен, 0=отключён | gpio_fia2
// === конец GPIO ===

#define BCVM_VERSION "1.11.7.15-a23-opt" // опция отключения A23 | gpio_fia1
#define BUFFER_SIZE 65536
#define TRIGGER_IP "192.168.17.240"
#define LOCAL_TRIGGER_PORT 100
#define REMOTE_TRIGGER_PORT 200
#define TARGET_IP "192.168.17.230"
#define LOCAL_TARGET_PORT 200
#define REMOTE_TARGET_PORT 101
#define LOCAL_CONTROL_PORT 4000
#define PAYLOAD_SIZE 80
#define COMMAND_BYTE_INDEX_DEFAULT 7
#define PATTERN_PHASE1_PACKETS_DEFAULT 50
#define COMMAND_DURATION_MS_DEFAULT 500
#define BYTE7_PHASE1 0x1F
#define BYTE7_PHASE2 0xE0
#define MAX_TIMECODES 64
#define MAX_TIMECODE_NAME 128
#define MAX_LINE 256
#define TFTP_PORT 69
#define TFTP_BUF_SIZE 516
#define TFTP_DATA_SIZE 512
#define OP_RRQ 1
#define OP_WRQ 2
#define OP_DATA 3
#define OP_ACK 4
#define OP_ERROR 5


// ===== Выбор маршрута диагностики и команд =====
// Раскомментируйте одну из строк:
#define STRAIGHT_DIAG      // Прямая связь с КАСУ - ОСНОВНОЙ РЕЖИМ (решение 10.07.2026)
//#define ROUTE_DIAG         // Через ЯЛС (запасной режим, условная компиляция)

#if defined(STRAIGHT_DIAG) && defined(ROUTE_DIAG)
    #error "Выбрать только один режим: STRAIGHT_DIAG или ROUTE_DIAG"
#endif

#if !defined(STRAIGHT_DIAG) && !defined(ROUTE_DIAG)
    // По умолчанию – старая модель
    #define STRAIGHT_DIAG
#endif

#ifdef STRAIGHT_DIAG
    #define KASU_DIAG_IP   "192.168.17.25"   // Реальный IP КАСУ
    #define KASU_DIAG_PORT 15000                // Порт, на котором КАСУ слушает диагностику
#endif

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
// ---- НОВЫЕ ПЕРЕМЕННЫЕ ДЛЯ КАСУ ----
static uint8_t ynp_buffer[100];
static uint8_t yls_buffer[8192];
static size_t ynp_len = 0;
static size_t yls_len = 0;
static uint32_t bcvm_tick = 0;
static uint16_t bcvm_step = 0;
// SELFTEST_OK не поднят по умолчанию: борт стартует в самотесте (по умолчанию
// тестируемся, флаг поднимается только когда самотест завершён — см. основной
// цикл, переход по timecode_active).
static uint8_t flags = KASU_FLAG_FUSE_ARMED;
static uint8_t last_cmd_seq_echo = 0;
static uint32_t last_op_seq = 0;

// Живость источников (для seg_health в диагностическом кадре КАСУ) —
// по такту последнего реально принятого пакета от каждого абонента.
#define KASU_NODE_TIMEOUT_TACTS 50  // такт борта = один пакет ЯНП (~10 мс по протоколу)
static uint32_t ynp_last_seen_packet = 0;
static uint32_t yls_last_seen_packet = 0;
static int ynp_ever_seen = 0;
static int yls_ever_seen = 0;
static int kasu_cmd_sock = -1;
// -----------------------------------------
static volatile sig_atomic_t send_enabled = 0;
static volatile sig_atomic_t scheduled_start = 0;
static volatile sig_atomic_t timecode_triggered = 0;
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
static int flight_countdown_mode = 0;
static int stop_activated = 0;
static uint64_t last_countdown_print = 0;
static uint64_t last_idle_print = 0;
static int send_sock = -1;
static struct sockaddr_in target_remote_addr;
static uint64_t schedule_packet = 0;
static uint64_t timecode_start_packet = 0;
static uint64_t program_start_packet = 0;

static struct Timecode timecodes[MAX_TIMECODES];
static int timecode_count = 0;
static int timecode_active = 0;
static int32_t timecode_elapsed_packets = 0;
static int current_timecode_index = -1;
static const char* timecode_file = NULL;
static const char* commands_file = NULL;
static int64_t start_delay_packets = -1;
static int64_t schedule_delay_packets = 0;
static int start_time_h = -1, start_time_m = -1, start_time_s = -1;
static int timecode_sending = 0;
static int msb_set = 0;
static int64_t first_timecode_offset_packets = 0;
static uint64_t first_timecode_packet = 0;
static uint64_t journal_start_packet = 0;
static uint32_t packet_counter = 0;
static uint32_t current_trigger_tact = 0;
static uint32_t prev_trigger_tact = 0;
static int32_t time_offset_sec = 0;
static int32_t overflow_compensation = 0;
static int32_t pending_target_sec = -1;
static const char* time_offset_file = "time_offset.txt";
#define MAX_JOURNAL_ENTRIES 1000000
static char journal[MAX_JOURNAL_ENTRIES][256];
static int journal_count = 0;
static int cmd_sent_counter = 0;
static int command_duration_packets = COMMAND_DURATION_MS_DEFAULT / 10;
static int debug_mode = 0;
static int debug_full = 0;
static int save_timecodes_enabled = 0;
static const char* save_timecodes_file = NULL;
static int no_accumulate = 0;
#define MAX_ACTIVE_TIMECODES 64
static struct {
    const char* name;
    int32_t lifetime_packets;
    uint8_t byte7;
} active_timecodes[MAX_ACTIVE_TIMECODES];
static int active_timecode_count = 0;
static uint64_t last_debug_print = 0;
static uint64_t last_active_debug_print = 0;
static int last_debug_byte7_tick = 0;
static int trigger_skip_count = 1;
static uint32_t trigger_skip_counter = 0;
static int send_repeat_count = 1;
static int command_byte_index = COMMAND_BYTE_INDEX_DEFAULT;
static int tftp_sock = -1;
static uint32_t sent_to_230 = 0;
static uint32_t received_from_230 = 0;
static uint64_t last_loss_print = 0;

// === GPIO: функции инициализации и импульса ===
static int gpio_init_userspace(void) {                                     // gpio_f3b0
    int fd = open("/dev/mem", O_RDWR | O_SYNC);                            // gpio_f3b1
    if (fd < 0) { perror("GPIO: open /dev/mem"); return -1; }              // gpio_f6b2 отладка: вывод ошибки open
    gpio_base = mmap(NULL, GPIO_BLOCK_SIZE, PROT_READ | PROT_WRITE,        // gpio_f3b3
                     MAP_SHARED, fd, GPIO_BASE_ADDR);                      // gpio_f3b4
    close(fd);                                                             // gpio_f3b5
    if (gpio_base == MAP_FAILED) { perror("GPIO: mmap"); gpio_base = NULL; return -1; } // gpio_f6b6 отладка
    printf("GPIO: mapped at %p, DR=0x%08X\n", (void*)gpio_base, gpio_base[GPIO_SWPORTA_DR/4]); // gpio_f6b7
    return 0;                                                              // gpio_f3b7
}

static void gpio_setup_pins(void) {                                        // gpio_f3b8
    if (!gpio_base) return;                                                // gpio_f3b9
    uint32_t ctl = gpio_base[GPIO_SWPORTA_CTL / 4];                        // gpio_f3ba
    uint32_t ddr = gpio_base[GPIO_SWPORTA_DDR / 4];                        // gpio_f3bb
    ctl &= ~((1 << PIN_A23_BIT) | (1 << PIN_A25_BIT));                     // gpio_f3bc
    ddr |= (1 << PIN_A23_BIT) | (1 << PIN_A25_BIT);                        // gpio_f3bd
    gpio_base[GPIO_SWPORTA_CTL / 4] = ctl;                                 // gpio_f3be
    gpio_base[GPIO_SWPORTA_DDR / 4] = ddr;                                 // gpio_f3bf
}

static void gpio_pulse(int bit) {                                          // gpio_f3c0
    if (!gpio_base) { printf("GPIO: pulse skipped (no base)\n"); return; } // gpio_f6c1 отладка
    uint32_t dr = gpio_base[GPIO_SWPORTA_DR / 4];                          // gpio_f3c2
    dr |= (1 << bit); gpio_base[GPIO_SWPORTA_DR / 4] = dr;                 // gpio_f3c3 HIGH
    usleep(PULSE_DURATION_US);                                             // gpio_f3c4
    dr &= ~(1 << bit); gpio_base[GPIO_SWPORTA_DR / 4] = dr;                // gpio_f3c5 LOW
    printf("GPIO: pulse bit %d done, DR=0x%08X\n", bit, gpio_base[GPIO_SWPORTA_DR/4]); // gpio_f6c6
}

static void gpio_pulse_inverted(int bit) {                                 // gpio_f9c0 инвертированный импульс
    if (!gpio_base) { printf("GPIO: pulse inv skipped (no base)\n"); return; } // gpio_f9c1
    uint32_t dr = gpio_base[GPIO_SWPORTA_DR / 4];                          // gpio_f9c2
    dr &= ~(1 << bit); gpio_base[GPIO_SWPORTA_DR / 4] = dr;                // gpio_f9c3 LOW
    usleep(PULSE_DURATION_US);                                             // gpio_f9c4
    dr |= (1 << bit); gpio_base[GPIO_SWPORTA_DR / 4] = dr;                 // gpio_f9c5 HIGH
    printf("GPIO: pulse inv bit %d done, DR=0x%08X\n", bit, gpio_base[GPIO_SWPORTA_DR/4]); // gpio_f9c6
}
// === конец GPIO ===


void signal_handler(int sig) {
    (void)sig;
    if (send_sock >= 0) {
        YlsRequestPacket stop_req;
        yls_init_request(&stop_req);
        stop_req.data.yps_mask_BKHO_A = 0xFF;
        stop_req.data.yps_mask[0] = 0;
        sendto(send_sock, &stop_req, sizeof(stop_req), 0,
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

// fill_response_packet удалена, заменена на работу с YlsRequestPacket

static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) {
    if (no_log) return;
    int bi = command_byte_index;
    fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u (byte%d=%03u)\n",
            size, data[0], data[1], data[2], data[3], data[4],
            data[5], data[6], data[7], data[8], data[9], data[10],
            bi, bi < size ? data[bi] : 0);
    fflush(out);
}

static uint64_t get_packet_time(void) {
    return packet_counter;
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
    uint64_t elapsed_packets = packet_counter - journal_start_packet;
    const char* state = get_system_state();
    char msg[256];
    snprintf(msg, sizeof(msg), "PACKET#%u Elapsed: %llu packets (%llu ms) State: %s",
             current_trigger_tact, elapsed_packets, elapsed_packets * 10, state);
    if (save_timecodes_enabled && journal_count < MAX_JOURNAL_ENTRIES) {
        strncpy(journal[journal_count], msg, sizeof(journal[journal_count]) - 1);
        journal[journal_count][sizeof(journal[journal_count]) - 1] = '\0';
        journal_count++;
    }
    if (log_to_console) printf("%s\n", msg);
}

static void format_time(uint32_t packet_no, char* buf, size_t bufsz) {
    int64_t abs_sec = (int64_t)(packet_no / 100) + time_offset_sec + overflow_compensation;
    while (abs_sec < 0) abs_sec += 86400;
    uint32_t sec = (uint32_t)(abs_sec % 86400);
    snprintf(buf, bufsz, "%02u:%02u:%02u", sec / 3600, (sec / 60) % 60, sec % 60);
}

static void save_time_offset(void) {
    FILE* f = fopen(time_offset_file, "w");
    if (f) {
        int32_t sec = (time_offset_sec % 86400 + 86400) % 86400;
        fprintf(f, "%02d:%02d:%02d\n", sec / 3600, (sec / 60) % 60, sec % 60);
        fclose(f);
    }
}

static void load_time_offset(void) {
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

static void log_event(const char* msg) {
    char tbuf[16];
    format_time(current_trigger_tact, tbuf, sizeof(tbuf));
    fprintf(log_file, "[%s] %s\n", tbuf, msg);
    fflush(log_file);
    printf("[%s] %s\n", tbuf, msg);
}

// ==== Самотест: проверка компонентов
// тесты 1 и 2 - проверка пироцепей по средствам отправления маски с командой 1/2 соответсенно
// тест 1: проверка работы 1 процессора, тест 2 првоерка работы 2 процессора
// команда 0 - обычное срабатывания пироканала
// пока БЦВМ в самотестировании и с запретом на необратимые операции команда 0 с активной маской НЕВОЗМОЖНА
// ВАЖНО!
//ВСЕ ЦИКЛЫ РАБОТЫ ЗАВЯЗАНЫ ТОЛЬКО НА ТРИГЕРАХ ЯНП.
#define TEST_INTERVAL_PACKETS 1000 // Интервал тестов в пакетах ЯНП (1000 пакетов = 10 сек)
static uint32_t last_test_packet = 0;
static int current_test_state = 0; // 0 - нет теста, 1 - TEST1, 2 - TEST2

static void print_countdown(void) {
    char tbuf[16];
    format_time(current_trigger_tact, tbuf, sizeof(tbuf));
    int64_t to_first = first_timecode_packet - packet_counter;
    int64_t to_start = schedule_packet - packet_counter;
    printf("[%s] Время до первой команды: %lld сек. Время до старта: %lld сек\n",
           tbuf, (to_first + 99) / 100, (to_start + 99) / 100);
}

static const char* get_current_command_name(void) {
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

static void print_flight_countdown(void) {
    char tbuf[16];
    format_time(current_trigger_tact, tbuf, sizeof(tbuf));
    int64_t to_start = schedule_packet - packet_counter;
    const char* cmd = get_current_command_name();
    int64_t diff = (to_start + 99) / 100;
    if (stop_activated) {
        diff = -diff;
    }
    if (diff >= 0) {
        printf("[%s] Команда %s. Время до старта: %lld сек\n", tbuf, cmd, diff);
    } else {
        printf("[%s] Команда %s. Время полёта: %lld сек\n", tbuf, cmd, -diff);
    }
}

static uint8_t get_timecode_byte7(const char* name);
static int timecode_commands_has_cmd(const char* name);

static const struct Timecode default_timecodes[] = {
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
static const int default_timecode_count = sizeof(default_timecodes) / sizeof(default_timecodes[0]);

static void load_commands_from_file(const char* filename);
static void parse_timecode_data(const char* data, ssize_t len);

static void parse_timecode_data(const char* data, ssize_t len) {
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

static int has_timecode_commands(void) {
    for (int i = 0; i < timecode_count; i++) {
        if (timecode_commands_has_cmd(timecodes[i].name)) return 1;
    }
    return 0;
}

static int timecode_commands_has_cmd(const char* name) {
    for (int i = 0; i < timecode_command_count; i++) {
        if (strcmp(timecode_commands[i].name, name) == 0) return 1;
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

static void process_timecodes(int32_t elapsed_packets) {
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

static void update_active_timecodes(void) {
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

static uint8_t calc_active_byte7(void) {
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

int main(int argc, char* argv[]) {
    int i;

    #ifdef STRAIGHT_DIAG
        struct sockaddr_in kasu_diag_addr;
        memset(&kasu_diag_addr, 0, sizeof(kasu_diag_addr));
        kasu_diag_addr.sin_family = AF_INET;
        kasu_diag_addr.sin_port = htons(KASU_DIAG_PORT);
        inet_pton(AF_INET, KASU_DIAG_IP, &kasu_diag_addr.sin_addr);
    #endif

    program_start_packet = 0;
    journal_start_packet = 0;
    load_time_offset();
    log_file = fopen("log.txt", "w");
    if (!log_file) {
        fprintf(stderr, "Cannot open log.txt for writing\n");
        return 1;
    }
    setvbuf(log_file, NULL, _IONBF, 0);

    // === GPIO: инициализация (перенесено из --help в основное тело) ===
    if (gpio_init_userspace() == 0) { gpio_setup_pins(); }                 // gpio_f8d0
    else { printf("GPIO: init failed, running without pulses\n"); }        // gpio_f8d1

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("yav_client v%s\n", BCVM_VERSION);
            printf("Использование: yav_client [опции]\n\n");
            printf("Опции:\n");
            printf("  -h, --help           Показать эту справку\n");
            printf("  -l, --log-console    Дублировать логи в консоль\n");
            printf("  -n, --no-log         Отключить логирование пакетов\n");
            printf("  -d, --debug          Включить отладочный вывод\n");
            printf("  -df, --debug-full    Расширенный отладочный вывод (каждые 4 пакета)\n");
            printf("  -na, --no-accumulate Не суммировать маски светодиодов\n");
            printf("  -st, --save-timecodes [файл]  Сохранить журнал пакетов в файл (по умолчанию log.txt)\n");
            printf("  -f <Гц>              Частота отправки пакетов (0 = по триггеру)\n");
            printf("  -p <пакетов>          Длительность горения светодиодов в пакетах\n");
            printf("  -c <октет>           Последний октет IP для команд (192.168.17.X)\n");
            printf("  -i                   Немедленный старт по команде\n");
            printf("  -s                   Включить отправку при старте\n");
            printf("  -cc <файл>           Файл словаря команд (timecode=byte7)\n");
            printf("  -k, --skip <N>       Обрабатывать каждый N-й пакет от 240 хоста (по умолчанию 1)\n");
            printf("  -r, --repeat <N>     Отправлять ответный пакет N раз подряд (по умолчанию 1)\n");
            printf("  -b, --byte <N>       Номер байта для команд (по умолчанию %d)\n", COMMAND_BYTE_INDEX_DEFAULT);
            printf("  -t, --time <ЧЧ:ММ:СС> Задать текущее время и сохранить смещение\n");
            printf("  --gpio-a23-off      Отключить GPIO-импульсы на A23\n"); // gpio_fia3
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
            int dur_packets = 0;
            sscanf(argv[++i], "%d", &dur_packets);
            if (dur_packets > 0) {
                command_duration_packets = dur_packets;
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
            timecode_start_packet = packet_counter;
            timecode_elapsed_packets = first_timecode_offset_packets;
            current_timecode_index = -1;
            active_timecode_count = 0;
        } else if (strcmp(argv[i], "--debug") == 0 || strcmp(argv[i], "-d") == 0) {
            debug_mode = 1;
        } else if (strcmp(argv[i], "--debug-full") == 0 || strcmp(argv[i], "-df") == 0) {
            debug_mode = 1;
            debug_full = 1;
        } else if (strcmp(argv[i], "--no-accumulate") == 0 || strcmp(argv[i], "-na") == 0) {
            no_accumulate = 1;
        } else if (strcmp(argv[i], "--save-timecodes") == 0 || strcmp(argv[i], "-st") == 0) {
            save_timecodes_enabled = 1;
            if ((i + 1) < argc && argv[i + 1][0] != '-') {
                save_timecodes_file = argv[++i];
            } else {
                save_timecodes_file = "log.txt";
            }
        } else if (strcmp(argv[i], "-cc") == 0 && (i + 1) < argc) {
            commands_file = argv[++i];
        } else if ((strcmp(argv[i], "-k") == 0 || strcmp(argv[i], "--skip") == 0) && (i + 1) < argc) {
            int val = 1;
            sscanf(argv[++i], "%d", &val);
            if (val < 1) val = 1;
            trigger_skip_count = val;
        } else if ((strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--repeat") == 0) && (i + 1) < argc) {
            int val = 1;
            sscanf(argv[++i], "%d", &val);
            if (val < 1) val = 1;
            send_repeat_count = val;
        } else if ((strcmp(argv[i], "-b") == 0 || strcmp(argv[i], "--byte") == 0) && (i + 1) < argc) {
            int val = COMMAND_BYTE_INDEX_DEFAULT;
            sscanf(argv[++i], "%d", &val);
            if (val >= 0 && val < PAYLOAD_SIZE) {
                command_byte_index = val;
            }
        } else if (strcmp(argv[i], "--gpio-a23-off") == 0) {
            gpio_a23_enabled = 0;  // отключить A23 | gpio_fia4
        } else if ((strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--time") == 0) && (i + 1) < argc) {
            int h = 0, m = 0, s = 0;
            if (sscanf(argv[++i], "%d:%d:%d", &h, &m, &s) == 3 && h >= 0 && h < 24 && m >= 0 && m < 60 && s >= 0 && s < 60) {
                pending_target_sec = h * 3600 + m * 60 + s;
                time_offset_sec = 0;
                printf("Целевое время %02d:%02d:%02d, ожидание первого пакета для привязки\n", h, m, s);
            }
        }
    }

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
    {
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

    tftp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (tftp_sock >= 0) {
        int opt_tftp = 1;
        setsockopt(tftp_sock, SOL_SOCKET, SO_REUSEADDR, &opt_tftp, sizeof(opt_tftp));
        struct sockaddr_in tftp_addr;
        memset(&tftp_addr, 0, sizeof(tftp_addr));
        tftp_addr.sin_family = AF_INET;
        tftp_addr.sin_port = htons(TFTP_PORT);
        tftp_addr.sin_addr.s_addr = INADDR_ANY;
        if (bind(tftp_sock, (struct sockaddr*)&tftp_addr, sizeof(tftp_addr)) < 0) {
            fprintf(stderr, "TFTP bind() failed on port %d\n", TFTP_PORT);
            close(tftp_sock);
            tftp_sock = -1;
        } else {
            struct timeval tv_tftp = {2, 0};
            setsockopt(tftp_sock, SOL_SOCKET, SO_RCVTIMEO, &tv_tftp, sizeof(tv_tftp));
            printf("TFTP сервер запущен на порту %d\n", TFTP_PORT);
            fprintf(log_file, "TFTP сервер запущен на порту %d\n", TFTP_PORT);
            fflush(log_file);
        }
    } else {
        fprintf(stderr, "TFTP socket() failed\n");
    }

    // ---- Сокет для приёма команд КАСУ ----
    // Диагностика на КАСУ теперь идёт через send_sock на адрес ЯЛС (см. ниже,
    // общение с КАСУ не напрямую — ЯЛС ретранслирует), отдельный сокет не нужен.
    #ifdef STRAIGHT_DIAG
        kasu_cmd_sock = socket(AF_INET, SOCK_DGRAM, 0);
        if (kasu_cmd_sock < 0) {
            fprintf(stderr, "kasu cmd socket() failed\n");
            } else {
                struct sockaddr_in cmd_addr = {
                    .sin_family = AF_INET,
                    .sin_port = htons(15001),
                    .sin_addr.s_addr = INADDR_ANY
                };
            if (bind(kasu_cmd_sock, (struct sockaddr*)&cmd_addr, sizeof(cmd_addr)) < 0) {
                fprintf(stderr, "kasu cmd bind() failed\n");
                close(kasu_cmd_sock);
                kasu_cmd_sock = -1;
            }   
        }
    #endif
    // --------------------------------------------

    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    int nfds = 3 + (tftp_sock >= 0 ? 1 : 0);
    struct pollfd fds[4];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;
    fds[1].events = POLLIN;
    fds[2].fd = control_sock;
    fds[2].events = POLLIN;
    if (tftp_sock >= 0) {
        int tftp_idx = 3;
        fds[tftp_idx].fd = tftp_sock;
        fds[tftp_idx].events = POLLIN;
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
    YlsRequestPacket last_response_pkt;
    int has_last_pkt = 0;

    // === GPIO: тестовый импульс при старте (отладка) ===
    gpio_pulse_inverted(PIN_A23_BIT); usleep(100000); gpio_pulse(PIN_A25_BIT); // gpio_fha0 тест обеих ножек
    printf("GPIO: test pulses done on A23/A25\n");                         // gpio_f6e1

    while (running) {
        if (scheduled_start && packet_counter >= first_timecode_packet) {
            send_enabled = 1;
            scheduled_start = 0;
            countdown_mode = 0;
            flight_countdown_mode = 1;
            last_countdown_print = 0;
            pattern_phase = 0;
            pattern_packet_count = 0;
            timecode_active = 1;
            timecode_start_packet = packet_counter;
            timecode_elapsed_packets = first_timecode_offset_packets;
            current_timecode_index = -1;
            msb_set = 0;
            active_timecode_count = 0;
        }

        if (!send_enabled && !scheduled_start && !countdown_mode && (packet_counter - last_idle_print) >= 100) {
            char tbuf[16];
            format_time(current_trigger_tact, tbuf, sizeof(tbuf));
            printf("[%s] Ожидание команды\n", tbuf);
            last_idle_print = packet_counter;
        }

        if (stop_activated && (packet_counter - last_idle_print) >= 100) {
            char tbuf[16];
            format_time(current_trigger_tact, tbuf, sizeof(tbuf));
            printf("[%s] Ожидание команды\n", tbuf);
            last_idle_print = packet_counter;
        }

        if (countdown_mode && (packet_counter - last_countdown_print) >= 100) {
            print_countdown();
            last_countdown_print = packet_counter;
        }

        int ret = poll(fds, nfds, 10);
        if (ret < 0) continue;


        // ---- ОБРАБОТКА ТРИГГЕРА (ЯНП) ----
        if (fds[0].revents & POLLIN) {
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;

            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
            if (strcmp(from_ip, TRIGGER_IP) != 0) continue;

            if (recvd >= 100) {
                trigger_skip_counter++;
                if (trigger_skip_counter < (uint32_t)trigger_skip_count) continue;
                trigger_skip_counter = 0;
                packet_counter++;
                if (!timecode_active) {
                    // Самотест не завершён (граница — первый таймкод циклограммы).
                    // По умолчанию бит не поднят (см. static uint8_t flags выше) — этот
                    // сброс нужен на случай повторного входа в самотест (например,
                    // загрузили новую циклограмму после предыдущего боевого цикла).
                    flags &= ~KASU_FLAG_SELFTEST_OK;
                    if (packet_counter - last_test_packet >= TEST_INTERVAL_PACKETS) {
                        last_test_packet = packet_counter;
                        // Чередуем тесты: 1 -> 2 -> 1 -> 2
                        current_test_state = (current_test_state % 2) + 1;
                        log_event(current_test_state == 1 ? "САМОТЕСТ: Запуск Теста 1 (Процессор 1)" : "САМОТЕСТ: Запуск Теста 2 (Процессор 2)");
                    }
                } else {
                    // Таймкоды активны — самотест завершён, БЦВМ в боевом режиме.
                    // Сбрасываем состояние тестов и сообщаем КАСУ о завершении самотеста.
                    if (current_test_state != 0) {
                        current_test_state = 0;
                        flags |= KASU_FLAG_SELFTEST_OK;
                        log_event("САМОТЕСТ ЗАВЕРШЁН: переход в боевой режим");
                    } else {
                        flags |= KASU_FLAG_SELFTEST_OK;
                    }
                }
                log_packet_received();

                // Сохраняем данные ЯНП
                ynp_len = 100;
                memcpy(ynp_buffer, buffer, 100);
                ynp_last_seen_packet = packet_counter;
                ynp_ever_seen = 1;

                // Извлекаем такт
                uint32_t trigger_tact = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) | ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24);
                bcvm_tick = trigger_tact;
                current_trigger_tact = trigger_tact;
                // обновление времени и компенсации (код пропущен для краткости)
                if (prev_trigger_tact > 0 && trigger_tact < prev_trigger_tact && (prev_trigger_tact - trigger_tact) > UINT32_MAX / 2) {
                    overflow_compensation += (int32_t)((uint64_t)UINT32_MAX / 100) + 1;
                    printf("Обнаружено переполнение счётчика пакетов, компенсация: +%d сек\n",
                           (int32_t)((uint64_t)UINT32_MAX / 100) + 1);
                }
                prev_trigger_tact = trigger_tact;

                if (pending_target_sec >= 0) {
                    int64_t abs_sec = (int64_t)(trigger_tact / 100) + overflow_compensation;
                    time_offset_sec = (int32_t)(pending_target_sec - (abs_sec % 86400));
                    pending_target_sec = -1;
                    save_time_offset();
                    printf("Привязка времени установлена: пакет %u, смещение: %d сек\n",
                           trigger_tact, time_offset_sec);
                }
                trigger_counter++;

                // Обработка таймкодов (старая логика)
                update_active_timecodes();
                if (timecode_active) {
                    int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
                    process_timecodes(elapsed);
                }

                // ---- ОТПРАВКА 80-БАЙТОВОГО ЗАПРОСА НА ЯЛС ----
                // Разрешаем отправку, если либо включен боевой режим (send_enabled),
                // либо циклограмма еще не стартовала (!timecode_active). 
                // Это нужно, чтобы БЦВМ могла фоново опрашивать ЯЛС и гонять самотесты 
                // до начала полета, даже если файл команд еще не загружен.
                if (send_enabled || !timecode_active) {
                    if (timecode_active && timecode_elapsed_packets >= 0) {
                        msb_set = 1;
                    }

                    YlsRequestPacket req;
                    yls_init_request(&req);
                    if (!timecode_active && current_test_state > 0) {
                        // РЕЖИМ ТЕСТИРОВАНИЯ
                        req.data.command = (current_test_state == 1) ? YV_COMMAND_TEST1 : YV_COMMAND_TEST2;
                        // Для тестов ставим маски, как было в старом send_selftest_pyro_check
                        req.data.yps_mask_BKHO_A = 0xFF;
                        for (int i = 0; i < 12; i++) req.data.yps_mask[i] = 0xFF;
                            } else {
                                // ОБЫЧНЫЙ РЕЖИМ (или ожидание)
                                req.data.command = YV_COMMAND_; 
    
                                uint8_t active_mask = calc_active_byte7();
    
                                // === БЛОКИРОВКА НЕОБРАТИМЫХ ОПЕРАЦИЙ (Safety Interlock) ===
                                // Если БЦВМ хочет отправить не нулевую маску (необратимая операция),
                                // мы обязаны проверить, дала ли КАСУ разрешение. FUSE_ARMED=1 значит
                                // «предохранитель ВЗВЕДЁН, необратимые ЗАПРЕЩЕНЫ» (см. определение флага
                                // и обработку команды КАСУ ниже: desired_fuse=1/«СНЯТЬ» -> flags &= ~FUSE_ARMED).
                                // Разрешение на выстрел — это СНЯТЫЙ бит, а не поставленный.
                                if (active_mask != 0) {
                                    if (!(flags & KASU_FLAG_FUSE_ARMED)) {
                                        // Предохранитель снят — КАСУ разрешила. Отправляем маску.
                                        // И СРАЗУ ЖЕ ставим флаг "Точка невозврата", чтобы КАСУ не смогла это отменить
                                        flags |= KASU_FLAG_IRREVERSIBLE;
                                } else {
                                        // Предохранитель взведён — необратимые запрещены. БЦВМ умная, она не будет стрелять.
                                        active_mask = 0; // Принудительно гасим маску
                                        // Логируем раз в секунду (100 пакетов), чтобы не спамить консоль
                                        if ((packet_counter % 100) == 0) {
                                            log_event("БЛОКИРОВКА: Боевая маска подавлена (предохранитель взведён, ждём СНЯТЬ от КАСУ)");
                                        }
                                    }
                                }
    
                                req.data.yps_mask_BKHO_A = active_mask;
    
                                // Здесь же можно копировать углы и другие маски, если они появятся
                                // memcpy(req.data.yps_mask, global_masks, 12);
                            }
                    // Сохраняем для возможной повторной отправки по частоте
                    last_response_pkt = req;
                    has_last_pkt = 1;

                    if (debug_full) {
                        int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
                        printf("[DEBUG-FULL] SEND mask=0x%02X command=0x%02X at packet %u elapsed=%d packets\n",
                               req.data.yps_mask_BKHO_A, req.data.command, packet_counter, elapsed);
                    }

                    // Отправка при нулевой частоте (по триггеру)
                    if (freq_interval_us == 0) {
                        for (int r = 0; r < send_repeat_count; r++) {
                            sendto(send_sock, &req, sizeof(req), 0,
                                   (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
                            sent_to_230++;
                            if (gpio_a23_enabled) gpio_pulse_inverted(PIN_A23_BIT); // A23 при отправке 80B | gpio_fib0
                            log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&req);
                            if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&req);
                        }
                        has_last_pkt = 0; // сбросим, чтобы не дублировать при частоте
                    }
                }
            }
        }

        // ---- ОТПРАВКА ПО ЧАСТОТЕ (если задана) ----
        if (send_enabled && freq_interval_us > 0 && has_last_pkt) {
            for (int r = 0; r < send_repeat_count; r++) {
                sendto(send_sock, &last_response_pkt, sizeof(last_response_pkt), 0,
                       (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
                sent_to_230++;
                gpio_pulse_inverted(PIN_A23_BIT); // A23 инвертированный при отправке по частоте | gpio_fcc0
                log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
                if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
            }
            has_last_pkt = 0;
        }

        // ---- ОТВЕТ ОТ ЯЛС ----
        int yls_fresh_this_tact = 0;
        if (fds[1].revents & POLLIN) {
            ssize_t recvd = recvfrom(send_sock, yls_buffer, sizeof(yls_buffer), 0,
                              (struct sockaddr*)&from_addr, &from_len);
            if (recvd > 0) {
                char from_ip[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
                if (strcmp(from_ip, TARGET_IP) == 0) {
                    received_from_230++;
                    int is_kasu_cmd = 0;
        #ifdef ROUTE_DIAG
                    // Проверяем, не командный ли это кадр
                    if (recvd >= KASU_CMD_V3_FRAME_LEN) {
                        uint16_t magic = ((uint16_t)yls_buffer[0] << 8) | yls_buffer[1];
                        uint16_t version = ((uint16_t)yls_buffer[2] << 8) | yls_buffer[3];
                        if (magic == KASU_CMD_MAGIC && version == KASU_CMD_VERSION_AUTH) {
                            uint8_t cmd_seq, desired_fuse;
                            int res = kasu_process_cmd_frame(yls_buffer, recvd, &last_op_seq,
                                                     &cmd_seq, &desired_fuse);
                            if (res == 1) {
                                if (desired_fuse == 0) {
                                    flags |= KASU_FLAG_FUSE_ARMED;
                                    log_event("КАСУ (через ЯЛС): ВЗВЕСТИ");
                                } else {
                                    if (!(flags & KASU_FLAG_AUTO_ABORT) && !(flags & KASU_FLAG_IRREVERSIBLE)) {
                                        flags &= ~KASU_FLAG_FUSE_ARMED;
                                        log_event("КАСУ (через ЯЛС): СНЯТЬ (разрешено)");
                                    } else {
                                        log_event("КАСУ (через ЯЛС): СНЯТЬ ОТКЛОНЕНО");
                                    }
                                }
                                last_cmd_seq_echo = cmd_seq;
                            } else if (res == -1) {
                                log_event("Ошибка команды от КАСУ (через ЯЛС)");
                            }
                            is_kasu_cmd = 1; // это команда – не сохраняем как данные ЯЛС
                        }
                    }
        #endif
                    // Если это не команда (или STRAIGHT_DIAG) – сохраняем как данные ЯЛС
                    if (!is_kasu_cmd) {
                        yls_len = recvd;
                        yls_last_seen_packet = packet_counter;
                        yls_ever_seen = 1;
                        yls_fresh_this_tact = 1;
                        gpio_pulse(PIN_A25_BIT); // импульс A25 при приёме 1432B от 230 | gpio_fhb0
                        if (recvd >= 4) {
                            log_bytes(log_file, recvd, yls_buffer);
                            if (log_to_console) log_bytes(stdout, recvd, yls_buffer);
                        }
                    }
                }
            }
        }

        // ---- ПРИЁМ КОМАНД ОТ КАСУ ----
    #ifdef STRAIGHT_DIAG
        if (kasu_cmd_sock >= 0) {
            struct pollfd pfd_cmd;
            pfd_cmd.fd = kasu_cmd_sock;
            pfd_cmd.events = POLLIN;
            int ret_cmd = poll(&pfd_cmd, 1, 0);
            if (ret_cmd > 0 && (pfd_cmd.revents & POLLIN)) {
                uint8_t cmd_buf[64];
                struct sockaddr_in from;
                socklen_t from_len = sizeof(from);
                ssize_t n = recvfrom(kasu_cmd_sock, cmd_buf, sizeof(cmd_buf), 0,
                                     (struct sockaddr*)&from, &from_len);
                if (n > 0) {
                    uint8_t cmd_seq, desired_fuse;
                    int res = kasu_process_cmd_frame(cmd_buf, n, &last_op_seq,
                                                     &cmd_seq, &desired_fuse);
                    if (res == 1) {
                        if (desired_fuse == 0) {
                            flags |= KASU_FLAG_FUSE_ARMED;
                            log_event("КАСУ: ВЗВЕСТИ");
                        } else {
                            if (!(flags & KASU_FLAG_AUTO_ABORT) && !(flags & KASU_FLAG_IRREVERSIBLE)) {
                                flags &= ~KASU_FLAG_FUSE_ARMED;
                                log_event("КАСУ: СНЯТЬ (разрешено)");
                            } else {
                                log_event("КАСУ: СНЯТЬ ОТКЛОНЕНО (AUTO_ABORT или IRREVERSIBLE)");
                            }
                        }
                        last_cmd_seq_echo = cmd_seq;
                    } else if (res == -1) {
                        log_event("Ошибка команды от КАСУ");
                    }
                }
            }
        }
    #endif
        // ---- ДИАГНОСТИКА НА КАСУ, В ТОМ ЖЕ ТАКТЕ, ЧТО И ОТВЕТ ЯЛС ----
        // Правка: общение с КАСУ не напрямую — адресат тот же, что у 80-байтного
        // запроса (ЯЛС, target_remote_addr), она ретранслирует кадр на КАСУ.
        if (yls_fresh_this_tact && (ynp_len > 0 || yls_len > 0)) {
            uint8_t ynp_health = (ynp_ever_seen &&
                (packet_counter - ynp_last_seen_packet) <= KASU_NODE_TIMEOUT_TACTS) ? 1 : 0;
            uint8_t yls_health = (yls_ever_seen &&
                (packet_counter - yls_last_seen_packet) <= KASU_NODE_TIMEOUT_TACTS) ? 1 : 0;

            uint8_t diag_buf[2048];
            size_t diag_len;
            int ret = kasu_build_diag_frame(
                diag_buf, &diag_len,
                bcvm_tick, bcvm_step, flags, last_cmd_seq_echo,
                KASU_SCHEMA_VERSION,
                ynp_len ? ynp_buffer : NULL, ynp_len, ynp_health,
                yls_len ? yls_buffer : NULL, yls_len, yls_health,
                0xC0A811F0,  // ЯНП IP
                0xC0A811E6,  // ЯЛС IP
                last_response_pkt.data.command // команда, посланная на ЯЛС в этом такте (last_response_pkt пишется каждый такт до этой точки)
            );
            if (ret == 0) {
                #ifdef STRAIGHT_DIAG
                    sendto(send_sock, diag_buf, diag_len, 0,
                    (struct sockaddr*)&kasu_diag_addr, sizeof(kasu_diag_addr));
                #else
                    sendto(send_sock, diag_buf, diag_len, 0,
                    (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
                #endif
            }
        }

        // ---- ОБНОВЛЕНИЕ bcvm_step И ФЛАГОВ ИЗ ТАЙМКОДОВ ----
        if (current_timecode_index >= 0) {
            bcvm_step = current_timecode_index;
            if (strstr(timecodes[current_timecode_index].name, "LIFT_OFF") != NULL) {
                flags |= KASU_FLAG_KP_CONTACT;
            }
            // AUTO_ABORT: автоматика ещё не реализована, бит всегда 0.
        }

        // ---- СТАРЫЙ КОД ДЛЯ CONTROL И TFTP ----
        // Обработка fds[2] – control_sock
        if (fds[2].revents & POLLIN) {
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
                    journal_start_packet = packet_counter;
                    printf("Принято таймкодов по UDP: %d\n", timecode_count);
                    if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) {
                        int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s;
                        int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation;
                        int32_t current_sec = (int32_t)(abs_sec % 86400);
                        int32_t diff_sec = target_sec - current_sec;
                        if (diff_sec < 0) diff_sec += 86400;
                        if (diff_sec >= 0 && diff_sec < 86400) {
                            schedule_packet = packet_counter + diff_sec * 100;
                            schedule_delay_packets = diff_sec * 100;
                            first_timecode_packet = schedule_packet + first_timecode_offset_packets;
                            scheduled_start = 1;
                            countdown_mode = 1;
                            last_countdown_print = 0;
                            send_enabled = 0;
                            timecode_active = 0;
                            msb_set = 0;
                            active_timecode_count = 0;
                            stop_activated = 0;
                            char tbuf[16];
                            format_time(current_trigger_tact, tbuf, sizeof(tbuf));
                            printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n",
                                   tbuf, start_time_h, start_time_m, start_time_s, diff_sec,
                                   (first_timecode_packet - packet_counter + 99) / 100);
                        } else {
                            printf("\033[31mОшибка: время старта %02d:%02d:%02d уже прошло, пакет игнорирован\033[0m\n",
                                   start_time_h, start_time_m, start_time_s);
                        }
                    } else if (start_delay_packets >= 0) {
                        printf("Задержка старта: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10);
                        schedule_packet = packet_counter + start_delay_packets;
                        schedule_delay_packets = start_delay_packets;
                        first_timecode_packet = schedule_packet + first_timecode_offset_packets;
                        scheduled_start = 1;
                        countdown_mode = 1;
                        last_countdown_print = 0;
                        send_enabled = 0;
                        timecode_active = 0;
                        msb_set = 0;
                        active_timecode_count = 0;
                        stop_activated = 0;
                        char tbuf[16];
                        format_time(current_trigger_tact, tbuf, sizeof(tbuf));
                        printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n",
                               tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100);
                    } else {
                        printf("\033[31mОшибка: не указано время старта (START_UTC_TIME) или задержка (START_DELAY_MS), пакет игнорирован\033[0m\n");
                    }
                }
            }
        }

        // Обработка tftp_sock
        if (tftp_sock >= 0 && fds[3].revents & POLLIN) {
            static unsigned char tftp_buf[TFTP_BUF_SIZE];
            static struct sockaddr_in tftp_client;
            static socklen_t tftp_client_len;
            static unsigned char tftp_ack[4];
            static int tftp_expected_block;
            static FILE* tftp_file;
            static char tftp_local_name[256];
            static char* tftp_slash;
            static int tftp_ch;

            memset(tftp_buf, 0, sizeof(tftp_buf));
            memset(&tftp_client, 0, sizeof(tftp_client));
            tftp_client_len = sizeof(tftp_client);

            int tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0,
                                 (struct sockaddr*)&tftp_client, &tftp_client_len);
            if (tftp_n < 4) continue;

            int tftp_op = (tftp_buf[0] << 8) | tftp_buf[1];
            char* tftp_filename = (char*)(tftp_buf + 2);

            memset(tftp_local_name, 0, sizeof(tftp_local_name));
            tftp_slash = strrchr(tftp_filename, '/');
            if (tftp_slash) {
                strncpy(tftp_local_name, tftp_slash + 1, sizeof(tftp_local_name) - 1);
            } else {
                strncpy(tftp_local_name, tftp_filename, sizeof(tftp_local_name) - 1);
            }

            if (tftp_op == OP_WRQ) {
                tftp_file = fopen(tftp_local_name, "wb");
                if (!tftp_file) {
                    memset(tftp_buf, 0, sizeof(tftp_buf));
                    tftp_buf[1] = OP_ERROR;
                    tftp_buf[3] = 2;
                    strcpy((char*)(tftp_buf + 4), "Access violation");
                    sendto(tftp_sock, tftp_buf, 21, 0,
                           (struct sockaddr*)&tftp_client, tftp_client_len);
                    continue;
                }

                memset(tftp_ack, 0, 4);
                tftp_ack[1] = OP_ACK;
                sendto(tftp_sock, tftp_ack, 4, 0,
                       (struct sockaddr*)&tftp_client, tftp_client_len);

                tftp_expected_block = 1;
                while (1) {
                    memset(tftp_buf, 0, sizeof(tftp_buf));
                    memset(&tftp_client, 0, sizeof(tftp_client));
                    tftp_client_len = sizeof(tftp_client);

                    tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0,
                                     (struct sockaddr*)&tftp_client, &tftp_client_len);
                    if (tftp_n < 4) break;

                    tftp_op = (tftp_buf[0] << 8) | tftp_buf[1];
                    int tftp_block = (tftp_buf[2] << 8) | tftp_buf[3];

                    if (tftp_op == OP_DATA && tftp_block == tftp_expected_block) {
                        int data_len = tftp_n - 4;
                        fwrite(tftp_buf + 4, 1, data_len, tftp_file);
                        tftp_expected_block++;

                        memset(tftp_ack, 0, 4);
                        tftp_ack[1] = OP_ACK;
                        tftp_ack[2] = (tftp_block >> 8) & 0xFF;
                        tftp_ack[3] = tftp_block & 0xFF;
                        sendto(tftp_sock, tftp_ack, 4, 0,
                               (struct sockaddr*)&tftp_client, tftp_client_len);

                        if (data_len < TFTP_DATA_SIZE) {
                            fclose(tftp_file);
                            printf("TFTP: '%s' принят\n", tftp_local_name);
                            fprintf(log_file, "TFTP: '%s' принят\n", tftp_local_name);

                            printf("\n=== Принятый файл таймкодов (TFTP) ===\n");
                            tftp_file = fopen(tftp_local_name, "rb");
                            if (tftp_file) {
                                fseek(tftp_file, 0, SEEK_END);
                                long fsize = ftell(tftp_file);
                                rewind(tftp_file);
                                if (fsize > 0 && fsize < 65536) {
                                    char* tftp_data = (char*)malloc(fsize + 1);
                                    if (tftp_data) {
                                        fread(tftp_data, 1, fsize, tftp_file);
                                        tftp_data[fsize] = '\0';
                                        printf("%s", tftp_data);
                                        printf("\n=== Конец файла ===\n\n");
                                        parse_timecode_data(tftp_data, fsize);
                                        if (timecode_count > 0) {
                                            journal_start_packet = packet_counter;
                                            printf("Принято таймкодов по TFTP: %d\n", timecode_count);
                                            if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) {
                                                int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s;
                                                int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation;
                                                int32_t current_sec = (int32_t)(abs_sec % 86400);
                                                int32_t diff_sec = target_sec - current_sec;
                                                if (diff_sec < 0) diff_sec += 86400;
                                                if (diff_sec >= 0 && diff_sec < 86400) {
                                                    schedule_packet = packet_counter + diff_sec * 100;
                                                    schedule_delay_packets = diff_sec * 100;
                                                    first_timecode_packet = schedule_packet + first_timecode_offset_packets;
                                                    scheduled_start = 1;
                                                    countdown_mode = 1;
                                                    last_countdown_print = 0;
                                                    send_enabled = 0;
                                                    timecode_active = 0;
                                                    msb_set = 0;
                                                    active_timecode_count = 0;
                                                    stop_activated = 0;
                                                    char tbuf[16];
                                                    format_time(current_trigger_tact, tbuf, sizeof(tbuf));
                                                    printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n",
                                                           tbuf, start_time_h, start_time_m, start_time_s, diff_sec,
                                                           (first_timecode_packet - packet_counter + 99) / 100);
                                                } else {
                                                    printf("\033[31mОшибка: время старта %02d:%02d:%02d уже прошло, пакет игнорирован\033[0m\n",
                                                           start_time_h, start_time_m, start_time_s);
                                                }
                                            } else if (start_delay_packets >= 0) {
                                                printf("Задержка старта: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10);
                                                schedule_packet = packet_counter + start_delay_packets;
                                                schedule_delay_packets = start_delay_packets;
                                                first_timecode_packet = schedule_packet + first_timecode_offset_packets;
                                                scheduled_start = 1;
                                                countdown_mode = 1;
                                                last_countdown_print = 0;
                                                send_enabled = 0;
                                                timecode_active = 0;
                                                msb_set = 0;
                                                active_timecode_count = 0;
                                                stop_activated = 0;
                                                char tbuf[16];
                                                format_time(current_trigger_tact, tbuf, sizeof(tbuf));
                                                printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n",
                                                       tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100);
                                            } else {
                                                printf("\033[31mОшибка: не указано время старта (START_UTC_TIME) или задержка (START_DELAY_MS), пакет игнорирован\033[0m\n");
                                            }
                                        }
                                        free(tftp_data);
                                    }
                                }
                                fclose(tftp_file);
                            }
                            fflush(log_file);
                            break;
                        }
                    }
                }
            }
        }

        // ---- Вывод статистики потерь (один раз) ----
        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) {
            uint32_t lost = sent_to_230 - received_from_230;
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n",
                   sent_to_230, received_from_230, lost,
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f);
            last_loss_print = packet_counter;
        }

        // ---- Восстановленный flight_countdown_mode ----
        if (flight_countdown_mode && (packet_counter - last_countdown_print) >= 100) {
            if (timecode_active && active_timecode_count == 0 && current_timecode_index + 1 >= timecode_count) {
                flight_countdown_mode = 0;
            } else {
                print_flight_countdown();
            }
            last_countdown_print = packet_counter;
        }
    }

    // ---- ЗАКРЫТИЕ СОКЕТОВ ----
    if (kasu_cmd_sock >= 0) close(kasu_cmd_sock);
    printf("Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n",
           TARGET_IP, sent_to_230, TARGET_IP, received_from_230,
           sent_to_230 - received_from_230);
    fprintf(log_file, "Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n",
            TARGET_IP, sent_to_230, TARGET_IP, received_from_230,
            sent_to_230 - received_from_230);
    fclose(log_file);
    close(recv_sock);
    close(send_sock);
    close(control_sock);
    if (tftp_sock >= 0) close(tftp_sock);
    return 0;
}