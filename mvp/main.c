// file: main_new.c // 0000
// UDP trigger handler with dynamic source filtering, scheduled start, timecode file, and alternating byte7 pattern // 0001

#include <arpa/inet.h>              // htonl, ntohl, inet_ntop, inet_pton // 0002
#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t // 0003
#include <string.h>                 // memset, strcmp, strncpy, strtok // 0004
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM // 0005
#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF // 0006
#include <unistd.h>                 // close, usleep // 0007
#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose, sscanf // 0008
#include <poll.h>                   // pollfd, poll, POLLIN // 0009
#include <stdlib.h>                 // abs // 000a
#include <fcntl.h>                  // O_RDONLY // 000b
#include <errno.h>                  // errno, EAGAIN, EWOULDBLOCK // 000c
#include <sys/ioctl.h>              // ioctl // 000c1
#include <libgen.h>                 // basename // 000d
#include <time.h>                   // clock_gettime, CLOCK_MONOTONIC (самотест по wall-clock) // 000e

#include "yls_packet.h" // 000f
#include "timecode_engine.h"     // get_timecode_byte7, timecode_commands_has_cmd, parse_timecode_data, load_commands_from_file, process_timecodes, update_active_timecodes, calc_active_byte7
#include "kasu_protocol.h" // 000g
#include "yav_ioctl.h"                 // YAV_IOCTL_READ_100, YAV_IOCTL_WRITE_80, YAV_IOCTL_READ_1432, SND_BUF_80, RCV_BUF_1432 // 000g1

#define BCVM_VERSION "1.17.0.05" // вынос timecode_engine в отдельный модуль | da5g // 000h
#define BUFFER_SIZE 65536 // 000i
#define TRIGGER_IP "192.168.17.240" // 000j
#define LOCAL_TRIGGER_PORT 100 // 000k
#define REMOTE_TRIGGER_PORT 200 // 000l
#define TARGET_IP "192.168.17.230" // 000m
#define LOCAL_TARGET_PORT 200 // 000n
#define REMOTE_TARGET_PORT 101 // 000o
#define LOCAL_CONTROL_PORT 4000 // 000p
#define PAYLOAD_SIZE 80 // 000q
#define COMMAND_BYTE_INDEX_DEFAULT 7 // 000r
#define PATTERN_PHASE1_PACKETS_DEFAULT 50 // 000s
#define COMMAND_DURATION_MS_DEFAULT 500 // 000t
#define BYTE7_PHASE1 0x1F // 000u
#define BYTE7_PHASE2 0xE0 // 000v
#define MAX_TIMECODES 64 // 000w
#define MAX_TIMECODE_NAME 128 // 000x
#define MAX_LINE 256 // 000y
#define TFTP_PORT 69 // 000z
#define TFTP_BUF_SIZE 516 // 0010
#define TFTP_DATA_SIZE 512 // 0011
#define CHAR_DEV_PATH "/dev/yav"       // путь к символьному устройству ядра // 0011a
#define OP_RRQ 1 // 0012
#define OP_WRQ 2 // 0013
#define OP_DATA 3 // 0014
#define OP_ACK 4 // 0015
#define OP_ERROR 5 // 0016


// ===== Выбор маршрута диагностики и команд ===== // 0017
// Раскомментируйте одну из строк: // 0018
#define STRAIGHT_DIAG      // Прямая связь с КАСУ - ОСНОВНОЙ РЕЖИМ (решение 10.07.2026) | da5g // 0019
//#define ROUTE_DIAG         // Через ЯЛС (запасной режим, условная компиляция) // 001a

#if defined(STRAIGHT_DIAG) && defined(ROUTE_DIAG) // 001b
    #error "Выбрать только один режим: STRAIGHT_DIAG или ROUTE_DIAG" // 001c
#endif // 001d

#if !defined(STRAIGHT_DIAG) && !defined(ROUTE_DIAG) // 001e
    // По умолчанию – старая модель // 001f
    #define STRAIGHT_DIAG // 001g
#endif // 001h

#ifdef STRAIGHT_DIAG // 001i
    #define KASU_DIAG_IP   "192.168.17.25"   // Реальный IP КАСУ | da5g // 001j
    #define KASU_DIAG_PORT 15000                // Порт, на котором КАСУ слушает диагностику | da5g // 001k
#endif // 001l

struct Timecode { // 001m
    char name[MAX_TIMECODE_NAME]; // 001n
    int32_t offset_ms; // 001o
}; // 001p

struct TimecodeCommand { // 001q
    char name[MAX_TIMECODE_NAME]; // 001r
    uint8_t byte7; // 001s
}; // 001t

static struct TimecodeCommand timecode_commands[] = { // 001u
    {"TIMECODE_1",  0x00}, // 001v
    {"TIMECODE_2",  0x01}, // 001w
    {"TIMECODE_3",  0x02}, // 001x
    {"TIMECODE_4",  0x04}, // 001y
    {"TIMECODE_5",  0x08}, // 001z
    {"TIMECODE_6",  0x10}, // 0020
    {"TIMECODE_7",  0x20}, // 0021
    {"TIMECODE_8",  0x40}, // 0022
    {"TIMECODE_9",  0x00}, // 0023
    {"TIMECODE_10", 0x01}, // 0024
    {"TIMECODE_11", 0x02}, // 0025
    {"TIMECODE_12", 0x04}, // 0026
    {"TIMECODE_13", 0x08}, // 0027
    {"TIMECODE_14", 0x10}, // 0028
    {"TIMECODE_15", 0x20}, // 0029
    {"TIMECODE_16", 0x40}, // 002a
    {"TIMECODE_17", 0x00}, // 002b
    {"TIMECODE_18", 0x01}, // 002c
    {"TIMECODE_19", 0x02}, // 002d
    {"TIMECODE_20", 0x04}, // 002e
    {"TIMECODE_21", 0x08}, // 002f
    {"TIMECODE_22", 0x10}, // 002g
    {"TIMECODE_23", 0x20}, // 002h
    {"TIMECODE_24", 0x40}, // 002i
    {"TIMECODE_25", 0x00}, // 002j
    {"TIMECODE_26", 0x01}, // 002k
    {"TIMECODE_27", 0x02}, // 002l
    {"TIMECODE_28", 0x04}, // 002m
    {"TIMECODE_29", 0x08}, // 002n
    {"TIMECODE_30", 0x10}, // 002o
    {"TIMECODE_31", 0x20}, // 002p
    {"TIMECODE_32", 0x40}, // 002q
    {"TIMECODE_33", 0x00} // 002r
}; // 002s

static int timecode_command_count = sizeof(timecode_commands) / sizeof(timecode_commands[0]); // 002t

static volatile sig_atomic_t running = 1; // 002u
static int use_char_dev = 0;             // флаг: 1 = обмен через /dev/yav, 0 = UDP (по умолчанию) // 002u1
static int char_dev_fd = -1;             // файловый дескриптор /dev/yav // 002u2
// ---- НОВЫЕ ПЕРЕМЕННЫЕ ДЛЯ КАСУ ---- // 002v
static uint8_t ynp_buffer[100]; // 002w
static uint8_t yls_buffer[8192]; // 002x
static size_t ynp_len = 0; // 002y
static size_t yls_len = 0; // 002z
static uint32_t bcvm_tick = 0; // 0030
static uint16_t bcvm_step = 0; // 0031
// SELFTEST_OK не поднят по умолчанию: борт стартует в самотесте (по умолчанию // 0032
// тестируемся, флаг поднимается только когда самотест завершён — см. основной // 0033
// цикл, переход по timecode_active). // 0034
static uint8_t flags = KASU_FLAG_FUSE_ARMED; // 0035
static uint8_t last_cmd_seq_echo = 0; // 0036
static uint32_t last_op_seq = 0; // 0037

// Живость источников (для seg_health в диагностическом кадре КАСУ) — // 0038
// по такту последнего реально принятого пакета от каждого абонента. // 0039
#define KASU_NODE_TIMEOUT_TACTS 50  // такт борта = один пакет ЯНП (~10 мс по протоколу) | da5g // 003a
static uint32_t ynp_last_seen_packet = 0; // 003b
static uint32_t yls_last_seen_packet = 0; // 003c
static int ynp_ever_seen = 0; // 003d
static int yls_ever_seen = 0; // 003e
static int kasu_cmd_sock = -1; // 003f
// ----------------------------------------- // 003g
static volatile sig_atomic_t send_enabled = 0; // 003h
static volatile sig_atomic_t scheduled_start = 0; // 003i
static volatile sig_atomic_t timecode_triggered = 0; // 003j
static int log_to_console = 0; // 003k
static int no_log = 0; // 003l
static FILE* log_file = NULL; // 003m
static int freq_interval_us = 0; // 003n
static uint32_t allowed_control_ip = 0; // 003o
static int immediate_start = 0; // 003p
static int pattern_phase = 0; // 003q
static int pattern_packet_count = 0; // 003r
static int pattern_phase1_duration = PATTERN_PHASE1_PACKETS_DEFAULT; // 003s
static int countdown_mode = 0; // 003t
static int flight_countdown_mode = 0; // 003u
static int stop_activated = 0; // 003v
static uint64_t last_countdown_print = 0; // 003w
static uint64_t last_idle_print = 0; // 003x
static int recv_sock = -1; // 003x0 — сокет приёма от ЯНП (240), файлово-статический для обёрток
static int send_sock = -1; // 003y
static struct sockaddr_in target_remote_addr; // 003z
static uint64_t schedule_packet = 0; // 0040
static uint64_t timecode_start_packet = 0; // 0041
static uint64_t program_start_packet = 0; // 0042

static struct Timecode timecodes[MAX_TIMECODES]; // 0043
static int timecode_count = 0; // 0044
static int timecode_active = 0; // 0045
static int32_t timecode_elapsed_packets = 0; // 0046
static int current_timecode_index = -1; // 0047
static const char* timecode_file = NULL; // 0048
static const char* commands_file = NULL; // 0049
static int64_t start_delay_packets = -1; // 004a
static int64_t schedule_delay_packets = 0; // 004b
static int start_time_h = -1, start_time_m = -1, start_time_s = -1; // 004c
static int timecode_sending = 0; // 004d
static int msb_set = 0; // 004e
static int64_t first_timecode_offset_packets = 0; // 004f
static uint64_t first_timecode_packet = 0; // 004g
static uint64_t journal_start_packet = 0; // 004h
static uint32_t packet_counter = 0; // 004i
static uint32_t current_trigger_tact = 0; // 004j
static uint32_t prev_trigger_tact = 0; // 004k
static int32_t time_offset_sec = 0; // 004l
static int32_t overflow_compensation = 0; // 004m
static int32_t pending_target_sec = -1; // 004n
static const char* time_offset_file = "time_offset.txt"; // 004o
#define MAX_JOURNAL_ENTRIES 1000000 // 004p
static char journal[MAX_JOURNAL_ENTRIES][256]; // 004q
static int journal_count = 0; // 004r
static int cmd_sent_counter = 0; // 004s
static int command_duration_packets = COMMAND_DURATION_MS_DEFAULT / 10; // 004t
static int debug_mode = 0; // 004u
static int debug_full = 0; // 004v
static int save_timecodes_enabled = 0; // 004w
static const char* save_timecodes_file = NULL; // 004x
static int no_accumulate = 0; // 004y
#define MAX_ACTIVE_TIMECODES 64 // 004z
static struct { // 0050
    const char* name; // 0051
    int32_t lifetime_packets; // 0052
    uint8_t byte7; // 0053
} active_timecodes[MAX_ACTIVE_TIMECODES]; // 0054
static int active_timecode_count = 0; // 0055
static uint64_t last_debug_print = 0; // 0056
static uint64_t last_active_debug_print = 0; // 0057
static int last_debug_byte7_tick = 0; // 0058
static int trigger_skip_count = 1; // 0059
static uint32_t trigger_skip_counter = 0; // 005a
static int send_repeat_count = 1; // 005b
static int command_byte_index = COMMAND_BYTE_INDEX_DEFAULT; // 005c
static int tftp_sock = -1; // 005d
static uint32_t sent_to_230 = 0; // 005e
static uint32_t received_from_230 = 0; // 005f
static uint64_t last_loss_print = 0; // 005g

// === Методы-обёртки для обмена с ЯЛС (230) === // 005g1
static int send_to_230(const YlsRequestPacket* req);   // отправка 80-байтного пакета на ЯЛС | 005g2
static int recv_from_230(uint8_t* buf, size_t buf_size); // приём данных от ЯЛС (1432 байт) | 005g3
static int recv_from_240(uint8_t* buf, size_t buf_size); // приём данных от ЯНП (100 байт) | 005g3a

// === Реализация методов-обёрток === // 005g4
static int send_to_230(const YlsRequestPacket* req) { // отправка 80-байтного пакета | 005g5
    if (use_char_dev) { // режим символьного устройства | 005g6
        if (ioctl(char_dev_fd, YAV_IOCTL_WRITE_80, req) < 0) { // отправка через ioctl | 005g7
            perror("ioctl YAV_IOCTL_WRITE_80 failed"); // 005g8
            return -1; // 005g9
        } // 005ga
        return 0; // успех | 005gb
    } else { // режим UDP | 005gc
        ssize_t sent = sendto(send_sock, req, sizeof(*req), 0, // 005gd
               (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr)); // 005ge
        return (sent == sizeof(*req)) ? 0 : -1; // проверка что отправлено 80 байт | 005gf
    } // 005gg
} // 005gh

static int recv_from_230(uint8_t* buf, size_t buf_size) { // приём данных от ЯЛС | 005gi
    if (use_char_dev) { // режим символьного устройства | 005gj
        if (ioctl(char_dev_fd, YAV_IOCTL_READ_1432, buf) < 0) { // приём через ioctl | 005gk
            if (errno != EAGAIN) perror("ioctl YAV_IOCTL_READ_1432 failed"); // 005gl
            return -1; // 005gm
        } // 005gn
        return RCV_BUF_1432; // всегда 1432 байт в режиме СУ | 005go
    } else { // режим UDP | 005gp
        struct sockaddr_in from; // 005gq
        socklen_t from_len = sizeof(from); // 005gr
        ssize_t recvd = recvfrom(send_sock, buf, buf_size, MSG_DONTWAIT, // неблокирующий приём | 005gs
                          (struct sockaddr*)&from, &from_len); // 005gt
        return (recvd > 0) ? (int)recvd : -1; // возвращаем размер или -1 при ошибке | 005gu
    } // 005gv
} // 005gw

static int recv_from_240(uint8_t* buf, size_t buf_size) { // неблокирующий приём от ЯНП | 005gx
    if (use_char_dev) { // режим СУ — ioctl с O_NONBLOCK | 005gy
        if (ioctl(char_dev_fd, YAV_IOCTL_READ_100, buf) < 0) { // 005gz
            if (errno == EAGAIN) return -1; // нет данных — не ошибка | 005h0
            perror("ioctl YAV_IOCTL_READ_100 failed"); // 005h1
            return -1; // 005h2
        } // 005h3
        return RCV_BUF_100; // всегда 100 байт | 005h4
    } else { // режим UDP | 005h5
        struct sockaddr_in from; // 005h6
        socklen_t from_len = sizeof(from); // 005h7
        ssize_t recvd = recvfrom(recv_sock, buf, buf_size, MSG_DONTWAIT, // 005h8
                          (struct sockaddr*)&from, &from_len); // 005h9
        return (recvd > 0) ? (int)recvd : -1; // 005ha
    } // 005hb
} // 005hc

void signal_handler(int sig) { // 005h
    (void)sig; // 005i
    if (send_sock >= 0) { // 005j
        YlsRequestPacket stop_req; // 005k
        yls_init_request(&stop_req); // 005l
        stop_req.data.yps_mask_BKHO_A = 0xFF; // 005m
        stop_req.data.yps_mask[0] = 0; // 005n
        send_to_230(&stop_req); // отправка стоп-пакета через обёртку | 005op
        usleep(100000); // 005q
    } // 005r
    if (save_timecodes_enabled && journal_count > 0 && save_timecodes_file) { // 005s
        FILE* jf = fopen(save_timecodes_file, "w"); // 005t
        if (jf) { // 005u
            int i = 0; // 005v
            while (i < journal_count) { // 005w
                int first_of_group = i; // 005x
                const char* first_line = journal[i]; // 005y
                const char* state_start = strstr(first_line, "State: "); // 005z
                int j = i; // 0060
                while (j + 1 < journal_count) { // 0061
                    const char* next_state_start = strstr(journal[j + 1], "State: "); // 0062
                    if (!state_start || !next_state_start) break; // 0063
                    if (strcmp(state_start, next_state_start) != 0) break; // 0064
                    j++; // 0065
                } // 0066
                if (j > first_of_group) { // 0067
                    fprintf(jf, "%s\n", journal[first_of_group]); // 0068
                    fprintf(jf, "...\n"); // 0069
                    fprintf(jf, "%s\n", journal[j]); // 006a
                } else { // 006b
                    fprintf(jf, "%s\n", journal[i]); // 006c
                } // 006d
                i = j + 1; // 006e
            } // 006f
            fclose(jf); // 006g
            printf("Журнал сохранён в %s (%d записей)\n", save_timecodes_file, journal_count); // 006h
        } // 006i
    } // 006j
    running = 0; // 006k
} // 006l

// fill_response_packet удалена, заменена на работу с YlsRequestPacket // 006m

static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) { // 006n
    if (no_log) return; // 006o
    int bi = command_byte_index; // 006p
    fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u (byte%d=%03u)\n", // 006q
            size, data[0], data[1], data[2], data[3], data[4], // 006r
            data[5], data[6], data[7], data[8], data[9], data[10], // 006s
            bi, bi < size ? data[bi] : 0); // 006t
    fflush(out); // 006u
} // 006v

static uint64_t get_packet_time(void) { // 006w
    return packet_counter; // 006x
} // 006y

static const char* get_system_state(void) { // 006z
    if (timecode_count == 0) return "ОЖИДАНИЕ_ФАЙЛА"; // 0070
    if (!timecode_active) return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА"; // 0071
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) { // 0072
        static char state_buf[64]; // 0073
        snprintf(state_buf, sizeof(state_buf), "ТАЙМКОД_%s", timecodes[current_timecode_index].name); // 0074
        return state_buf; // 0075
    } // 0076
    return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА"; // 0077
} // 0078

static void log_packet_received(void) { // 0079
    uint64_t elapsed_packets = packet_counter - journal_start_packet; // 007a
    const char* state = get_system_state(); // 007b
    char msg[256]; // 007c
    snprintf(msg, sizeof(msg), "PACKET#%u Elapsed: %llu packets (%llu ms) State: %s", // 007d
             current_trigger_tact, elapsed_packets, elapsed_packets * 10, state); // 007e
    if (save_timecodes_enabled && journal_count < MAX_JOURNAL_ENTRIES) { // 007f
        strncpy(journal[journal_count], msg, sizeof(journal[journal_count]) - 1); // 007g
        journal[journal_count][sizeof(journal[journal_count]) - 1] = '\0'; // 007h
        journal_count++; // 007i
    } // 007j
    if (log_to_console) printf("%s\n", msg); // 007k
} // 007l

static void format_time(uint32_t packet_no, char* buf, size_t bufsz) { // 007m
    int64_t abs_sec = (int64_t)(packet_no / 100) + time_offset_sec + overflow_compensation; // 007n
    while (abs_sec < 0) abs_sec += 86400; // 007o
    uint32_t sec = (uint32_t)(abs_sec % 86400); // 007p
    snprintf(buf, bufsz, "%02u:%02u:%02u", sec / 3600, (sec / 60) % 60, sec % 60); // 007q
} // 007r

static void save_time_offset(void) { // 007s
    FILE* f = fopen(time_offset_file, "w"); // 007t
    if (f) { // 007u
        int32_t sec = (time_offset_sec % 86400 + 86400) % 86400; // 007v
        fprintf(f, "%02d:%02d:%02d\n", sec / 3600, (sec / 60) % 60, sec % 60); // 007w
        fclose(f); // 007x
    } // 007y
} // 007z

static void load_time_offset(void) { // 0080
    FILE* f = fopen(time_offset_file, "r"); // 0081
    if (f) { // 0082
        int h = 0, m = 0, s = 0; // 0083
        if (fscanf(f, "%d:%d:%d", &h, &m, &s) == 3) { // 0084
            time_offset_sec = h * 3600 + m * 60 + s; // 0085
            printf("Загружено смещение времени: %02d:%02d:%02d (%d сек)\n", h, m, s, time_offset_sec); // 0086
        } // 0087
        fclose(f); // 0088
    } // 0089
} // 008a

static void log_event(const char* msg) { // 008b
    char tbuf[16]; // 008c
    format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 008d
    fprintf(log_file, "[%s] %s\n", tbuf, msg); // 008e
    fflush(log_file); // 008f
    printf("[%s] %s\n", tbuf, msg); // 008g
} // 008h

// ==== Самотест: проверка компонентов // 008i
// тесты 1 и 2 - проверка пироцепей по средствам отправления маски с командой 1/2 соответсенно // 008j
// тест 1: проверка работы 1 процессора, тест 2 првоерка работы 2 процессора // 008k
// команда 0 - обычное срабатывания пироканала // 008l
// пока БЦВМ в самотестировании и с запретом на необратимые операции команда 0 с активной маской НЕВОЗМОЖНА // 008m
// ВАЖНО! // 008n
//ВСЕ ЦИКЛЫ РАБОТЫ ЗАВЯЗАНЫ ТОЛЬКО НА ТРИГЕРАХ ЯНП. // 008o
#define TEST_INTERVAL_PACKETS 1000 // Интервал тестов в пакетах ЯНП (1000 пакетов = 10 сек) | da5g // 008p
static uint32_t last_test_packet = 0; // 008q
static int current_test_state = 0; // 0 - нет теста, 1 - TEST1, 2 - TEST2 | da5g // 008r

static void print_countdown(void) { // 008s
    char tbuf[16]; // 008t
    format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 008u
    int64_t to_first = first_timecode_packet - packet_counter; // 008v
    int64_t to_start = schedule_packet - packet_counter; // 008w
    printf("[%s] Время до первой команды: %lld сек. Время до старта: %lld сек\n", // 008x
           tbuf, (to_first + 99) / 100, (to_start + 99) / 100); // 008y
} // 008z

static const char* get_current_command_name(void) { // 0090
    if (active_timecode_count > 0) { // 0091
        for (int i = active_timecode_count - 1; i >= 0; i--) { // 0092
            if (active_timecodes[i].byte7 != 0 || strcmp(active_timecodes[i].name, "START_BIT7") != 0) { // 0093
                return active_timecodes[i].name; // 0094
            } // 0095
        } // 0096
        return active_timecodes[active_timecode_count - 1].name; // 0097
    } // 0098
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) { // 0099
        return timecodes[current_timecode_index].name; // 009a
    } // 009b
    return "—"; // 009c
} // 009d

static void print_flight_countdown(void) { // 009e
    char tbuf[16]; // 009f
    format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 009g
    int64_t to_start = schedule_packet - packet_counter; // 009h
    const char* cmd = get_current_command_name(); // 009i
    int64_t diff = (to_start + 99) / 100; // 009j
    if (stop_activated) { // 009k
        diff = -diff; // 009l
    } // 009m
    if (diff >= 0) { // 009n
        printf("[%s] Команда %s. Время до старта: %lld сек\n", tbuf, cmd, diff); // 009o
    } else { // 009p
        printf("[%s] Команда %s. Время полёта: %lld сек\n", tbuf, cmd, -diff); // 009q
    } // 009r
} // 009s

static uint8_t get_timecode_byte7(const char* name); // 009t
static int timecode_commands_has_cmd(const char* name); // 009u

static const struct Timecode default_timecodes[] = { // 009v
    {"TIMECODE_1", -500}, // 009w
    {"TIMECODE_2", -400}, // 009x
    {"TIMECODE_3", -300}, // 009y
    {"TIMECODE_4", -200}, // 009z
    {"TIMECODE_5", -100}, // 00a0
    {"TIMECODE_6", 0}, // 00a1
    {"TIMECODE_7", 100}, // 00a2
    {"TIMECODE_8", 200}, // 00a3
    {"TIMECODE_9", 300}, // 00a4
    {"TIMECODE_10", 400}, // 00a5
    {"TIMECODE_11", 500}, // 00a6
    {"TIMECODE_12", 600}, // 00a7
    {"TIMECODE_13", 700}, // 00a8
    {"TIMECODE_14", 800}, // 00a9
    {"TIMECODE_15", 900}, // 00aa
    {"TIMECODE_16", 1000}, // 00ab
    {"TIMECODE_17", 1100}, // 00ac
    {"TIMECODE_18", 1200}, // 00ad
    {"TIMECODE_19", 1300}, // 00ae
    {"TIMECODE_20", 1400}, // 00af
    {"TIMECODE_21", 1500}, // 00ag
    {"TIMECODE_22", 1600}, // 00ah
    {"TIMECODE_23", 1700}, // 00ai
    {"TIMECODE_24", 1800}, // 00aj
    {"TIMECODE_25", 1900}, // 00ak
    {"TIMECODE_26", 2000}, // 00al
    {"TIMECODE_27", 2100}, // 00am
    {"TIMECODE_28", 2200}, // 00an
    {"TIMECODE_29", 2300}, // 00ao
    {"TIMECODE_30", 2400}, // 00ap
    {"TIMECODE_31", 2500}, // 00aq
    {"TIMECODE_32", 2600}, // 00ar
    {"TIMECODE_33", 2700} // 00as
}; // 00at
static const int default_timecode_count = sizeof(default_timecodes) / sizeof(default_timecodes[0]); // 00au

static void load_commands_from_file(const char* filename); // 00av
static void parse_timecode_data(const char* data, ssize_t len); // 00aw

static void parse_timecode_data(const char* data, ssize_t len) { // 00ax
    timecode_count = 0; // 00ay
    first_timecode_offset_packets = 0; // 00az
    start_delay_packets = -1; // 00b0
    const char* p = data; // 00b1
    const char* end = data + len; // 00b2
    char line[MAX_LINE]; // 00b3
    while (p < end && timecode_count < MAX_TIMECODES) { // 00b4
        const char* nl = p; // 00b5
        while (nl < end && *nl != '\n' && *nl != '\r') nl++; // 00b6
        size_t line_len = nl - p; // 00b7
        if (line_len >= MAX_LINE) line_len = MAX_LINE - 1; // 00b8
        if (line_len > 0) { // 00b9
            memcpy(line, p, line_len); // 00ba
            line[line_len] = '\0'; // 00bb
            if (strncmp(line, "SET_UTC_TIME", 12) == 0) { // 00bc
                int h = 0, m = 0, s = 0; // 00bd
                if (sscanf(line, " SET_UTC_TIME = %d : %d : %d", &h, &m, &s) == 3) { // 00be
                    int32_t target_sec = h * 3600 + m * 60 + s; // 00bf
                    int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + overflow_compensation; // 00bg
                    time_offset_sec = (int32_t)(target_sec - (abs_sec % 86400)); // 00bh
                    pending_target_sec = -1; // 00bi
                    save_time_offset(); // 00bj
                    printf("Время установлено: %02d:%02d:%02d, смещение: %d сек\n", h, m, s, time_offset_sec); // 00bk
                } // 00bl
            } else if (strncmp(line, "START_UTC_TIME", 14) == 0) { // 00bm
                sscanf(line, " START_UTC_TIME = %d : %d : %d", &start_time_h, &start_time_m, &start_time_s); // 00bn
            } else if (strncmp(line, "START_DELAY_MS", 14) == 0) { // 00bo
                int32_t delay_ms = 0; // 00bp
                sscanf(line, " START_DELAY_MS = %d", &delay_ms); // 00bq
                start_delay_packets = delay_ms / 10; // 00br
            } else { // 00bs
                char name[MAX_TIMECODE_NAME]; // 00bt
                int32_t offset; // 00bu
                if (sscanf(line, " %63[^=]= %d", name, &offset) == 2) { // 00bv
                    size_t name_len = strlen(name); // 00bw
                    while (name_len > 0 && name[name_len-1] == ' ') { // 00bx
                        name[name_len-1] = '\0'; // 00by
                        name_len--; // 00bz
                    } // 00c0
                    strncpy(timecodes[timecode_count].name, name, MAX_TIMECODE_NAME - 1); // 00c1
                    timecodes[timecode_count].offset_ms = offset / 10; // 00c2
                    if (timecode_count == 0) first_timecode_offset_packets = offset / 10; // 00c3
                    timecode_count++; // 00c4
                } // 00c5
            } // 00c6
        } // 00c7
        p = nl; // 00c8
        while (p < end && (*p == '\n' || *p == '\r')) p++; // 00c9
    } // 00ca
} // 00cb

void load_timecodes(void) { // 00cc
    if (commands_file) { // 00cd
        load_commands_from_file(commands_file); // 00ce
    } else { // 00cf
        load_commands_from_file("commands.ini"); // 00cg
    } // 00ch
    printf("Ожидание UDP пакета на порту %d\n", LOCAL_CONTROL_PORT); // 00ci
    timecode_count = 0; // 00cj

    if (timecode_count > 0) { // 00ck
        printf("Загружено таймкодов: %d\n", timecode_count); // 00cl
        if (log_file) { // 00cm
            fprintf(log_file, "Загружено таймкодов: %d\n", timecode_count); // 00cn
            fflush(log_file); // 00co
        } // 00cp
    } // 00cq
    if (start_delay_packets >= 0) { // 00cr
        printf("Задержка старта из конфига: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // 00cs
        if (log_file) fprintf(log_file, "Задержка старта из конфига: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // 00ct
    } // 00cu
    if (timecode_count > 0) { // 00cv
        printf("\n=== Полный список таймкодов ===\n"); // 00cw
        if (log_file) fprintf(log_file, "\n=== Полный список таймкодов ===\n"); // 00cx
        for (int i = 0; i < timecode_count; i++) { // 00cy
            int32_t packets = timecodes[i].offset_ms; // 00cz
            printf("  %2d. %s | %d пакетов (%d.%03d сек)\n", i + 1, timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // 00d0
            if (log_file) fprintf(log_file, "  %2d. %s | %d пакетов (%d.%03d сек)\n", i + 1, timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // 00d1
        } // 00d2

        int32_t packets = timecodes[0].offset_ms; // 00d3
        printf("Стартовый таймкод: %s | таймкод: %d пакетов (%d.%03d сек)\n", // 00d4
               timecodes[0].name, packets, packets / 100, abs(packets) % 100 * 10); // 00d5
        fprintf(log_file, "Стартовый таймкод: %s | таймкод: %d пакетов (%d.%03d сек)\n", // 00d6
                timecodes[0].name, packets, packets / 100, abs(packets) % 100 * 10); // 00d7

        int found_commands = 0; // 00d8
        for (int i = 0; i < timecode_count; i++) { // 00d9
            uint8_t byte7 = get_timecode_byte7(timecodes[i].name); // 00da
            if (byte7 != 0) { // 00db
                packets = timecodes[i].offset_ms; // 00dc
                printf("Команда: %s | таймкод: %d пакетов (%d.%03d сек)\n", // 00dd
                       timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // 00de
                fprintf(log_file, "Команда: %s | таймкод: %d пакетов (%d.%03d сек)\n", // 00df
                        timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // 00dg
                found_commands = 1; // 00dh
            } // 00di
        } // 00dj
        if (!found_commands) { // 00dk
            fprintf(log_file, "В файле таймкодов не найдено ни одной команды из контейнера\n"); // 00dl
            printf("В файле таймкодов не найдено ни одной команды из контейнера\n"); // 00dm
        } // 00dn
    } // 00do
    fflush(log_file); // 00dp
} // 00dq

static int has_timecode_commands(void) { // 00dr
    for (int i = 0; i < timecode_count; i++) { // 00ds
        if (timecode_commands_has_cmd(timecodes[i].name)) return 1; // 00dt
    } // 00du
    return 0; // 00dv
} // 00dw

static int timecode_commands_has_cmd(const char* name) { // 00dx
    for (int i = 0; i < timecode_command_count; i++) { // 00dy
        if (strcmp(timecode_commands[i].name, name) == 0) return 1; // 00dz
    } // 00e0
    return 0; // 00e1
} // 00e2

static uint8_t get_timecode_byte7(const char* name) { // 00e3
    for (int i = 0; i < timecode_command_count; i++) { // 00e4
        if (strcmp(timecode_commands[i].name, name) == 0) return timecode_commands[i].byte7; // 00e5
    } // 00e6
    return 0; // 00e7
} // 00e8

static uint8_t calc_active_byte7(void); // 00e9

static void load_commands_from_file(const char* filename) { // 00ea
    FILE* f = fopen(filename, "r"); // 00eb
    if (!f) { // 00ec
        printf("Файл команд не найден: %s, использую встроенный словарь\n", filename); // 00ed
        return; // 00ee
    } // 00ef
    char line[MAX_LINE]; // 00eg
    int count = 0; // 00eh
    while (fgets(line, sizeof(line), f) && count < MAX_TIMECODES) { // 00ei
        size_t len = strlen(line); // 00ej
        if (len > 0 && line[len-1] == '\n') line[len-1] = '\0'; // 00ek
        char name[MAX_TIMECODE_NAME]; // 00el
        int byte7; // 00em
        if (sscanf(line, " %63[^=]= %x", name, &byte7) == 2) { // 00en
            size_t name_len = strlen(name); // 00eo
            while (name_len > 0 && name[name_len-1] == ' ') { // 00ep
                name[name_len-1] = '\0'; // 00eq
                name_len--; // 00er
            } // 00es
            strncpy(timecode_commands[count].name, name, MAX_TIMECODE_NAME - 1); // 00et
            timecode_commands[count].byte7 = (uint8_t)byte7; // 00eu
            count++; // 00ev
        } // 00ew
    } // 00ex
    fclose(f); // 00ey
    timecode_command_count = count; // 00ez
    printf("Загружено команд из файла: %d\n", count); // 00f0
} // 00f1

static void process_timecodes(int32_t elapsed_packets) { // 00f2
    int found = -1; // 00f3
    for (int i = 0; i < timecode_count; i++) { // 00f4
        if (elapsed_packets >= timecodes[i].offset_ms) { // 00f5
            if (i + 1 >= timecode_count || elapsed_packets < timecodes[i + 1].offset_ms) { // 00f6
                found = i; break; // 00f7
            } // 00f8
        } else { // 00f9
            break; // 00fa
        } // 00fb
    } // 00fc
    while (current_timecode_index < found) { // 00fd
        current_timecode_index++; // 00fe
        if (current_timecode_index >= 0) { // 00ff
            char msg[128]; // 00fg
            uint8_t byte7 = get_timecode_byte7(timecodes[current_timecode_index].name); // 00fh
            int has_cmd = (timecode_commands_has_cmd(timecodes[current_timecode_index].name)); // 00fi
            if (has_cmd) { // 00fj
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d packets) | байт7: 0x%02X", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms, byte7); // 00fk
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) { // 00fl
                    active_timecodes[active_timecode_count].name = timecodes[current_timecode_index].name; // 00fm
                    active_timecodes[active_timecode_count].lifetime_packets = (byte7 == 0x00) ? 0x7FFFFFFF : command_duration_packets; // 00fn
                    active_timecodes[active_timecode_count].byte7 = (byte7 == 0x00) ? 0x00 : byte7; // 00fo
                    active_timecode_count++; // 00fp
                    if (debug_mode) { // 00fq
                        printf("[DEBUG] ADD timecode: %s byte7=0x%02X lifetime=%d packets, active_count=%d, new_mask=0x%02X\n", // 00fr
                               timecodes[current_timecode_index].name, (byte7 == 0x00) ? 0x00 : byte7, // 00fs
                               (byte7 == 0x00) ? 0x7FFFFFFF : command_duration_packets, // 00ft
                               active_timecode_count, calc_active_byte7()); // 00fu
                    } // 00fv
                } // 00fw
            } else { // 00fx
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d packets) | команды нет", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms); // 00fy
            } // 00fz
            log_event(msg); // 00g0
            timecode_sending = has_cmd ? 1 : 0; // 00g1
            if (timecodes[current_timecode_index].offset_ms == 0) { // 00g2
                log_event("СТАРТ"); // 00g3
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) { // 00g4
                    active_timecodes[active_timecode_count].name = "START_BIT7"; // 00g5
                    active_timecodes[active_timecode_count].lifetime_packets = 0x7FFFFFFF; // 00g6
                    active_timecodes[active_timecode_count].byte7 = 0x80; // 00g7
                    active_timecode_count++; // 00g8
                } // 00g9
            } // 00ga
            if (byte7 == 0x00 && has_cmd) { // 00gb
                stop_activated = 1; // 00gc
                flight_countdown_mode = 0; // 00gd
                last_idle_print = 0; // 00ge
            } // 00gf
        } // 00gg
    } // 00gh
} // 00gi

static void update_active_timecodes(void) { // 00gj
    int new_count = 0; // 00gk
    for (int i = 0; i < active_timecode_count; i++) { // 00gl
        active_timecodes[i].lifetime_packets--; // 00gm
        if (active_timecodes[i].lifetime_packets > 0) { // 00gn
            active_timecodes[new_count++] = active_timecodes[i]; // 00go
        } else if (debug_mode) { // 00gp
            printf("[DEBUG] EXPIRED timecode: %s, new_mask=0x%02X\n", // 00gq
                   active_timecodes[i].name, calc_active_byte7() & ~active_timecodes[i].byte7); // 00gr
        } // 00gs
    } // 00gt
    active_timecode_count = new_count; // 00gu
} // 00gv

static uint8_t calc_active_byte7(void) { // 00gw
    uint8_t result = 0; // 00gx
    for (int i = 0; i < active_timecode_count; i++) { // 00gy
        result |= active_timecodes[i].byte7; // 00gz
    } // 00h0
    uint8_t stop_mask = 0; // 00h1
    for (int i = 0; i < active_timecode_count; i++) { // 00h2
        if (active_timecodes[i].byte7 == 0x00) stop_mask = 0x80; // 00h3
    } // 00h4
    result &= ~stop_mask; // 00h5
    return result; // 00h6
} // 00h7

int main(int argc, char* argv[]) { // 00h8
    int i; // 00h9

    printf("yav_client v%s\n", BCVM_VERSION); // 00ha

    #ifdef STRAIGHT_DIAG // 00hb
        struct sockaddr_in kasu_diag_addr; // 00hc
        memset(&kasu_diag_addr, 0, sizeof(kasu_diag_addr)); // 00hd
        kasu_diag_addr.sin_family = AF_INET; // 00he
        kasu_diag_addr.sin_port = htons(KASU_DIAG_PORT); // 00hf
        inet_pton(AF_INET, KASU_DIAG_IP, &kasu_diag_addr.sin_addr); // 00hg
    #endif // 00hh

    program_start_packet = 0; // 00hi
    journal_start_packet = 0; // 00hj
    load_time_offset(); // 00hk
    log_file = fopen("log.txt", "w"); // 00hl
    if (!log_file) { // 00hm
        fprintf(stderr, "Cannot open log.txt for writing\n"); // 00hn
        return 1; // 00ho
    } // 00hp
    setvbuf(log_file, NULL, _IONBF, 0); // 00hq

    for (i = 1; i < argc; i++) { // 00hr
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) { // 00hs
            printf("yav_client v%s\n\n", BCVM_VERSION); // 00ht
            printf("Использование: yav_client [опции]\n\n"); // 00hu
            printf("Опции:\n"); // 00hv
            printf("  -h, --help           Показать эту справку\n"); // 00hw
            printf("  -l, --log-console    Дублировать логи в консоль\n"); // 00hx
            printf("  -n, --no-log         Отключить логирование пакетов\n"); // 00hy
            printf("  -d, --debug          Включить отладочный вывод\n"); // 00hz
            printf("  -df, --debug-full    Расширенный отладочный вывод (каждые 4 пакета)\n"); // 00i0
            printf("  -na, --no-accumulate Не суммировать маски светодиодов\n"); // 00i1
            printf("  -st, --save-timecodes [файл]  Сохранить журнал пакетов в файл (по умолчанию log.txt)\n"); // 00i2
            printf("  -f <Гц>              Частота отправки пакетов (0 = по триггеру)\n"); // 00i3
            printf("  -p <пакетов>          Длительность горения светодиодов в пакетах\n"); // 00i4
            printf("  -c <октет>           Последний октет IP для команд (192.168.17.X)\n"); // 00i5
            printf("  -i                   Немедленный старт по команде\n"); // 00i6
            printf("  -s                   Включить отправку при старте\n"); // 00i7
            printf("  -cc <файл>           Файл словаря команд (timecode=byte7)\n"); // 00i8
            printf("  -k, --skip <N>       Обрабатывать каждый N-й пакет от 240 хоста (по умолчанию 1)\n"); // 00i9
            printf("  -r, --repeat <N>     Отправлять ответный пакет N раз подряд (по умолчанию 1)\n"); // 00ia
            printf("  -b, --byte <N>       Номер байта для команд (по умолчанию %d)\n", COMMAND_BYTE_INDEX_DEFAULT); // 00ib
            printf("  -t, --time <ЧЧ:ММ:СС> Задать текущее время и сохранить смещение\n"); // 00ic
            printf("  -cd, --char-dev      Обмен с ЯЛС/ЯНП через символьное устройство /dev/yav\n"); // 00ic1
            fclose(log_file); // 00id
            return 0; // 00ie
        } // 00if
    } // 00ig
    for (i = 1; i < argc; i++) { // 00ih
        if (strcmp(argv[i], "--log-console") == 0 || strcmp(argv[i], "-l") == 0) { // 00ii
            log_to_console = 1; // 00ij
        } else if (strcmp(argv[i], "--no-log") == 0 || strcmp(argv[i], "-n") == 0) { // 00ik
            no_log = 1; // 00il
        } else if (strcmp(argv[i], "-f") == 0 && (i + 1) < argc) { // 00im
            int freq_hz = 0; // 00in
            sscanf(argv[++i], "%d", &freq_hz); // 00io
            if (freq_hz > 0) { // 00ip
                freq_interval_us = 1000000 / freq_hz; // 00iq
            } // 00ir
        } else if (strcmp(argv[i], "-p") == 0 && (i + 1) < argc) { // 00is
            int dur_packets = 0; // 00it
            sscanf(argv[++i], "%d", &dur_packets); // 00iu
            if (dur_packets > 0) { // 00iv
                command_duration_packets = dur_packets; // 00iw
            } // 00ix
        } else if (strcmp(argv[i], "-c") == 0 && (i + 1) < argc) { // 00iy
            char ip_str[16]; // 00iz
            int last_octet; // 00j0
            sscanf(argv[++i], "%15s", ip_str); // 00j1
            if (sscanf(ip_str, "%d", &last_octet) == 1 && last_octet >= 0 && last_octet <= 255) { // 00j2
                char full_ip[16]; // 00j3
                snprintf(full_ip, sizeof(full_ip), "192.168.17.%d", last_octet); // 00j4
                inet_pton(AF_INET, full_ip, &allowed_control_ip); // 00j5
            } // 00j6
        } else if (strcmp(argv[i], "-i") == 0) { // 00j7
            immediate_start = 1; // 00j8
        } else if (strcmp(argv[i], "-s") == 0) { // 00j9
            send_enabled = 1; // 00ja
            timecode_active = 1; // 00jb
            timecode_start_packet = packet_counter; // 00jc
            timecode_elapsed_packets = first_timecode_offset_packets; // 00jd
            current_timecode_index = -1; // 00je
            active_timecode_count = 0; // 00jf
        } else if (strcmp(argv[i], "--debug") == 0 || strcmp(argv[i], "-d") == 0) { // 00jg
            debug_mode = 1; // 00jh
        } else if (strcmp(argv[i], "--debug-full") == 0 || strcmp(argv[i], "-df") == 0) { // 00ji
            debug_mode = 1; // 00jj
            debug_full = 1; // 00jk
        } else if (strcmp(argv[i], "--no-accumulate") == 0 || strcmp(argv[i], "-na") == 0) { // 00jl
            no_accumulate = 1; // 00jm
        } else if (strcmp(argv[i], "--save-timecodes") == 0 || strcmp(argv[i], "-st") == 0) { // 00jn
            save_timecodes_enabled = 1; // 00jo
            if ((i + 1) < argc && argv[i + 1][0] != '-') { // 00jp
                save_timecodes_file = argv[++i]; // 00jq
            } else { // 00jr
                save_timecodes_file = "log.txt"; // 00js
            } // 00jt
        } else if (strcmp(argv[i], "-cc") == 0 && (i + 1) < argc) { // 00ju
            commands_file = argv[++i]; // 00jv
        } else if ((strcmp(argv[i], "-k") == 0 || strcmp(argv[i], "--skip") == 0) && (i + 1) < argc) { // 00jw
            int val = 1; // 00jx
            sscanf(argv[++i], "%d", &val); // 00jy
            if (val < 1) val = 1; // 00jz
            trigger_skip_count = val; // 00k0
        } else if ((strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--repeat") == 0) && (i + 1) < argc) { // 00k1
            int val = 1; // 00k2
            sscanf(argv[++i], "%d", &val); // 00k3
            if (val < 1) val = 1; // 00k4
            send_repeat_count = val; // 00k5
        } else if (strcmp(argv[i], "--char-dev") == 0 || strcmp(argv[i], "-cd") == 0) { // 00k5a
            use_char_dev = 1;                                                          // 00k5b
        } else if ((strcmp(argv[i], "-b") == 0 || strcmp(argv[i], "--byte") == 0) && (i + 1) < argc) { // 00k6
            int val = COMMAND_BYTE_INDEX_DEFAULT; // 00k7
            sscanf(argv[++i], "%d", &val); // 00k8
            if (val >= 0 && val < PAYLOAD_SIZE) { // 00k9
                command_byte_index = val; // 00ka
            } // 00kb
        } else if ((strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--time") == 0) && (i + 1) < argc) { // 00kc
            int h = 0, m = 0, s = 0; // 00kd
            if (sscanf(argv[++i], "%d:%d:%d", &h, &m, &s) == 3 && h >= 0 && h < 24 && m >= 0 && m < 60 && s >= 0 && s < 60) { // 00ke
                pending_target_sec = h * 3600 + m * 60 + s; // 00kf
                time_offset_sec = 0; // 00kg
                printf("Целевое время %02d:%02d:%02d, ожидание первого пакета для привязки\n", h, m, s); // 00kh
            } // 00ki
        } // 00kj
    } // 00kk

    load_timecodes(); // 00kl
    if (timecode_count > 0) { // 00km
        if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) { // 00kn
            int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s; // 00ko
            int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation; // 00kp
            int32_t current_sec = (int32_t)(abs_sec % 86400); // 00kq
            int32_t diff_sec = target_sec - current_sec; // 00kr
            if (diff_sec < 0) diff_sec += 86400; // 00ks
            schedule_packet = packet_counter + diff_sec * 100; // 00kt
            schedule_delay_packets = diff_sec * 100; // 00ku
            first_timecode_packet = schedule_packet + first_timecode_offset_packets; // 00kv
            scheduled_start = 1; // 00kw
            countdown_mode = 1; // 00kx
            last_countdown_print = 0; // 00ky
            send_enabled = 0; // 00kz
            timecode_active = 0; // 00l0
            char tbuf[16]; // 00l1
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 00l2
            printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n", // 00l3
                   tbuf, start_time_h, start_time_m, start_time_s, diff_sec, // 00l4
                   (first_timecode_packet - packet_counter + 99) / 100); // 00l5
        } else if (start_delay_packets >= 0) { // 00l6
            schedule_packet = packet_counter + start_delay_packets; // 00l7
            schedule_delay_packets = start_delay_packets; // 00l8
            first_timecode_packet = schedule_packet + first_timecode_offset_packets; // 00l9
            scheduled_start = 1; // 00la
            countdown_mode = 1; // 00lb
            last_countdown_print = 0; // 00lc
            send_enabled = 0; // 00ld
            timecode_active = 0; // 00le
            char tbuf[16]; // 00lf
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 00lg
            printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n", // 00lh
                   tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100); // 00li
        } else { // 00lj
            schedule_packet = packet_counter + 1000; // 00lk
            schedule_delay_packets = 1000; // 00ll
            first_timecode_packet = schedule_packet + first_timecode_offset_packets; // 00lm
            scheduled_start = 1; // 00ln
            countdown_mode = 1; // 00lo
            last_countdown_print = 0; // 00lp
            send_enabled = 0; // 00lq
            timecode_active = 0; // 00lr
            char tbuf[16]; // 00ls
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 00lt
            printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n", // 00lu
                   tbuf, (int64_t)10, (first_timecode_packet - packet_counter + 99) / 100); // 00lv
        } // 00lw
    } // 00lx

    if (!use_char_dev) { // UDP-сокеты не нужны в режиме СУ | 00lx0
        recv_sock = socket(AF_INET, SOCK_DGRAM, 0); // 00ly
        if (recv_sock < 0) { // 00lz
            fprintf(stderr, "recv socket() failed\n"); // 00m0
            return 1; // 00m1
        } // 00m2

        int rcvbuf = 1024 * 1024; // 00m3
        setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)); // 00m4

        struct sockaddr_in trigger_addr; // 00m5
        memset(&trigger_addr, 0, sizeof(trigger_addr)); // 00m6
        trigger_addr.sin_family = AF_INET; // 00m7
        trigger_addr.sin_port = htons(LOCAL_TRIGGER_PORT); // 00m8
        trigger_addr.sin_addr.s_addr = INADDR_ANY; // 00m9

        if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) { // 00ma
            fprintf(stderr, "bind() failed on port %d\n", LOCAL_TRIGGER_PORT); // 00mb
            close(recv_sock); // 00mc
            return 1; // 00md
        } // 00me

        send_sock = socket(AF_INET, SOCK_DGRAM, 0); // 00mf
        if (send_sock < 0) { // 00mg
            fprintf(stderr, "send socket() failed\n"); // 00mh
            close(recv_sock); // 00mi
            return 1; // 00mj
        } // 00mk

        setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)); // 00ml

        struct sockaddr_in target_addr; // 00mm
        memset(&target_addr, 0, sizeof(target_addr)); // 00mn
        target_addr.sin_family = AF_INET; // 00mo
        target_addr.sin_port = htons(LOCAL_TARGET_PORT); // 00mp
        target_addr.sin_addr.s_addr = INADDR_ANY; // 00mq

        if (bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) { // 00mr
            fprintf(stderr, "bind() failed on port %d\n", LOCAL_TARGET_PORT); // 00ms
            close(recv_sock); // 00mt
            close(send_sock); // 00mu
            return 1; // 00mv
        } // 00mw

        memset(&target_remote_addr, 0, sizeof(target_remote_addr)); // 00mx
        target_remote_addr.sin_family = AF_INET; // 00my
        target_remote_addr.sin_port = htons(REMOTE_TARGET_PORT); // 00mz
        inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr); // 00n0
    } // 00n0a — конец if (!use_char_dev)

    signal(SIGINT, signal_handler); // 00n1
    signal(SIGTERM, signal_handler); // 00n2

    int control_sock = -1; // 00n3
    { // 00n4
        control_sock = socket(AF_INET, SOCK_DGRAM, 0); // 00n5
        if (control_sock < 0) { // 00n6
            fprintf(stderr, "control socket() failed\n"); // 00n7
            close(recv_sock); // 00n8
            close(send_sock); // 00n9
            return 1; // 00na
        } // 00nb
        struct sockaddr_in control_addr; // 00nc
        memset(&control_addr, 0, sizeof(control_addr)); // 00nd
        control_addr.sin_family = AF_INET; // 00ne
        control_addr.sin_port = htons(LOCAL_CONTROL_PORT); // 00nf
        control_addr.sin_addr.s_addr = INADDR_ANY; // 00ng
        if (bind(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) { // 00nh
            fprintf(stderr, "bind() failed on port %d\n", LOCAL_CONTROL_PORT); // 00ni
            close(recv_sock); // 00nj
            close(send_sock); // 00nk
            close(control_sock); // 00nl
            return 1; // 00nm
        } // 00nn
    } // 00no

    tftp_sock = socket(AF_INET, SOCK_DGRAM, 0); // 00np
    if (tftp_sock >= 0) { // 00nq
        int opt_tftp = 1; // 00nr
        setsockopt(tftp_sock, SOL_SOCKET, SO_REUSEADDR, &opt_tftp, sizeof(opt_tftp)); // 00ns
        struct sockaddr_in tftp_addr; // 00nt
        memset(&tftp_addr, 0, sizeof(tftp_addr)); // 00nu
        tftp_addr.sin_family = AF_INET; // 00nv
        tftp_addr.sin_port = htons(TFTP_PORT); // 00nw
        tftp_addr.sin_addr.s_addr = INADDR_ANY; // 00nx
        if (bind(tftp_sock, (struct sockaddr*)&tftp_addr, sizeof(tftp_addr)) < 0) { // 00ny
            fprintf(stderr, "TFTP bind() failed on port %d\n", TFTP_PORT); // 00nz
            close(tftp_sock); // 00o0
            tftp_sock = -1; // 00o1
        } else { // 00o2
            struct timeval tv_tftp = {2, 0}; // 00o3
            setsockopt(tftp_sock, SOL_SOCKET, SO_RCVTIMEO, &tv_tftp, sizeof(tv_tftp)); // 00o4
            printf("TFTP сервер запущен на порту %d\n", TFTP_PORT); // 00o5
            fprintf(log_file, "TFTP сервер запущен на порту %d\n", TFTP_PORT); // 00o6
            fflush(log_file); // 00o7
        } // 00o8
    } else { // 00o9
        fprintf(stderr, "TFTP socket() failed\n"); // 00oa
    } // 00ob

    // ---- Сокет для приёма команд КАСУ ---- // 00oc
    // Диагностика на КАСУ теперь идёт через send_sock на адрес ЯЛС (см. ниже, // 00od
    // общение с КАСУ не напрямую — ЯЛС ретранслирует), отдельный сокет не нужен. // 00oe
    #ifdef STRAIGHT_DIAG // 00of
        kasu_cmd_sock = socket(AF_INET, SOCK_DGRAM, 0); // 00og
        if (kasu_cmd_sock < 0) { // 00oh
            fprintf(stderr, "kasu cmd socket() failed\n"); // 00oi
            } else { // 00oj
                struct sockaddr_in cmd_addr = { // 00ok
                    .sin_family = AF_INET, // 00ol
                    .sin_port = htons(15001), // 00om
                    .sin_addr.s_addr = INADDR_ANY // 00on
                }; // 00oo
            if (bind(kasu_cmd_sock, (struct sockaddr*)&cmd_addr, sizeof(cmd_addr)) < 0) { // 00op
                fprintf(stderr, "kasu cmd bind() failed\n"); // 00oq
                close(kasu_cmd_sock); // 00or
                kasu_cmd_sock = -1; // 00os
            }   // 00ot
        } // 00ou
    #endif // 00ov
    // -------------------------------------------- // 00ow

    uint8_t buffer[BUFFER_SIZE]; // 00ox
    struct sockaddr_in from_addr; // 00oy
    socklen_t from_len = sizeof(from_addr); // 00oz

    int nfds = 3 + (tftp_sock >= 0 ? 1 : 0); // 00p0
    struct pollfd fds[4]; // 00p1
    fds[0].fd = use_char_dev ? -1 : recv_sock; // в режиме СУ не poll-им recv_sock | 00p2
    fds[0].events = POLLIN; // 00p3
    fds[1].fd = use_char_dev ? -1 : send_sock; // в режиме СУ не poll-им send_sock | 00p4
    fds[1].events = POLLIN; // 00p5
    fds[2].fd = control_sock; // 00p6
    fds[2].events = POLLIN; // 00p7
    if (tftp_sock >= 0) { // 00p8
        int tftp_idx = 3; // 00p9
        fds[tftp_idx].fd = tftp_sock; // 00pa
        fds[tftp_idx].events = POLLIN; // 00pb
    } // 00pc

    fprintf(log_file, "Triggers: %s:%d -> :%d, Targets: :%d -> %s:%d, Commands: any -> :%d\n", // 00pd
            TRIGGER_IP, REMOTE_TRIGGER_PORT, LOCAL_TRIGGER_PORT, // 00pe
            LOCAL_TARGET_PORT, TARGET_IP, REMOTE_TARGET_PORT, // 00pf
            LOCAL_CONTROL_PORT); // 00pg
    if (log_to_console) { // 00ph
        printf("Triggers: %s:%d -> :%d, Targets: :%d -> %s:%d, Commands: any -> :%d\n", // 00pi
               TRIGGER_IP, REMOTE_TRIGGER_PORT, LOCAL_TRIGGER_PORT, // 00pj
               LOCAL_TARGET_PORT, TARGET_IP, REMOTE_TARGET_PORT, // 00pk
               LOCAL_CONTROL_PORT); // 00pl
    } // 00pm

    // ---- Открытие символьного устройства при use_char_dev ---- // 00pn0
    if (use_char_dev) { // 00pn1
        char_dev_fd = open(CHAR_DEV_PATH, O_RDWR | O_NONBLOCK); // неблокирующее открытие СУ | 00pn2
        if (char_dev_fd < 0) { // 00pn3
            fprintf(stderr, "Cannot open %s: %s\n", CHAR_DEV_PATH, strerror(errno)); // 00pn4
            close(recv_sock); close(send_sock); close(control_sock); // 00pn5
            if (tftp_sock >= 0) close(tftp_sock); // 00pn6
            fclose(log_file); // 00pn7
            return 1; // 00pn8
        } // 00pn9
        printf("Символьное устройство %s открыто (fd=%d)\n", CHAR_DEV_PATH, char_dev_fd); // 00pna
    } // 00pnb

    uint32_t trigger_counter = 0; // 00pn
    YlsRequestPacket last_response_pkt; // 00po
    int has_last_pkt = 0; // 00pp

    while (running) { // 00pq
        if (scheduled_start && packet_counter >= first_timecode_packet) { // 00pr
            send_enabled = 1; // 00ps
            scheduled_start = 0; // 00pt
            countdown_mode = 0; // 00pu
            flight_countdown_mode = 1; // 00pv
            last_countdown_print = 0; // 00pw
            pattern_phase = 0; // 00px
            pattern_packet_count = 0; // 00py
            timecode_active = 1; // 00pz
            timecode_start_packet = packet_counter; // 00q0
            timecode_elapsed_packets = first_timecode_offset_packets; // 00q1
            current_timecode_index = -1; // 00q2
            msb_set = 0; // 00q3
            active_timecode_count = 0; // 00q4
        } // 00q5

        if (!send_enabled && !scheduled_start && !countdown_mode && (packet_counter - last_idle_print) >= 100) { // 00q6
            char tbuf[16]; // 00q7
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 00q8
            printf("[%s] Ожидание команды\n", tbuf); // 00q9
            last_idle_print = packet_counter; // 00qa
        } // 00qb

        if (stop_activated && (packet_counter - last_idle_print) >= 100) { // 00qc
            char tbuf[16]; // 00qd
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 00qe
            printf("[%s] Ожидание команды\n", tbuf); // 00qf
            last_idle_print = packet_counter; // 00qg
        } // 00qh

        if (countdown_mode && (packet_counter - last_countdown_print) >= 100) { // 00qi
            print_countdown(); // 00qj
            last_countdown_print = packet_counter; // 00qk
        } // 00ql

        int ret = poll(fds, nfds, 10); // 00qm
        if (ret < 0) continue; // 00qn


        // ---- ОБРАБОТКА ТРИГГЕРА (ЯНП) ---- // 00qo
        // В режиме UDP приём через poll, в режиме СУ — каждый такт через ioctl | 00qo0
        if (use_char_dev || (fds[0].revents & POLLIN)) { // 00qp
            int recvd = recv_from_240(buffer, sizeof(buffer)); // приём через обёртку | 00qq0
            if (recvd <= 0) goto skip_trigger; // нет данных — пропускаем | 00qs

            if (!use_char_dev) { // проверка IP только для UDP | 00qt0
                char from_ip[INET_ADDRSTRLEN]; // 00qt
                inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip)); // 00qu
                if (strcmp(from_ip, TRIGGER_IP) != 0) goto skip_trigger; // 00qv
            } // 00qv0

            if (recvd >= 100) { // 00qw (в СУ recv_from_240 всегда возвращает 100 при успехе)
                trigger_skip_counter++; // 00qx
                if (trigger_skip_counter < (uint32_t)trigger_skip_count) continue; // 00qy
                trigger_skip_counter = 0; // 00qz
                packet_counter++; // 00r0
                if (!timecode_active) { // 00r1
                    // Самотест не завершён (граница — первый таймкод циклограммы). // 00r2
                    // По умолчанию бит не поднят (см. static uint8_t flags выше) — этот // 00r3
                    // сброс нужен на случай повторного входа в самотест (например, // 00r4
                    // загрузили новую циклограмму после предыдущего боевого цикла). // 00r5
                    flags &= ~KASU_FLAG_SELFTEST_OK; // 00r6
                    if (packet_counter - last_test_packet >= TEST_INTERVAL_PACKETS) { // 00r7
                        last_test_packet = packet_counter; // 00r8
                        // Чередуем тесты: 1 -> 2 -> 1 -> 2 // 00r9
                        current_test_state = (current_test_state % 2) + 1; // 00ra
                        log_event(current_test_state == 1 ? "САМОТЕСТ: Запуск Теста 1 (Процессор 1)" : "САМОТЕСТ: Запуск Теста 2 (Процессор 2)"); // 00rb
                    } // 00rc
                } else { // 00rd
                    // Таймкоды активны — самотест завершён, БЦВМ в боевом режиме. // 00re
                    // Сбрасываем состояние тестов и сообщаем КАСУ о завершении самотеста. // 00rf
                    if (current_test_state != 0) { // 00rg
                        current_test_state = 0; // 00rh
                        flags |= KASU_FLAG_SELFTEST_OK; // 00ri
                        log_event("САМОТЕСТ ЗАВЕРШЁН: переход в боевой режим"); // 00rj
                    } else { // 00rk
                        flags |= KASU_FLAG_SELFTEST_OK; // 00rl
                    } // 00rm
                } // 00rn
                log_packet_received(); // 00ro

                // Сохраняем данные ЯНП // 00rp
                ynp_len = 100; // 00rq
                memcpy(ynp_buffer, buffer, 100); // 00rr
                ynp_last_seen_packet = packet_counter; // 00rs
                ynp_ever_seen = 1; // 00rt

                // Извлекаем такт // 00ru
                uint32_t trigger_tact = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) | ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24); // 00rv
                bcvm_tick = trigger_tact; // 00rw
                current_trigger_tact = trigger_tact; // 00rx
                // обновление времени и компенсации (код пропущен для краткости) // 00ry
                if (prev_trigger_tact > 0 && trigger_tact < prev_trigger_tact && (prev_trigger_tact - trigger_tact) > UINT32_MAX / 2) { // 00rz
                    overflow_compensation += (int32_t)((uint64_t)UINT32_MAX / 100) + 1; // 00s0
                    printf("Обнаружено переполнение счётчика пакетов, компенсация: +%d сек\n", // 00s1
                           (int32_t)((uint64_t)UINT32_MAX / 100) + 1); // 00s2
                } // 00s3
                prev_trigger_tact = trigger_tact; // 00s4

                if (pending_target_sec >= 0) { // 00s5
                    int64_t abs_sec = (int64_t)(trigger_tact / 100) + overflow_compensation; // 00s6
                    time_offset_sec = (int32_t)(pending_target_sec - (abs_sec % 86400)); // 00s7
                    pending_target_sec = -1; // 00s8
                    save_time_offset(); // 00s9
                    printf("Привязка времени установлена: пакет %u, смещение: %d сек\n", // 00sa
                           trigger_tact, time_offset_sec); // 00sb
                } // 00sc
                trigger_counter++; // 00sd

                // Обработка таймкодов (старая логика) // 00se
                update_active_timecodes(); // 00sf
                if (timecode_active) { // 00sg
                    int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet); // 00sh
                    process_timecodes(elapsed); // 00si
                } // 00sj

                // ---- ОТПРАВКА 80-БАЙТОВОГО ЗАПРОСА НА ЯЛС ---- // 00sk
                // Разрешаем отправку, если либо включен боевой режим (send_enabled), // 00sl
                // либо циклограмма еще не стартовала (!timecode_active).  // 00sm
                // Это нужно, чтобы БЦВМ могла фоново опрашивать ЯЛС и гонять самотесты  // 00sn
                // до начала полета, даже если файл команд еще не загружен. // 00so
                if (send_enabled || !timecode_active) { // 00sp
                    if (timecode_active && timecode_elapsed_packets >= 0) { // 00sq
                        msb_set = 1; // 00sr
                    } // 00ss

                    YlsRequestPacket req; // 00st
                    yls_init_request(&req); // 00su
                    if (!timecode_active && current_test_state > 0) { // 00sv
                        // РЕЖИМ ТЕСТИРОВАНИЯ // 00sw
                        req.data.command = (current_test_state == 1) ? YV_COMMAND_TEST1 : YV_COMMAND_TEST2; // 00sx
                        // Для тестов ставим маски, как было в старом send_selftest_pyro_check // 00sy
                        req.data.yps_mask_BKHO_A = 0xFF; // 00sz
                        for (int i = 0; i < 12; i++) req.data.yps_mask[i] = 0xFF; // 00t0
                            } else { // 00t1
                                // ОБЫЧНЫЙ РЕЖИМ (или ожидание) // 00t2
                                req.data.command = YV_COMMAND_;  // 00t3
    
                                uint8_t active_mask = calc_active_byte7(); // 00t4
    
                                // === БЛОКИРОВКА НЕОБРАТИМЫХ ОПЕРАЦИЙ (Safety Interlock) === // 00t5
                                // Если БЦВМ хочет отправить не нулевую маску (необратимая операция), // 00t6
                                // мы обязаны проверить, дала ли КАСУ разрешение. FUSE_ARMED=1 значит // 00t7
                                // «предохранитель ВЗВЕДЁН, необратимые ЗАПРЕЩЕНЫ» (см. определение флага // 00t8
                                // и обработку команды КАСУ ниже: desired_fuse=1/«СНЯТЬ» -> flags &= ~FUSE_ARMED). // 00t9
                                // Разрешение на выстрел — это СНЯТЫЙ бит, а не поставленный. // 00ta
                                if (active_mask != 0) { // 00tb
                                    if (!(flags & KASU_FLAG_FUSE_ARMED)) { // 00tc
                                        // Предохранитель снят — КАСУ разрешила. Отправляем маску. // 00td
                                        // И СРАЗУ ЖЕ ставим флаг "Точка невозврата", чтобы КАСУ не смогла это отменить // 00te
                                        flags |= KASU_FLAG_IRREVERSIBLE; // 00tf
                                } else { // 00tg
                                        // Предохранитель взведён — необратимые запрещены. БЦВМ умная, она не будет стрелять. // 00th
                                        active_mask = 0; // Принудительно гасим маску | da5g // 00ti
                                        // Логируем раз в секунду (100 пакетов), чтобы не спамить консоль // 00tj
                                        if ((packet_counter % 100) == 0) { // 00tk
                                            log_event("БЛОКИРОВКА: Боевая маска подавлена (предохранитель взведён, ждём СНЯТЬ от КАСУ)"); // 00tl
                                        } // 00tm
                                    } // 00tn
                                } // 00to
    
                                req.data.yps_mask_BKHO_A = active_mask; // 00tp
    
                                // Здесь же можно копировать углы и другие маски, если они появятся // 00tq
                                // memcpy(req.data.yps_mask, global_masks, 12); // 00tr
                            } // 00ts
                    // Сохраняем для возможной повторной отправки по частоте // 00tt
                    last_response_pkt = req; // 00tu
                    has_last_pkt = 1; // 00tv

                    if (debug_full) { // 00tw
                        int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet); // 00tx
                        printf("[DEBUG-FULL] SEND mask=0x%02X command=0x%02X at packet %u elapsed=%d packets\n", // 00ty
                               req.data.yps_mask_BKHO_A, req.data.command, packet_counter, elapsed); // 00tz
                    } // 00u0

                    // Отправка при нулевой частоте (по триггеру) // 00u1
                    if (freq_interval_us == 0) { // 00u2
                        for (int r = 0; r < send_repeat_count; r++) { // 00u3
                            if (send_to_230(&req) == 0) sent_to_230++; // отправка через обёртку | 00u4u5
                            log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&req); // 00u7
                            if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&req); // 00u8
                        } // 00u9
                        has_last_pkt = 0; // сбросим, чтобы не дублировать при частоте | da5g // 00ua
                    } // 00ub
                } // 00uc
            } // 00ud
        } // 00ue
        skip_trigger: ; // метка для пропуска такта при отсутствии данных | 00ue0

        // ---- ОТПРАВКА ПО ЧАСТОТЕ (если задана) ---- // 00uf
        if (send_enabled && freq_interval_us > 0 && has_last_pkt) { // 00ug
            for (int r = 0; r < send_repeat_count; r++) { // 00uh
                if (send_to_230(&last_response_pkt) == 0) sent_to_230++; // отправка через обёртку | 00uiuj
                log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt); // 00ul
                if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt); // 00um
            } // 00un
            has_last_pkt = 0; // 00uo
        } // 00up

        // ---- ОТВЕТ ОТ ЯЛС ---- // 00uq
        int yls_fresh_this_tact = 0; // 00ur
        // В режиме UDP приём через poll (fds[1].revents), в режиме СУ — каждый такт через ioctl // 00ur0
        if (use_char_dev || (fds[1].revents & POLLIN)) { // 00ur1
            int recvd = recv_from_230(yls_buffer, sizeof(yls_buffer)); // приём через обёртку | 00ur2
            if (recvd > 0) { // 00uv — внешний if
                if (!use_char_dev) { // проверка IP только для UDP | 00ur3
                    char from_ip[INET_ADDRSTRLEN]; // 00uw
                    inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip)); // 00ux
                    if (strcmp(from_ip, TARGET_IP) != 0) recvd = -1; // отбросить если не от 230 | 00ur4
                } // 00ur5
                if (recvd > 0) { // если пакет валиден (внутренний if) | 00ur6
                    received_from_230++; // 00uz
                    int is_kasu_cmd = 0; // 00v0
        #ifdef ROUTE_DIAG // 00v1
                    // Проверяем, не командный ли это кадр (только UDP) // 00v2
                    if (!use_char_dev && recvd >= KASU_CMD_V3_FRAME_LEN) { // 00v3
                        uint16_t magic = ((uint16_t)yls_buffer[0] << 8) | yls_buffer[1]; // 00v4
                        uint16_t version = ((uint16_t)yls_buffer[2] << 8) | yls_buffer[3]; // 00v5
                        if (magic == KASU_CMD_MAGIC && version == KASU_CMD_VERSION_AUTH) { // 00v6
                            uint8_t cmd_seq, desired_fuse; // 00v7
                            int res = kasu_process_cmd_frame(yls_buffer, recvd, &last_op_seq, // 00v8
                                                     &cmd_seq, &desired_fuse); // 00v9
                            if (res == 1) { // 00va
                                if (desired_fuse == 0) { // 00vb
                                    flags |= KASU_FLAG_FUSE_ARMED; // 00vc
                                    log_event("КАСУ (через ЯЛС): ВЗВЕСТИ"); // 00vd
                                } else { // 00ve
                                    if (!(flags & KASU_FLAG_AUTO_ABORT) && !(flags & KASU_FLAG_IRREVERSIBLE)) { // 00vf
                                        flags &= ~KASU_FLAG_FUSE_ARMED; // 00vg
                                        log_event("КАСУ (через ЯЛС): СНЯТЬ (разрешено)"); // 00vh
                                    } else { // 00vi
                                        log_event("КАСУ (через ЯЛС): СНЯТЬ ОТКЛОНЕНО"); // 00vj
                                    } // 00vk
                                } // 00vl
                                last_cmd_seq_echo = cmd_seq; // 00vm
                            } else if (res == -1) { // 00vn
                                log_event("Ошибка команды от КАСУ (через ЯЛС)"); // 00vo
                            } // 00vp
                            is_kasu_cmd = 1; // это команда – не сохраняем как данные ЯЛС | da5g // 00vq
                        } // 00vr
                    } // 00vs
        #endif // 00vt
                    // Если это не команда (или STRAIGHT_DIAG) – сохраняем как данные ЯЛС // 00vu
                    if (!is_kasu_cmd) { // 00vv
                        yls_len = recvd; // 00vw
                        yls_last_seen_packet = packet_counter; // 00vx
                        yls_ever_seen = 1; // 00vy
                        yls_fresh_this_tact = 1; // 00vz
                        if (recvd >= 4) { // 00w0
                            log_bytes(log_file, recvd, yls_buffer); // 00w1
                            if (log_to_console) log_bytes(stdout, recvd, yls_buffer); // 00w2
                        } // 00w3
                    } // 00w4
                } // 00w5 — конец if (recvd > 0) внутреннего
            } // 00w6 — конец if (recvd > 0) внешнего
        } // 00w7 — конец if (use_char_dev || POLLIN)

        // ---- ПРИЁМ КОМАНД ОТ КАСУ ---- // 00w8
    #ifdef STRAIGHT_DIAG // 00w9
        if (kasu_cmd_sock >= 0) { // 00wa
            struct pollfd pfd_cmd; // 00wb
            pfd_cmd.fd = kasu_cmd_sock; // 00wc
            pfd_cmd.events = POLLIN; // 00wd
            int ret_cmd = poll(&pfd_cmd, 1, 0); // 00we
            if (ret_cmd > 0 && (pfd_cmd.revents & POLLIN)) { // 00wf
                uint8_t cmd_buf[64]; // 00wg
                struct sockaddr_in from; // 00wh
                socklen_t from_len = sizeof(from); // 00wi
                ssize_t n = recvfrom(kasu_cmd_sock, cmd_buf, sizeof(cmd_buf), 0, // 00wj
                                     (struct sockaddr*)&from, &from_len); // 00wk
                if (n > 0) { // 00wl
                    uint8_t cmd_seq, desired_fuse; // 00wm
                    int res = kasu_process_cmd_frame(cmd_buf, n, &last_op_seq, // 00wn
                                                     &cmd_seq, &desired_fuse); // 00wo
                    if (res == 1) { // 00wp
                        if (desired_fuse == 0) { // 00wq
                            flags |= KASU_FLAG_FUSE_ARMED; // 00wr
                            log_event("КАСУ: ВЗВЕСТИ"); // 00ws
                        } else { // 00wt
                            if (!(flags & KASU_FLAG_AUTO_ABORT) && !(flags & KASU_FLAG_IRREVERSIBLE)) { // 00wu
                                flags &= ~KASU_FLAG_FUSE_ARMED; // 00wv
                                log_event("КАСУ: СНЯТЬ (разрешено)"); // 00ww
                            } else { // 00wx
                                log_event("КАСУ: СНЯТЬ ОТКЛОНЕНО (AUTO_ABORT или IRREVERSIBLE)"); // 00wy
                            } // 00wz
                        } // 00x0
                        last_cmd_seq_echo = cmd_seq; // 00x1
                    } else if (res == -1) { // 00x2
                        log_event("Ошибка команды от КАСУ"); // 00x3
                    } // 00x4
                } // 00x5
            } // 00x6
        } // 00x7
    #endif // 00x8
        // ---- ДИАГНОСТИКА НА КАСУ, В ТОМ ЖЕ ТАКТЕ, ЧТО И ОТВЕТ ЯЛС ---- // 00x9
        // Правка: общение с КАСУ не напрямую — адресат тот же, что у 80-байтного // 00xa
        // запроса (ЯЛС, target_remote_addr), она ретранслирует кадр на КАСУ. // 00xb
        if (yls_fresh_this_tact && (ynp_len > 0 || yls_len > 0)) { // 00xc
            uint8_t ynp_health = (ynp_ever_seen && // 00xd
                (packet_counter - ynp_last_seen_packet) <= KASU_NODE_TIMEOUT_TACTS) ? 1 : 0; // 00xe
            uint8_t yls_health = (yls_ever_seen && // 00xf
                (packet_counter - yls_last_seen_packet) <= KASU_NODE_TIMEOUT_TACTS) ? 1 : 0; // 00xg

            uint8_t diag_buf[2048]; // 00xh
            size_t diag_len; // 00xi
            int ret = kasu_build_diag_frame( // 00xj
                diag_buf, &diag_len, // 00xk
                bcvm_tick, bcvm_step, flags, last_cmd_seq_echo, // 00xl
                KASU_SCHEMA_VERSION, // 00xm
                ynp_len ? ynp_buffer : NULL, ynp_len, ynp_health, // 00xn
                yls_len ? yls_buffer : NULL, yls_len, yls_health, // 00xo
                0xC0A811F0,  // ЯНП IP | da5g // 00xp
                0xC0A811E6,  // ЯЛС IP | da5g // 00xq
                last_response_pkt.data.command // команда, посланная на ЯЛС в этом такте (last_response_pkt пишется каждый такт до этой точки) | da5g // 00xr
            ); // 00xs
            if (ret == 0) { // 00xt
                #ifdef STRAIGHT_DIAG // 00xu
                    sendto(send_sock, diag_buf, diag_len, 0, // 00xv
                    (struct sockaddr*)&kasu_diag_addr, sizeof(kasu_diag_addr)); // 00xw
                #else // 00xx
                    sendto(send_sock, diag_buf, diag_len, 0, // 00xy
                    (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr)); // 00xz
                #endif // 00y0
            } // 00y1
        } // 00y2

        // ---- ОБНОВЛЕНИЕ bcvm_step И ФЛАГОВ ИЗ ТАЙМКОДОВ ---- // 00y3
        if (current_timecode_index >= 0) { // 00y4
            bcvm_step = current_timecode_index; // 00y5
            if (strstr(timecodes[current_timecode_index].name, "LIFT_OFF") != NULL) { // 00y6
                flags |= KASU_FLAG_KP_CONTACT; // 00y7
            } // 00y8
            // AUTO_ABORT: автоматика ещё не реализована, бит всегда 0. // 00y9
        } // 00ya

        // ---- СТАРЫЙ КОД ДЛЯ CONTROL И TFTP ---- // 00yb
        // Обработка fds[2] – control_sock // 00yc
        if (fds[2].revents & POLLIN) { // 00yd
            ssize_t recvd = recvfrom(control_sock, buffer, sizeof(buffer), 0, // 00ye
                                      (struct sockaddr*)&from_addr, &from_len); // 00yf
            if (recvd <= 0) continue; // 00yg
            if (allowed_control_ip != 0 && from_addr.sin_addr.s_addr != allowed_control_ip) continue; // 00yh

            if (recvd > 0) { // 00yi
                printf("\n=== Принятый файл таймкодов (UDP) ===\n"); // 00yj
                fwrite(buffer, 1, recvd, stdout); // 00yk
                printf("\n=== Конец файла ===\n\n"); // 00yl
                parse_timecode_data((const char*)buffer, recvd); // 00ym
                if (timecode_count > 0) { // 00yn
                    journal_start_packet = packet_counter; // 00yo
                    printf("Принято таймкодов по UDP: %d\n", timecode_count); // 00yp
                    if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) { // 00yq
                        int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s; // 00yr
                        int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation; // 00ys
                        int32_t current_sec = (int32_t)(abs_sec % 86400); // 00yt
                        int32_t diff_sec = target_sec - current_sec; // 00yu
                        if (diff_sec < 0) diff_sec += 86400; // 00yv
                        if (diff_sec >= 0 && diff_sec < 86400) { // 00yw
                            schedule_packet = packet_counter + diff_sec * 100; // 00yx
                            schedule_delay_packets = diff_sec * 100; // 00yy
                            first_timecode_packet = schedule_packet + first_timecode_offset_packets; // 00yz
                            scheduled_start = 1; // 00z0
                            countdown_mode = 1; // 00z1
                            last_countdown_print = 0; // 00z2
                            send_enabled = 0; // 00z3
                            timecode_active = 0; // 00z4
                            msb_set = 0; // 00z5
                            active_timecode_count = 0; // 00z6
                            stop_activated = 0; // 00z7
                            char tbuf[16]; // 00z8
                            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 00z9
                            printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n", // 00za
                                   tbuf, start_time_h, start_time_m, start_time_s, diff_sec, // 00zb
                                   (first_timecode_packet - packet_counter + 99) / 100); // 00zc
                        } else { // 00zd
                            printf("\033[31mОшибка: время старта %02d:%02d:%02d уже прошло, пакет игнорирован\033[0m\n", // 00ze
                                   start_time_h, start_time_m, start_time_s); // 00zf
                        } // 00zg
                    } else if (start_delay_packets >= 0) { // 00zh
                        printf("Задержка старта: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // 00zi
                        schedule_packet = packet_counter + start_delay_packets; // 00zj
                        schedule_delay_packets = start_delay_packets; // 00zk
                        first_timecode_packet = schedule_packet + first_timecode_offset_packets; // 00zl
                        scheduled_start = 1; // 00zm
                        countdown_mode = 1; // 00zn
                        last_countdown_print = 0; // 00zo
                        send_enabled = 0; // 00zp
                        timecode_active = 0; // 00zq
                        msb_set = 0; // 00zr
                        active_timecode_count = 0; // 00zs
                        stop_activated = 0; // 00zt
                        char tbuf[16]; // 00zu
                        format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 00zv
                        printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n", // 00zw
                               tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100); // 00zx
                    } else { // 00zy
                        printf("\033[31mОшибка: не указано время старта (START_UTC_TIME) или задержка (START_DELAY_MS), пакет игнорирован\033[0m\n"); // 00zz
                    } // 0100
                } // 0101
            } // 0102
        } // 0103

        // Обработка tftp_sock // 0104
        if (tftp_sock >= 0 && fds[3].revents & POLLIN) { // 0105
            static unsigned char tftp_buf[TFTP_BUF_SIZE]; // 0106
            static struct sockaddr_in tftp_client; // 0107
            static socklen_t tftp_client_len; // 0108
            static unsigned char tftp_ack[4]; // 0109
            static int tftp_expected_block; // 010a
            static FILE* tftp_file; // 010b
            static char tftp_local_name[256]; // 010c
            static char* tftp_slash; // 010d
            static int tftp_ch; // 010e

            memset(tftp_buf, 0, sizeof(tftp_buf)); // 010f
            memset(&tftp_client, 0, sizeof(tftp_client)); // 010g
            tftp_client_len = sizeof(tftp_client); // 010h

            int tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0, // 010i
                                 (struct sockaddr*)&tftp_client, &tftp_client_len); // 010j
            if (tftp_n < 4) continue; // 010k

            int tftp_op = (tftp_buf[0] << 8) | tftp_buf[1]; // 010l
            char* tftp_filename = (char*)(tftp_buf + 2); // 010m

            memset(tftp_local_name, 0, sizeof(tftp_local_name)); // 010n
            tftp_slash = strrchr(tftp_filename, '/'); // 010o
            if (tftp_slash) { // 010p
                strncpy(tftp_local_name, tftp_slash + 1, sizeof(tftp_local_name) - 1); // 010q
            } else { // 010r
                strncpy(tftp_local_name, tftp_filename, sizeof(tftp_local_name) - 1); // 010s
            } // 010t

            if (tftp_op == OP_WRQ) { // 010u
                tftp_file = fopen(tftp_local_name, "wb"); // 010v
                if (!tftp_file) { // 010w
                    memset(tftp_buf, 0, sizeof(tftp_buf)); // 010x
                    tftp_buf[1] = OP_ERROR; // 010y
                    tftp_buf[3] = 2; // 010z
                    strcpy((char*)(tftp_buf + 4), "Access violation"); // 0110
                    sendto(tftp_sock, tftp_buf, 21, 0, // 0111
                           (struct sockaddr*)&tftp_client, tftp_client_len); // 0112
                    continue; // 0113
                } // 0114

                memset(tftp_ack, 0, 4); // 0115
                tftp_ack[1] = OP_ACK; // 0116
                sendto(tftp_sock, tftp_ack, 4, 0, // 0117
                       (struct sockaddr*)&tftp_client, tftp_client_len); // 0118

                tftp_expected_block = 1; // 0119
                while (1) { // 011a
                    memset(tftp_buf, 0, sizeof(tftp_buf)); // 011b
                    memset(&tftp_client, 0, sizeof(tftp_client)); // 011c
                    tftp_client_len = sizeof(tftp_client); // 011d

                    tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0, // 011e
                                     (struct sockaddr*)&tftp_client, &tftp_client_len); // 011f
                    if (tftp_n < 4) break; // 011g

                    tftp_op = (tftp_buf[0] << 8) | tftp_buf[1]; // 011h
                    int tftp_block = (tftp_buf[2] << 8) | tftp_buf[3]; // 011i

                    if (tftp_op == OP_DATA && tftp_block == tftp_expected_block) { // 011j
                        int data_len = tftp_n - 4; // 011k
                        fwrite(tftp_buf + 4, 1, data_len, tftp_file); // 011l
                        tftp_expected_block++; // 011m

                        memset(tftp_ack, 0, 4); // 011n
                        tftp_ack[1] = OP_ACK; // 011o
                        tftp_ack[2] = (tftp_block >> 8) & 0xFF; // 011p
                        tftp_ack[3] = tftp_block & 0xFF; // 011q
                        sendto(tftp_sock, tftp_ack, 4, 0, // 011r
                               (struct sockaddr*)&tftp_client, tftp_client_len); // 011s

                        if (data_len < TFTP_DATA_SIZE) { // 011t
                            fclose(tftp_file); // 011u
                            printf("TFTP: '%s' принят\n", tftp_local_name); // 011v
                            fprintf(log_file, "TFTP: '%s' принят\n", tftp_local_name); // 011w

                            printf("\n=== Принятый файл таймкодов (TFTP) ===\n"); // 011x
                            tftp_file = fopen(tftp_local_name, "rb"); // 011y
                            if (tftp_file) { // 011z
                                fseek(tftp_file, 0, SEEK_END); // 0120
                                long fsize = ftell(tftp_file); // 0121
                                rewind(tftp_file); // 0122
                                if (fsize > 0 && fsize < 65536) { // 0123
                                    char* tftp_data = (char*)malloc(fsize + 1); // 0124
                                    if (tftp_data) { // 0125
                                        fread(tftp_data, 1, fsize, tftp_file); // 0126
                                        tftp_data[fsize] = '\0'; // 0127
                                        printf("%s", tftp_data); // 0128
                                        printf("\n=== Конец файла ===\n\n"); // 0129
                                        parse_timecode_data(tftp_data, fsize); // 012a
                                        if (timecode_count > 0) { // 012b
                                            journal_start_packet = packet_counter; // 012c
                                            printf("Принято таймкодов по TFTP: %d\n", timecode_count); // 012d
                                            if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) { // 012e
                                                int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s; // 012f
                                                int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation; // 012g
                                                int32_t current_sec = (int32_t)(abs_sec % 86400); // 012h
                                                int32_t diff_sec = target_sec - current_sec; // 012i
                                                if (diff_sec < 0) diff_sec += 86400; // 012j
                                                if (diff_sec >= 0 && diff_sec < 86400) { // 012k
                                                    schedule_packet = packet_counter + diff_sec * 100; // 012l
                                                    schedule_delay_packets = diff_sec * 100; // 012m
                                                    first_timecode_packet = schedule_packet + first_timecode_offset_packets; // 012n
                                                    scheduled_start = 1; // 012o
                                                    countdown_mode = 1; // 012p
                                                    last_countdown_print = 0; // 012q
                                                    send_enabled = 0; // 012r
                                                    timecode_active = 0; // 012s
                                                    msb_set = 0; // 012t
                                                    active_timecode_count = 0; // 012u
                                                    stop_activated = 0; // 012v
                                                    char tbuf[16]; // 012w
                                                    format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 012x
                                                    printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n", // 012y
                                                           tbuf, start_time_h, start_time_m, start_time_s, diff_sec, // 012z
                                                           (first_timecode_packet - packet_counter + 99) / 100); // 0130
                                                } else { // 0131
                                                    printf("\033[31mОшибка: время старта %02d:%02d:%02d уже прошло, пакет игнорирован\033[0m\n", // 0132
                                                           start_time_h, start_time_m, start_time_s); // 0133
                                                } // 0134
                                            } else if (start_delay_packets >= 0) { // 0135
                                                printf("Задержка старта: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // 0136
                                                schedule_packet = packet_counter + start_delay_packets; // 0137
                                                schedule_delay_packets = start_delay_packets; // 0138
                                                first_timecode_packet = schedule_packet + first_timecode_offset_packets; // 0139
                                                scheduled_start = 1; // 013a
                                                countdown_mode = 1; // 013b
                                                last_countdown_print = 0; // 013c
                                                send_enabled = 0; // 013d
                                                timecode_active = 0; // 013e
                                                msb_set = 0; // 013f
                                                active_timecode_count = 0; // 013g
                                                stop_activated = 0; // 013h
                                                char tbuf[16]; // 013i
                                                format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // 013j
                                                printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n", // 013k
                                                       tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100); // 013l
                                            } else { // 013m
                                                printf("\033[31mОшибка: не указано время старта (START_UTC_TIME) или задержка (START_DELAY_MS), пакет игнорирован\033[0m\n"); // 013n
                                            } // 013o
                                        } // 013p
                                        free(tftp_data); // 013q
                                    } // 013r
                                } // 013s
                                fclose(tftp_file); // 013t
                            } // 013u
                            fflush(log_file); // 013v
                            break; // 013w
                        } // 013x
                    } // 013y
                } // 013z
            } // 0140
        } // 0141

        // ---- Вывод статистики потерь (один раз) ---- // 0142
        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) { // 0143
            uint32_t lost = sent_to_230 - received_from_230; // 0144
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n", // 0145
                   sent_to_230, received_from_230, lost, // 0146
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f); // 0147
            last_loss_print = packet_counter; // 0148
        } // 0149

        // ---- Восстановленный flight_countdown_mode ---- // 014a
        if (flight_countdown_mode && (packet_counter - last_countdown_print) >= 100) { // 014b
            if (timecode_active && active_timecode_count == 0 && current_timecode_index + 1 >= timecode_count) { // 014c
                flight_countdown_mode = 0; // 014d
            } else { // 014e
                print_flight_countdown(); // 014f
            } // 014g
            last_countdown_print = packet_counter; // 014h
        } // 014i
    } // 014j

    // ---- ЗАКРЫТИЕ СОКЕТОВ И СУ ---- // 014k
    if (char_dev_fd >= 0) close(char_dev_fd); // закрываем /dev/yav если был открыт | 014k0
    if (kasu_cmd_sock >= 0) close(kasu_cmd_sock); // 014l
    printf("Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n", // 014m
           TARGET_IP, sent_to_230, TARGET_IP, received_from_230, // 014n
           sent_to_230 - received_from_230); // 014o
    fprintf(log_file, "Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n", // 014p
            TARGET_IP, sent_to_230, TARGET_IP, received_from_230, // 014q
            sent_to_230 - received_from_230); // 014r
    fclose(log_file); // 014s
    if (recv_sock >= 0) close(recv_sock); // 014t — закрываем только если создавались
    if (send_sock >= 0) close(send_sock); // 014u
    close(control_sock); // 014v
    if (tftp_sock >= 0) close(tftp_sock); // 014w
    return 0; // 014x
} // 014y