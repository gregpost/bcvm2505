// file: main.c

#include <arpa/inet.h>              // htonl, ntohl, inet_ntop, inet_pton
#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t
#include <string.h>                 // memset, strcmp, strncpy, strtok
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM
#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF
#include <unistd.h>                 // close, usleep
#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose, sscanf
#include <poll.h>                   // pollfd, poll, POLLIN
#include <stdlib.h>                 // abs
#include <fcntl.h>                  // O_RDONLY
#include <errno.h>                  // errno, EAGAIN, EWOULDBLOCK
#include <sys/ioctl.h>              // ioctl
#include <libgen.h>                 // basename
#include <time.h>                   // clock_gettime, CLOCK_MONOTONIC

#include "yls_packet.h"
#include "kasu_protocol.h"
#include "yav_ioctl.h"                 // YAV_IOCTL_READ_100, YAV_IOCTL_WRITE_80, YAV_IOCTL_READ_1432, SND_BUF_80, RCV_BUF_1432
#include "config.h"                    // все дефайны, структуры, extern-переменные проекта
#include "timecode.h"                  // parse_timecode_data, load_timecodes, process_timecodes, update_active_timecodes, calc_active_byte7
#include "udp_io.h"                    // send_to_230, recv_from_230, recv_from_240
#include "kasu_handler.h"              // kasu_process_incoming, kasu_send_diag_if_fresh, kasu_update_step_and_flags
#include "timecode_data.h"             // get_current_command_name, timecodes, timecode_commands, default_timecodes
#include "time_utils.h"                // format_time, save_time_offset, load_time_offset, get_packet_time
#include "log_utils.h"                 // log_bytes, log_event, log_packet_received, print_countdown, print_flight_countdown, get_system_state, signal_handler

volatile sig_atomic_t running = 1;
#ifdef STRAIGHT_DIAG
struct sockaddr_in kasu_diag_addr; // глобальная переменная для kasu_handler.c
#endif
int use_char_dev = 0;
int char_dev_fd = -1;
uint8_t ynp_buffer[100];
uint8_t yls_buffer[8192];
size_t ynp_len = 0;
size_t yls_len = 0;
uint32_t bcvm_tick = 0;
uint16_t bcvm_step = 0;
uint8_t flags = KASU_FLAG_FUSE_ARMED;
uint8_t last_cmd_seq_echo = 0;
uint32_t last_op_seq = 0;

#define KASU_NODE_TIMEOUT_TACTS 50
uint32_t ynp_last_seen_packet = 0;
uint32_t yls_last_seen_packet = 0;
int ynp_ever_seen = 0;
int yls_ever_seen = 0;
int kasu_cmd_sock = -1;
volatile sig_atomic_t send_enabled = 0;
volatile sig_atomic_t scheduled_start = 0;
volatile sig_atomic_t timecode_triggered = 0;
int log_to_console = 0;
int no_log = 0;
FILE* log_file = NULL;
int freq_interval_us = 0;
uint32_t allowed_control_ip = 0;
int immediate_start = 0;
int pattern_phase = 0;
int pattern_packet_count = 0;
int pattern_phase1_duration = PATTERN_PHASE1_PACKETS_DEFAULT;
int countdown_mode = 0;
int flight_countdown_mode = 0;
int stop_activated = 0;
uint64_t last_countdown_print = 0;
uint64_t last_idle_print = 0;
int recv_sock = -1;
int send_sock = -1;
struct sockaddr_in target_remote_addr;
uint64_t schedule_packet = 0;
uint64_t timecode_start_packet = 0;
uint64_t program_start_packet = 0;

int timecode_active = 0;
int32_t timecode_elapsed_packets = 0;
int current_timecode_index = -1;
const char* timecode_file = NULL;
const char* commands_file = NULL;
int64_t start_delay_packets = -1;
int64_t schedule_delay_packets = 0;
int start_time_h = -1, start_time_m = -1, start_time_s = -1;
int timecode_sending = 0;
int msb_set = 0;
int64_t first_timecode_offset_packets = 0;
uint64_t first_timecode_packet = 0;
uint64_t journal_start_packet = 0;
uint32_t packet_counter = 0;
uint32_t current_trigger_tact = 0;
uint32_t prev_trigger_tact = 0;
int32_t time_offset_sec = 0;
int32_t overflow_compensation = 0;
int32_t pending_target_sec = -1;
const char* time_offset_file = "time_offset.txt";
char journal[MAX_JOURNAL_ENTRIES][256];
int journal_count = 0;
int cmd_sent_counter = 0;
int command_duration_packets = COMMAND_DURATION_MS_DEFAULT / 10;
int debug_mode = 0;
int debug_full = 0;
int save_timecodes_enabled = 0;
const char* save_timecodes_file = NULL;
int no_accumulate = 0;
struct active_timecode_t active_timecodes[MAX_ACTIVE_TIMECODES];
int active_timecode_count = 0;
uint64_t last_debug_print = 0;
uint64_t last_active_debug_print = 0;
int last_debug_byte7_tick = 0;
int trigger_skip_count = 1;
uint32_t trigger_skip_counter = 0;
int send_repeat_count = 1;
int command_byte_index = COMMAND_BYTE_INDEX_DEFAULT;
int tftp_sock = -1;
uint32_t sent_to_230 = 0;
uint32_t received_from_230 = 0;
uint64_t last_loss_print = 0;

// fill_response_packet удалена, заменена на работу с YlsRequestPacket

// ==== Самотест: проверка компонентов
// тесты 1 и 2 - проверка пироцепей по средствам отправления маски с командой 1/2 соответсенно
// тест 1: проверка работы 1 процессора, тест 2 првоерка работы 2 процессора
// команда 0 - обычное срабатывания пироканала
// пока БЦВМ в самотестировании и с запретом на необратимые операции команда 0 с активной маской НЕВОЗМОЖНА
// ВАЖНО!
//ВСЕ ЦИКЛЫ РАБОТЫ ЗАВЯЗАНЫ ТОЛЬКО НА ТРИГЕРАХ ЯНП.
uint32_t last_test_packet = 0;
int current_test_state = 0;

static void init_timecodes_and_schedule(void) { // планирование старта по таймкодам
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

static void print_help(void) {
    printf("yav_client v%s\n\n", BCVM_VERSION);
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
    printf("  -cd, --char-dev      Обмен с ЯЛС/ЯНП через символьное устройство /dev/yav\n");
}

static int init_char_dev(int control_sock) {
    char_dev_fd = open(CHAR_DEV_PATH, O_RDWR | O_NONBLOCK);
    if (char_dev_fd < 0) {
        fprintf(stderr, "Cannot open %s: %s\n", CHAR_DEV_PATH, strerror(errno));
        close(recv_sock); close(send_sock); close(control_sock);
        if (tftp_sock >= 0) close(tftp_sock);
        fclose(log_file);
        return 1;
    }
    printf("Символьное устройство %s открыто (fd=%d)\n", CHAR_DEV_PATH, char_dev_fd);
    return 0;
}

static int init_udp_sockets(void) {
    int rcvbuf = 1024 * 1024;
    recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (recv_sock < 0) { fprintf(stderr, "recv socket() failed\n"); return 1; }
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    struct sockaddr_in trigger_addr;
    memset(&trigger_addr, 0, sizeof(trigger_addr));
    trigger_addr.sin_family = AF_INET;
    trigger_addr.sin_port = htons(LOCAL_TRIGGER_PORT);
    trigger_addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TRIGGER_PORT);
        close(recv_sock); return 1;
    }
    send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) { fprintf(stderr, "send socket() failed\n"); close(recv_sock); return 1; }
    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    struct sockaddr_in target_addr;
    memset(&target_addr, 0, sizeof(target_addr));
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(LOCAL_TARGET_PORT);
    target_addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TARGET_PORT);
        close(recv_sock); close(send_sock); return 1;
    }
    memset(&target_remote_addr, 0, sizeof(target_remote_addr));
    target_remote_addr.sin_family = AF_INET;
    target_remote_addr.sin_port = htons(REMOTE_TARGET_PORT);
    inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr);
    return 0;
}

static int init_control_sock(void) {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) { fprintf(stderr, "control socket() failed\n"); close(recv_sock); close(send_sock); return -1; }
    struct sockaddr_in control_addr;
    memset(&control_addr, 0, sizeof(control_addr));
    control_addr.sin_family = AF_INET;
    control_addr.sin_port = htons(LOCAL_CONTROL_PORT);
    control_addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_CONTROL_PORT);
        close(recv_sock); close(send_sock); close(sock); return -1;
    }
    return sock;
}

static void init_tftp_sock(void) {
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
            close(tftp_sock); tftp_sock = -1;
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
}

#ifdef STRAIGHT_DIAG
static void cleanup(int control_sock) {
    if (char_dev_fd >= 0) close(char_dev_fd);
    if (kasu_cmd_sock >= 0) close(kasu_cmd_sock);
    printf("Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n",
           TARGET_IP, sent_to_230, TARGET_IP, received_from_230,
           sent_to_230 - received_from_230);
    fprintf(log_file, "Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n",
            TARGET_IP, sent_to_230, TARGET_IP, received_from_230,
            sent_to_230 - received_from_230);
    fclose(log_file);
    if (recv_sock >= 0) close(recv_sock);
    if (send_sock >= 0) close(send_sock);
    close(control_sock);
    if (tftp_sock >= 0) close(tftp_sock);
}

static void init_kasu_sock(void) {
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
}
#endif

static int process_trigger(uint8_t* buffer, struct sockaddr_in* from_addr,
                           YlsRequestPacket* last_response_pkt, int* has_last_pkt) {
    int recvd = recv_from_240(buffer, BUFFER_SIZE);
    if (recvd <= 0) return 1;

    if (!use_char_dev) {
        char from_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &from_addr->sin_addr, from_ip, sizeof(from_ip));
        if (strcmp(from_ip, TRIGGER_IP) != 0) return 1;
    }

    if (recvd >= 100) {
        trigger_skip_counter++;
        if (trigger_skip_counter < (uint32_t)trigger_skip_count) return 0;
        trigger_skip_counter = 0;
        packet_counter++;
        if (!timecode_active) {
            flags &= ~KASU_FLAG_SELFTEST_OK;
            if (packet_counter - last_test_packet >= TEST_INTERVAL_PACKETS) {
                last_test_packet = packet_counter;
                current_test_state = (current_test_state % 2) + 1;
                log_event(current_test_state == 1 ? "САМОТЕСТ: Запуск Теста 1 (Процессор 1)" : "САМОТЕСТ: Запуск Теста 2 (Процессор 2)");
            }
        } else {
            if (current_test_state != 0) {
                current_test_state = 0;
                flags |= KASU_FLAG_SELFTEST_OK;
                log_event("САМОТЕСТ ЗАВЕРШЁН: переход в боевой режим");
            } else {
                flags |= KASU_FLAG_SELFTEST_OK;
            }
        }
        log_packet_received();

        ynp_len = 100;
        memcpy(ynp_buffer, buffer, 100);
        ynp_last_seen_packet = packet_counter;
        ynp_ever_seen = 1;

        uint32_t trigger_tact = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) | ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24);
        bcvm_tick = trigger_tact;
        current_trigger_tact = trigger_tact;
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
            printf("Привязка времени установлена: пакет %u, смещение: %d сек\n", trigger_tact, time_offset_sec);
        }

        update_active_timecodes();
        if (timecode_active) {
            int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
            process_timecodes(elapsed);
        }

        if (send_enabled || !timecode_active) {
            if (timecode_active && timecode_elapsed_packets >= 0) msb_set = 1;
            YlsRequestPacket req;
            yls_init_request(&req);
            if (!timecode_active && current_test_state > 0) {
                req.data.command = (current_test_state == 1) ? YV_COMMAND_TEST1 : YV_COMMAND_TEST2;
                req.data.yps_mask_BKHO_A = 0xFF;
                for (int i = 0; i < 12; i++) req.data.yps_mask[i] = 0xFF;
            } else {
                req.data.command = YV_COMMAND_;
                uint8_t active_mask = calc_active_byte7();
                if (active_mask != 0) {
                    if (!(flags & KASU_FLAG_FUSE_ARMED)) {
                        flags |= KASU_FLAG_IRREVERSIBLE;
                    } else {
                        active_mask = 0;
                        if ((packet_counter % 100) == 0)
                            log_event("БЛОКИРОВКА: Боевая маска подавлена (предохранитель взведён, ждём СНЯТЬ от КАСУ)");
                    }
                }
                req.data.yps_mask_BKHO_A = active_mask;
            }
            *last_response_pkt = req;
            *has_last_pkt = 1;
            if (debug_full) {
                int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
                printf("[DEBUG-FULL] SEND mask=0x%02X command=0x%02X at packet %u elapsed=%d packets\n",
                       req.data.yps_mask_BKHO_A, req.data.command, packet_counter, elapsed);
            }
            if (freq_interval_us == 0) {
                for (int r = 0; r < send_repeat_count; r++) {
                    if (send_to_230(&req) == 0) sent_to_230++;
                    log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&req);
                    if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&req);
                }
                *has_last_pkt = 0;
            }
        }
    }
    return 0;
}

static void setup_poll_fds(int* nfds, struct pollfd* fds, int control_sock) {
    *nfds = 3 + (tftp_sock >= 0 ? 1 : 0);
    fds[0].fd = use_char_dev ? -1 : recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = use_char_dev ? -1 : send_sock;
    fds[1].events = POLLIN;
    fds[2].fd = control_sock;
    fds[2].events = POLLIN;
    if (tftp_sock >= 0) {
        fds[3].fd = tftp_sock;
        fds[3].events = POLLIN;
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
}

static void process_freq_send(YlsRequestPacket* pkt, int* has_pkt) {
    if (!send_enabled || freq_interval_us <= 0 || !*has_pkt) return;
    for (int r = 0; r < send_repeat_count; r++) {
        if (send_to_230(pkt) == 0) sent_to_230++;
        log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)pkt);
        if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)pkt);
    }
    *has_pkt = 0;
}

static int process_yls_response(struct sockaddr_in from_addr, struct pollfd* fds_yls) {
    int fresh = 0;
    if (!use_char_dev && !(fds_yls->revents & POLLIN)) return 0;
    int recvd = recv_from_230(yls_buffer, sizeof(yls_buffer));
    if (recvd <= 0) return 0;
    if (!use_char_dev) {
        char from_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
        if (strcmp(from_ip, TARGET_IP) != 0) return 0;
    }
    received_from_230++;
    #ifdef ROUTE_DIAG
    if (!use_char_dev && recvd >= KASU_CMD_V3_FRAME_LEN) {
        uint16_t magic = ((uint16_t)yls_buffer[0] << 8) | yls_buffer[1];
        uint16_t version = ((uint16_t)yls_buffer[2] << 8) | yls_buffer[3];
        if (magic == KASU_CMD_MAGIC && version == KASU_CMD_VERSION_AUTH) {
            uint8_t cmd_seq, desired_fuse;
            int res = kasu_process_cmd_frame(yls_buffer, recvd, &last_op_seq, &cmd_seq, &desired_fuse);
            if (res == 1) {
                if (desired_fuse == 0) { flags |= KASU_FLAG_FUSE_ARMED; log_event("КАСУ (через ЯЛС): ВЗВЕСТИ"); }
                else if (!(flags & KASU_FLAG_AUTO_ABORT) && !(flags & KASU_FLAG_IRREVERSIBLE)) {
                    flags &= ~KASU_FLAG_FUSE_ARMED; log_event("КАСУ (через ЯЛС): СНЯТЬ (разрешено)");
                } else { log_event("КАСУ (через ЯЛС): СНЯТЬ ОТКЛОНЕНО"); }
                last_cmd_seq_echo = cmd_seq;
            } else if (res == -1) { log_event("Ошибка команды от КАСУ (через ЯЛС)"); }
            return 0;
        }
    }
    #endif
    yls_len = recvd;
    yls_last_seen_packet = packet_counter;
    yls_ever_seen = 1;
    fresh = 1;
    if (recvd >= 4) {
        log_bytes(log_file, recvd, yls_buffer);
        if (log_to_console) log_bytes(stdout, recvd, yls_buffer);
    }
    return fresh;
}

static void process_control_packet(int control_sock, uint8_t* buffer,
                                   struct sockaddr_in* from_addr, socklen_t* from_len) {
    ssize_t recvd = recvfrom(control_sock, buffer, BUFFER_SIZE, 0,
                              (struct sockaddr*)from_addr, from_len);
    if (recvd <= 0) return;
    if (allowed_control_ip != 0 && from_addr->sin_addr.s_addr != allowed_control_ip) return;
    printf("\n=== Принятый файл таймкодов (UDP) ===\n");
    fwrite(buffer, 1, recvd, stdout);
    printf("\n=== Конец файла ===\n\n");
    parse_timecode_data((const char*)buffer, recvd);
    if (timecode_count > 0) {
        journal_start_packet = packet_counter;
        printf("Принято таймкодов по UDP: %d\n", timecode_count);
        init_timecodes_and_schedule();
    }
}

static void process_tftp_packet(void) {
    if (tftp_sock < 0) return;
    static unsigned char tftp_buf[TFTP_BUF_SIZE];
    static struct sockaddr_in tftp_client;
    static socklen_t tftp_client_len = sizeof(tftp_client);
    memset(tftp_buf, 0, sizeof(tftp_buf));
    int tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), MSG_DONTWAIT,
                         (struct sockaddr*)&tftp_client, &tftp_client_len);
    if (tftp_n < 4) return;
    int tftp_op = (tftp_buf[0] << 8) | tftp_buf[1];
    if (tftp_op != OP_WRQ) return;
    char* tftp_filename = (char*)(tftp_buf + 2);
    char tftp_local_name[256];
    memset(tftp_local_name, 0, sizeof(tftp_local_name));
    char* tftp_slash = strrchr(tftp_filename, '/');
    if (tftp_slash) strncpy(tftp_local_name, tftp_slash + 1, sizeof(tftp_local_name) - 1);
    else strncpy(tftp_local_name, tftp_filename, sizeof(tftp_local_name) - 1);
    FILE* tftp_file = fopen(tftp_local_name, "wb");
    if (!tftp_file) {
        memset(tftp_buf, 0, sizeof(tftp_buf));
        tftp_buf[1] = OP_ERROR; tftp_buf[3] = 2;
        strcpy((char*)(tftp_buf + 4), "Access violation");
        sendto(tftp_sock, tftp_buf, 21, 0, (struct sockaddr*)&tftp_client, tftp_client_len);
        return;
    }
    static unsigned char tftp_ack[4];
    memset(tftp_ack, 0, 4); tftp_ack[1] = OP_ACK;
    sendto(tftp_sock, tftp_ack, 4, 0, (struct sockaddr*)&tftp_client, tftp_client_len);
    int tftp_expected_block = 1;
    while (1) {
        memset(tftp_buf, 0, sizeof(tftp_buf));
        tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0,
                         (struct sockaddr*)&tftp_client, &tftp_client_len);
        if (tftp_n < 4) break;
        tftp_op = (tftp_buf[0] << 8) | tftp_buf[1];
        int tftp_block = (tftp_buf[2] << 8) | tftp_buf[3];
        if (tftp_op == OP_DATA && tftp_block == tftp_expected_block) {
            int data_len = tftp_n - 4;
            fwrite(tftp_buf + 4, 1, data_len, tftp_file);
            tftp_expected_block++;
            memset(tftp_ack, 0, 4); tftp_ack[1] = OP_ACK;
            tftp_ack[2] = (tftp_block >> 8) & 0xFF; tftp_ack[3] = tftp_block & 0xFF;
            sendto(tftp_sock, tftp_ack, 4, 0, (struct sockaddr*)&tftp_client, tftp_client_len);
            if (data_len < TFTP_DATA_SIZE) {
                fclose(tftp_file);
                printf("TFTP: '%s' принят\n", tftp_local_name);
                fprintf(log_file, "TFTP: '%s' принят\n", tftp_local_name);
                printf("\n=== Принятый файл таймкодов (TFTP) ===\n");
                FILE* tftp_rb = fopen(tftp_local_name, "rb");
                if (tftp_rb) {
                    fseek(tftp_rb, 0, SEEK_END);
                    long fsize = ftell(tftp_rb);
                    rewind(tftp_rb);
                    if (fsize > 0 && fsize < 65536) {
                        char* tftp_data = (char*)malloc(fsize + 1);
                        if (tftp_data) {
                            fread(tftp_data, 1, fsize, tftp_rb);
                            tftp_data[fsize] = '\0';
                            printf("%s", tftp_data);
                            printf("\n=== Конец файла ===\n\n");
                            parse_timecode_data(tftp_data, fsize);
                            if (timecode_count > 0) {
                                journal_start_packet = packet_counter;
                                printf("Принято таймкодов по TFTP: %d\n", timecode_count);
                                init_timecodes_and_schedule();
                            }
                            free(tftp_data);
                        }
                    }
                    fclose(tftp_rb);
                }
                fflush(log_file);
                break;
            }
        }
    }
}

static void print_loss_stats(void) {
    if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) {
        uint32_t lost = sent_to_230 - received_from_230;
        printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n",
               sent_to_230, received_from_230, lost,
               sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f);
        last_loss_print = packet_counter;
    }
}

static void update_flight_countdown(void) {
    if (flight_countdown_mode && (packet_counter - last_countdown_print) >= 100) {
        if (timecode_active && active_timecode_count == 0 && current_timecode_index + 1 >= timecode_count) {
            flight_countdown_mode = 0;
        } else {
            print_flight_countdown();
        }
        last_countdown_print = packet_counter;
    }
}

static void check_start_conditions(void) {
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
}

static int parse_args(int argc, char* argv[]) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_help();
            fclose(log_file);
            return 1;
        }
    }
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--log-console") == 0 || strcmp(argv[i], "-l") == 0) {
            log_to_console = 1;
        } else if (strcmp(argv[i], "--no-log") == 0 || strcmp(argv[i], "-n") == 0) {
            no_log = 1;
        } else if (strcmp(argv[i], "-f") == 0 && (i + 1) < argc) {
            int freq_hz = 0;
            sscanf(argv[++i], "%d", &freq_hz);
            if (freq_hz > 0) freq_interval_us = 1000000 / freq_hz;
        } else if (strcmp(argv[i], "-p") == 0 && (i + 1) < argc) {
            int dur_packets = 0;
            sscanf(argv[++i], "%d", &dur_packets);
            if (dur_packets > 0) command_duration_packets = dur_packets;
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
            debug_mode = 1; debug_full = 1;
        } else if (strcmp(argv[i], "--no-accumulate") == 0 || strcmp(argv[i], "-na") == 0) {
            no_accumulate = 1;
        } else if (strcmp(argv[i], "--save-timecodes") == 0 || strcmp(argv[i], "-st") == 0) {
            save_timecodes_enabled = 1;
            if ((i + 1) < argc && argv[i + 1][0] != '-') save_timecodes_file = argv[++i];
            else save_timecodes_file = "log.txt";
        } else if (strcmp(argv[i], "-cc") == 0 && (i + 1) < argc) {
            commands_file = argv[++i];
        } else if ((strcmp(argv[i], "-k") == 0 || strcmp(argv[i], "--skip") == 0) && (i + 1) < argc) {
            int val = 1; sscanf(argv[++i], "%d", &val);
            if (val < 1) val = 1;
            trigger_skip_count = val;
        } else if ((strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--repeat") == 0) && (i + 1) < argc) {
            int val = 1; sscanf(argv[++i], "%d", &val);
            if (val < 1) val = 1;
            send_repeat_count = val;
        } else if (strcmp(argv[i], "--char-dev") == 0 || strcmp(argv[i], "-cd") == 0) {
            use_char_dev = 1;
        } else if ((strcmp(argv[i], "-b") == 0 || strcmp(argv[i], "--byte") == 0) && (i + 1) < argc) {
            int val = COMMAND_BYTE_INDEX_DEFAULT;
            sscanf(argv[++i], "%d", &val);
            if (val >= 0 && val < PAYLOAD_SIZE) command_byte_index = val;
        } else if ((strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--time") == 0) && (i + 1) < argc) {
            int h = 0, m = 0, s = 0;
            if (sscanf(argv[++i], "%d:%d:%d", &h, &m, &s) == 3 && h >= 0 && h < 24 && m >= 0 && m < 60 && s >= 0 && s < 60) {
                pending_target_sec = h * 3600 + m * 60 + s;
                time_offset_sec = 0;
                printf("Целевое время %02d:%02d:%02d, ожидание первого пакета для привязки\n", h, m, s);
            }
        }
    }
    return 0;
}

int main(int argc, char* argv[]) {
    printf("yav_client v%s\n", BCVM_VERSION);

    #ifdef STRAIGHT_DIAG
        extern struct sockaddr_in kasu_diag_addr;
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

    if (parse_args(argc, argv) != 0) return 0;

    init_timecodes_and_schedule();

    if (init_udp_sockets() != 0) return 1;

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    int control_sock = init_control_sock();
    if (control_sock < 0) return 1;

    init_tftp_sock();

    #ifdef STRAIGHT_DIAG
        init_kasu_sock();
    #endif

    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    int nfds;
    struct pollfd fds[4];
    setup_poll_fds(&nfds, fds, control_sock);

    if (init_char_dev(control_sock) != 0) return 1;

    uint32_t trigger_counter = 0; // 00pn
    YlsRequestPacket last_response_pkt; // 00po
    int has_last_pkt = 0; // 00pp

    while (running) {
        check_start_conditions();
        if (poll(fds, nfds, 10) < 0) continue;

        if (process_trigger(buffer, &from_addr, &last_response_pkt, &has_last_pkt)) goto skip_trigger;
        skip_trigger: ;

        process_freq_send(&last_response_pkt, &has_last_pkt);

        int yls_fresh_this_tact = process_yls_response(from_addr, &fds[1]);

        kasu_process_incoming();
        kasu_send_diag_if_fresh(yls_fresh_this_tact, last_response_pkt.data.command);
        kasu_update_step_and_flags();

        if (fds[2].revents & POLLIN) process_control_packet(control_sock, buffer, &from_addr, &from_len);
        if (tftp_sock >= 0 && fds[3].revents & POLLIN) process_tftp_packet();

        print_loss_stats();
        update_flight_countdown();
    }

    cleanup(control_sock);
    return 0;
}