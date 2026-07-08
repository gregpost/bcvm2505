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
#include <stdlib.h>                 // abs
#include <fcntl.h>                  // O_RDONLY
#include <errno.h>                  // errno, EAGAIN, EWOULDBLOCK
#include <libgen.h>                 // basename
#include "kasu_protocol.h"

#define BCVM2_VERSION "1.11.6.02" //параллельная правка
#define BUFFER_SIZE 65536
#define TRIGGER_IP "192.168.17.240"
#define LOCAL_TRIGGER_PORT 100
#define REMOTE_TRIGGER_PORT 200
#define TARGET_IP "192.168.17.230"
#define LOCAL_TARGET_PORT 200
#define REMOTE_TARGET_PORT 101
#define LOCAL_CONTROL_PORT 4000
#define PAYLOAD_SIZE 152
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
    {"TIMECODE_1",  0x00}, {"TIMECODE_2",  0x01}, {"TIMECODE_3",  0x02},
    {"TIMECODE_4",  0x04}, {"TIMECODE_5",  0x08}, {"TIMECODE_6",  0x10},
    {"TIMECODE_7",  0x20}, {"TIMECODE_8",  0x40}, {"TIMECODE_9",  0x00},
    {"TIMECODE_10", 0x01}, {"TIMECODE_11", 0x02}, {"TIMECODE_12", 0x04},
    {"TIMECODE_13", 0x08}, {"TIMECODE_14", 0x10}, {"TIMECODE_15", 0x20},
    {"TIMECODE_16", 0x40}, {"TIMECODE_17", 0x00}, {"TIMECODE_18", 0x01},
    {"TIMECODE_19", 0x02}, {"TIMECODE_20", 0x04}, {"TIMECODE_21", 0x08},
    {"TIMECODE_22", 0x10}, {"TIMECODE_23", 0x20}, {"TIMECODE_24", 0x40},
    {"TIMECODE_25", 0x00}, {"TIMECODE_26", 0x01}, {"TIMECODE_27", 0x02},
    {"TIMECODE_28", 0x04}, {"TIMECODE_29", 0x08}, {"TIMECODE_30", 0x10},
    {"TIMECODE_31", 0x20}, {"TIMECODE_32", 0x40}, {"TIMECODE_33", 0x00}
};

static int timecode_command_count = sizeof(timecode_commands) / sizeof(timecode_commands[0]);

static volatile sig_atomic_t running = 1;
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
static int test_mode = 0;
static int test_byte7_toggle = 0;
static uint32_t test_packet_counter = 0;
static int trigger_skip_count = 1;
static uint32_t trigger_skip_counter = 0;
static int send_repeat_count = 1;
static int command_byte_index = COMMAND_BYTE_INDEX_DEFAULT;
static int tftp_sock = -1;
static uint32_t sent_to_230 = 0;
static uint32_t received_from_230 = 0;
static uint64_t last_loss_print = 0;
static struct sockaddr_in tftp_client;
static socklen_t tftp_client_len;

// --- Буферы для данных от абонентов (новый протокол) ---
static uint8_t ynp_buffer[100];       // пакет ЯНП (БИНС) – 100 байт
static uint8_t yls_buffer[2112];      // пакет ЯЛС (БКХО-А) – максимум 2112, реально 1432
static size_t ynp_len = 0;            // актуальная длина полученного ЯНП (0 если нет)
static size_t yls_len = 0;            // актуальная длина полученного ЯЛС (0 если нет)
static uint32_t bcvm_tick = 0;              // счётчик тактов (10 мс)
static uint8_t last_cmd_seq_echo = 0;       // эхо последней принятой команды
static uint32_t last_op_seq = 0;            // для anti-replay
static uint8_t fuse_state = 1;              // 1 = взведён (по умолчанию)
static uint8_t flags = KASU_FLAG_FUSE_ARMED | KASU_FLAG_SELFTEST_OK; // начальное состояние

void signal_handler(int sig) {
    (void)sig;
    if (send_sock >= 0) {
        struct YVToYLSPacket stop_pkt;
        memset(&stop_pkt, 0, sizeof(stop_pkt));
        stop_pkt.yls_index = 1;
        stop_pkt.command = 8;
        stop_pkt.yps_mask_BKHO_A = 0xFF;
        sendto(send_sock, &stop_pkt, sizeof(stop_pkt), 0,
               (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
        usleep(100000);
    }
    if (save_timecodes_enabled && journal_count > 0 && save_timecodes_file) {
        FILE* jf = fopen(save_timecodes_file, "w");
        if (jf) {
            for (int i = 0; i < journal_count; ) {
                int j = i;
                while (j + 1 < journal_count && strcmp(journal[j+1], journal[i]) == 0) j++;
                fprintf(jf, "%s\n", journal[i]);
                if (j > i) { fprintf(jf, "...\n"); fprintf(jf, "%s\n", journal[j]); }
                i = j + 1;
            }
            fclose(jf);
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
    ((uint8_t*)pkt)[command_byte_index] = byte7_value;
    pkt->trigger_number = htonl(trigger_tact);
}

static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) {
    if (no_log) return;
    fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u (byte%d=%03u)\n",
            size, data[0], data[1], data[2], data[3], data[4],
            data[5], data[6], data[7], data[8], data[9], data[10],
            command_byte_index, size > command_byte_index ? data[command_byte_index] : 0);
    fflush(out);
}

static uint8_t calc_active_byte7(void) {
    uint8_t result = 0;
    for (int i = 0; i < active_timecode_count; i++) result |= active_timecodes[i].byte7;
    return result;
}

static void process_timecodes(int32_t elapsed_packets) {
    while (current_timecode_index + 1 < timecode_count &&
           elapsed_packets >= timecodes[current_timecode_index + 1].offset_ms) {
        current_timecode_index++;
        uint8_t byte7 = get_timecode_byte7(timecodes[current_timecode_index].name);
        if (timecode_commands_has_cmd(timecodes[current_timecode_index].name) && active_timecode_count < MAX_ACTIVE_TIMECODES) {
            active_timecodes[active_timecode_count].name = timecodes[current_timecode_index].name;
            active_timecodes[active_timecode_count].byte7 = byte7;
            active_timecodes[active_timecode_count].lifetime_packets = command_duration_packets;
            active_timecode_count++;
        }
    }
}

static void update_active_timecodes(void) {
    int new_count = 0;
    for (int i = 0; i < active_timecode_count; i++) {
        if (--active_timecodes[i].lifetime_packets > 0) {
            active_timecodes[new_count++] = active_timecodes[i];
        }
    }
    active_timecode_count = new_count;
}

static uint8_t get_timecode_byte7(const char* name) {
    for (int i = 0; i < timecode_command_count; i++)
        if (strcmp(timecode_commands[i].name, name) == 0) return timecode_commands[i].byte7;
    return 0;
}

static int timecode_commands_has_cmd(const char* name) {
    for (int i = 0; i < timecode_command_count; i++)
        if (strcmp(timecode_commands[i].name, name) == 0) return 1;
    return 0;
}

int main(int argc, char* argv[]) {
    // --- Парсинг аргументов (оставлен без изменений) ---
    // ...
    
    // --- Создание сокетов для общения с Землёй и ЯЛС ---
    int recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
    int rcvbuf = 1024 * 1024;
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    
    struct sockaddr_in trigger_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_TRIGGER_PORT), .sin_addr.s_addr = INADDR_ANY };
    bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr));

    send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    
    struct sockaddr_in target_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_TARGET_PORT), .sin_addr.s_addr = INADDR_ANY };
    bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr));

    target_remote_addr = (struct sockaddr_in){
        .sin_family = AF_INET, .sin_port = htons(REMOTE_TARGET_PORT)
    };
    inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr);

    int control_sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in control_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_CONTROL_PORT), .sin_addr.s_addr = INADDR_ANY };
    bind(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr));
    
    tftp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in tftp_addr = { .sin_family = AF_INET, .sin_port = htons(TFTP_PORT), .sin_addr.s_addr = INADDR_ANY };
    bind(tftp_sock, (struct sockaddr*)&tftp_addr, sizeof(tftp_addr));
    
    int kasu_sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in kasu_addr = {
    .sin_family = AF_INET,
    .sin_port = htons(15000),        // диагностический порт КАСУ
    };
    inet_pton(AF_INET, "192.168.17.25", &kasu_addr.sin_addr);

// Сокет для приёма команд от КАСУ (порт 15001)
int cmd_sock = socket(AF_INET, SOCK_DGRAM, 0);
struct sockaddr_in cmd_addr = {
    .sin_family = AF_INET,
    .sin_port = htons(15001),
    .sin_addr.s_addr = INADDR_ANY
};
bind(cmd_sock, (struct sockaddr*)&cmd_addr, sizeof(cmd_addr));

    static int slow_slot_counter = 0;
    #define SLOW_ABONENT_INTERVAL 10   // каждые 10 тактов (100 мс) //ГРИША, Я НЕ ЗНАЮ КАК БУДЕТ РЕАЛИЗОВАН МЕДЛЕННЫЙ АБОНЕНТ, ПОКА ТАК. TODO!

    // --- Главный цикл обработки ---
while (running) {
    struct pollfd fds[] = {
        { recv_sock, POLLIN, 0 },   // ЯНП (порт 100)
        { send_sock, POLLIN, 0 },   // ЯЛС (порт 200)
        { cmd_sock,  POLLIN, 0 },   // команды от КАСУ (порт 15001)
        { control_sock, POLLIN, 0 },
        { tftp_sock, POLLIN, 0 }
    };
    int ret_poll = poll(fds, 5, 10); // таймаут 10 мс
    if (ret_poll < 0) {
        perror("poll");
        break;
    }

    // --- 1. Приём от ЯНП (быстрый абонент, порт 100) ---
    if (fds[0].revents & POLLIN) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        uint8_t buf[100];   // ЯНП всегда 100 байт
        ssize_t n = recvfrom(recv_sock, buf, sizeof(buf), 0,
                             (struct sockaddr*)&from, &from_len);
        if (n > 0 && n == 100) {
            // Проверяем, что пришло от ЯНП (по IP)
            uint32_t src_ip = ntohl(from.sin_addr.s_addr);
            if (src_ip == YNP_IP_HOST) {
                ynp_len = 100;
                memcpy(ynp_buffer, buf, 100);
            } else {
                // Игнорируем пакеты от других (старый триггер от земли?)
                // TODO: если нужен старый триггер, обработать отдельно
            }
        }
    }

    // --- 2. Приём от ЯЛС (быстрый абонент, порт 200) ---
    if (fds[1].revents & POLLIN) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        uint8_t buf[2112];
        ssize_t n = recvfrom(send_sock, buf, sizeof(buf), 0,
                             (struct sockaddr*)&from, &from_len);
        if (n > 0 && n <= 2112) {
            uint32_t src_ip = ntohl(from.sin_addr.s_addr);
            if (src_ip == YLS_IP_HOST) {
                yls_len = n;          // сохраняем реальную длину (1432)
                memcpy(yls_buffer, buf, n);
            }
        }
    }

    // --- 3. Приём команд от КАСУ (медленный канал) ---
    if (fds[2].revents & POLLIN) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        uint8_t cmd_buf[64];
        ssize_t n = recvfrom(cmd_sock, cmd_buf, sizeof(cmd_buf), 0,
                             (struct sockaddr*)&from, &from_len);
        if (n > 0) {
            uint8_t cmd_seq, desired_fuse;
            int res = kasu_process_cmd_frame(cmd_buf, n, &last_op_seq,
                                             &cmd_seq, &desired_fuse);
            if (res == 1) {
                // Принята новая команда
                if (desired_fuse == 0) {
                    fuse_state = 1;   // взведён
                } else {
                    // TODO: добавить проверку AUTO_ABORT и IRREVERSIBLE
                    fuse_state = 0;   // снят
                }
                last_cmd_seq_echo = cmd_seq;
                if (fuse_state == 1)
                    flags |= KASU_FLAG_FUSE_ARMED;
                else
                    flags &= ~KASU_FLAG_FUSE_ARMED;
            } else if (res == -1) {
                fprintf(stderr, "Ошибка команды от КАСУ\n");
            }
            // res == 0 – игнорируем (реплей)
        }
    }

    // --- 4. Другие сокеты (control, tftp) – оставьте как есть ---
    if (fds[3].revents & POLLIN) {
        // Обработка управляющих команд (таймкоды и т.п.)
    }
    if (fds[4].revents & POLLIN) {
        // Обработка TFTP
    }

    // --- 5. Отправка диагностического кадра КАСУ (медленный абонент) ---
    slow_slot_counter++;
    if (slow_slot_counter >= SLOW_ABONENT_INTERVAL) {
        slow_slot_counter = 0;

        // Если есть данные хотя бы от одного абонента
        if (ynp_len > 0 || yls_len > 0) {
            uint8_t diag_buf[2048];
            size_t diag_len;
            int ret = kasu_build_diag_frame(
                diag_buf, &diag_len,
                bcvm_tick,               // текущий такт
                0,                       // bcvm_step (TODO: заменить на реальный)
                flags,                   // состояние
                last_cmd_seq_echo,       // эхо
                KASU_SCHEMA_VERSION,
                (ynp_len > 0) ? ynp_buffer : NULL, ynp_len,
                (yls_len > 0) ? yls_buffer : NULL, yls_len,
                0xC0A811F6,              // IP БЦВМ
                0xC0A811F0,              // IP ЯНП
                0xC0A811E6               // IP ЯЛС
            );
            if (ret == 0) {
                sendto(kasu_sock, diag_buf, diag_len, 0,
                       (struct sockaddr*)&kasu_addr, sizeof(kasu_addr));
                bcvm_tick++;   // увеличиваем такт только при успешной отправке
            }
        }
    }

    // Небольшая пауза, чтобы не грузить CPU (уже есть poll с таймаутом)
}

// --- Закрытие сокетов после выхода из цикла ---
close(recv_sock);
close(send_sock);
close(cmd_sock);
close(control_sock);
close(tftp_sock);
close(kasu_sock);
return 0;