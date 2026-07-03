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

#define YAV_MAIN_VERSION "1.12.21"
#define BUFFER_SIZE 65536
#define TRIGGER_IP "192.168.17.240"
#define LOCAL_TRIGGER_PORT 100
#define REMOTE_TRIGGER_PORT 200
#define TARGET_IP "192.168.17.230"
#define LOCAL_TARGET_PORT 200
#define REMOTE_TARGET_PORT 101
#define KASU_CYCLOGRAM_PORT 4000
#define PAYLOAD_SIZE 152
#define COMMAND_BYTE_INDEX_DEFAULT 7
#define KASU_DIAG_PORT 15000
#define KASU_CMD_PORT 15001
#define KASU_IP "192.168.17.25"
#define YNP_SEG_TYPE 0x01
#define YLS_BKHO_A_SEG_TYPE 0x10
#define YNP_PACKET_SIZE 100
#define YLS_PACKET_SIZE 1432
#define DIAG_FRAME_MAGIC 0x4B41
#define DIAG_FRAME_VERSION 3
#define CMD_FRAME_MAGIC 0x4B43
#define CMD_FRAME_VERSION 2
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

#pragma pack(push, 1)
typedef struct {
    uint16_t magic;
    uint16_t version;
    uint32_t frame_len;
    uint32_t bcvm_tick;
    uint16_t bcvm_step;
    uint8_t  flags;
    uint8_t  last_cmd_seq;
    uint8_t  seg_count;
    uint8_t  schema_version;
    uint8_t  reserved[2];
} FrameHeader;

typedef struct {
    uint8_t  seg_type;
    uint8_t  seg_id;
    uint8_t  seg_health;
    uint8_t  seg_flags;
    uint16_t seg_offset;
    uint16_t seg_len;
} SegDescriptor;

typedef struct {
    uint16_t magic;
    uint16_t version;
    uint32_t casu_tick;
    uint8_t  desired_fuse;
    uint8_t  cmd_seq;
    uint32_t op_seq;
    uint32_t nonce;
} CmdFrame;
#pragma pack(pop)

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
static int ynp_sock = -1;
static int kasu_cmd_sock = -1;
static struct sockaddr_in target_remote_addr;
static struct sockaddr_in kasu_addr;
static uint8_t ynp_cache[YNP_PACKET_SIZE];
static uint8_t yls_cache[YLS_PACKET_SIZE];
static int ynp_valid = 0;
static int yls_valid = 0;
static uint8_t fuse_armed = 0;
static uint8_t last_cmd_seq_echo = 0;
static uint8_t prev_cmd_seq = 0;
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
static int kasu_cyclogram_port = KASU_CYCLOGRAM_PORT;
static int local_trigger_port = LOCAL_TRIGGER_PORT;
static int local_target_port = LOCAL_TARGET_PORT;
static int local_ynp_port = REMOTE_TRIGGER_PORT;
static int remote_target_port = REMOTE_TARGET_PORT;
static int local_ip_octet = 246;
static char trigger_ip[32] = TRIGGER_IP;
static char target_ip[32] = TARGET_IP;
static char kasu_ip[32] = KASU_IP;
static int kasu_diag_port = KASU_DIAG_PORT;
static int kasu_cmd_port = KASU_CMD_PORT;
static int tftp_sock = -1;
static uint32_t sent_to_230 = 0;
static uint32_t received_from_230 = 0;
static uint64_t last_loss_print = 0;


void signal_handler(int sig) {
    (void)sig;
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

static void fill_response_packet(struct YVToYLSPacket* pkt, uint32_t trigger_tact, uint8_t byte7_value) {
    memset(pkt, 0, sizeof(*pkt));
    pkt->yls_index = 1;
    pkt->command = 8;
    pkt->counter = htonl(trigger_tact);
    pkt->yps_mask_BKHO_A = 0xFF;
    ((uint8_t*)pkt)[command_byte_index] = byte7_value;
    pkt->trigger_number = htonl(trigger_tact);
}

static void build_and_send_diag_frame(uint32_t bcvm_tick, uint16_t bcvm_step, int ynp_sock_local, int send_sock_local) {
    uint8_t frame_buf[2048];
    memset(frame_buf, 0, sizeof(frame_buf));
    int offset = 0;
    FrameHeader* hdr = (FrameHeader*)(frame_buf + offset);
    hdr->magic = DIAG_FRAME_MAGIC;
    hdr->version = DIAG_FRAME_VERSION;
    hdr->bcvm_tick = bcvm_tick;
    hdr->bcvm_step = bcvm_step;
    hdr->flags = (fuse_armed ? 0x01 : 0x00);
    hdr->last_cmd_seq = last_cmd_seq_echo;
    hdr->seg_count = (ynp_valid ? 1 : 0) + (yls_valid ? 1 : 0);
    hdr->schema_version = 1;
    hdr->reserved[0] = 0;
    hdr->reserved[1] = 0;
    offset += sizeof(FrameHeader);
    SegDescriptor* segs = (SegDescriptor*)(frame_buf + offset);
    int seg_idx = 0;
    uint16_t data_offset = sizeof(FrameHeader) + hdr->seg_count * sizeof(SegDescriptor);
    if (ynp_valid) {
        segs[seg_idx].seg_type = YNP_SEG_TYPE;
        segs[seg_idx].seg_id = 240;
        segs[seg_idx].seg_health = 1;
        segs[seg_idx].seg_flags = 0;
        segs[seg_idx].seg_offset = data_offset;
        segs[seg_idx].seg_len = YNP_PACKET_SIZE;
        memcpy(frame_buf + data_offset, ynp_cache, YNP_PACKET_SIZE);
        data_offset += YNP_PACKET_SIZE;
        seg_idx++;
    }
    if (yls_valid) {
        segs[seg_idx].seg_type = YLS_BKHO_A_SEG_TYPE;
        segs[seg_idx].seg_id = 230;
        segs[seg_idx].seg_health = 1;
        segs[seg_idx].seg_flags = 0;
        segs[seg_idx].seg_offset = data_offset;
        segs[seg_idx].seg_len = YLS_PACKET_SIZE;
        memcpy(frame_buf + data_offset, yls_cache, YLS_PACKET_SIZE);
        data_offset += YLS_PACKET_SIZE;
        seg_idx++;
    }
    hdr->frame_len = data_offset;
    offset += hdr->seg_count * sizeof(SegDescriptor);
    sendto(send_sock_local, frame_buf, data_offset, 0,
           (struct sockaddr*)&kasu_addr, sizeof(kasu_addr));
    sent_to_230++;
}

static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) {
    if (no_log) { return; }
    fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u\n",
            size, data[0], data[1], data[2], data[3], data[4],
            data[5], data[6], data[7], data[8], data[9], data[10]);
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
    printf("Ожидание UDP пакета на порту %d\n", kasu_cyclogram_port);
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

    printf("yav_client v%s\n", YAV_MAIN_VERSION);

    program_start_packet = 0;
    journal_start_packet = 0;
    load_time_offset();
    log_file = fopen("log.txt", "w");
    if (!log_file) {
        fprintf(stderr, "Cannot open log.txt for writing\n");
        return 1;
    }
    setvbuf(log_file, NULL, _IONBF, 0);

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("yav_client v%s\n\n", YAV_MAIN_VERSION);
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
            printf("  -kcp, --kasu-cyclogram-port <N> Порт циклограмм КАСУ (по умолчанию %d)\n", KASU_CYCLOGRAM_PORT);
            printf("  -ltrp, --local-trigger-port <N> Порт триггера от 240 хоста (по умолчанию %d)\n", LOCAL_TRIGGER_PORT);
            printf("  -rtrp, --remote-trigger-port <N> Порт для приёма ЯНП от 240 хоста (по умолчанию %d)\n", REMOTE_TRIGGER_PORT);
            printf("  -ltap, --local-target-port <N>  Порт для приёма ЯЛС от 230 хоста (по умолчанию %d)\n", LOCAL_TARGET_PORT);
            printf("  -rtap, --remote-target-port <N> Порт отправки на 230 хост (по умолчанию %d)\n", REMOTE_TARGET_PORT);
            printf("  -kdp, --kasu-diag-port <N> Порт диагностики КАСУ (по умолчанию %d)\n", KASU_DIAG_PORT);
            printf("  -kcp, --kasu-cmd-port <N>  Порт команд КАСУ (по умолчанию %d)\n", KASU_CMD_PORT);
            printf("  -lip, --local-ip <N>      Последний октет локального IP (по умолчанию %d)\n", 246);
            printf("  -tri, --trigger-ip <IP>   IP триггера (по умолчанию %s)\n", TRIGGER_IP);
            printf("  -tai, --target-ip <IP>    IP цели (по умолчанию %s)\n", TARGET_IP);
            printf("  -kip, --kasu-ip <IP>      IP КАСУ (по умолчанию %s)\n", KASU_IP);
            printf("  -t, --time <ЧЧ:ММ:СС>    Задать текущее время и сохранить смещение\n");
            printf("\nТекущие порты:\n");
            printf("  %s: %d <-> 192.168.17.%d: %d\n", target_ip, remote_target_port, local_ip_octet, local_target_port);
            printf("  %s: %d -> 192.168.17.%d: %d\n", trigger_ip, REMOTE_TRIGGER_PORT, local_ip_octet, local_trigger_port);
            printf("  192.168.17.%d: any -> %s: %d\n", local_ip_octet, kasu_ip, kasu_diag_port);
            printf("  any: any -> 192.168.17.%d: %d\n", local_ip_octet, kasu_cyclogram_port);
            printf("  any: any -> 192.168.17.%d: %d\n", local_ip_octet, kasu_cmd_port);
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
        } else if ((strcmp(argv[i], "-kcp") == 0 || strcmp(argv[i], "--kasu-cyclogram-port") == 0) && (i + 1) < argc) {
            int val = KASU_CYCLOGRAM_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) {
                kasu_cyclogram_port = val;
            }
        } else if ((strcmp(argv[i], "-ltrp") == 0 || strcmp(argv[i], "--local-trigger-port") == 0) && (i + 1) < argc) {
            int val = LOCAL_TRIGGER_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) {
                local_trigger_port = val;
            }
        } else if ((strcmp(argv[i], "-rtrp") == 0 || strcmp(argv[i], "--remote-trigger-port") == 0) && (i + 1) < argc) {
            int val = REMOTE_TRIGGER_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) {
                local_ynp_port = val;
            }
        } else if ((strcmp(argv[i], "-ltap") == 0 || strcmp(argv[i], "--local-target-port") == 0) && (i + 1) < argc) {
            int val = LOCAL_TARGET_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) {
                local_target_port = val;
            }
        } else if ((strcmp(argv[i], "-rtap") == 0 || strcmp(argv[i], "--remote-target-port") == 0) && (i + 1) < argc) {
            int val = REMOTE_TARGET_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) {
                remote_target_port = val;
            }
        } else if ((strcmp(argv[i], "-kdp") == 0 || strcmp(argv[i], "--kasu-diag-port") == 0) && (i + 1) < argc) {
            int val = KASU_DIAG_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) {
                kasu_diag_port = val;
            }
        } else if ((strcmp(argv[i], "-kc") == 0 || strcmp(argv[i], "--kasu-cmd-port") == 0) && (i + 1) < argc) {
            int val = KASU_CMD_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) {
                kasu_cmd_port = val;
            }
        } else if ((strcmp(argv[i], "-lip") == 0 || strcmp(argv[i], "--local-ip") == 0) && (i + 1) < argc) {
            int val = 246;
            sscanf(argv[++i], "%d", &val);
            if (val >= 0 && val <= 255) {
                local_ip_octet = val;
            }
        } else if ((strcmp(argv[i], "-tri") == 0 || strcmp(argv[i], "--trigger-ip") == 0) && (i + 1) < argc) {
            strncpy(trigger_ip, argv[++i], sizeof(trigger_ip) - 1);
            trigger_ip[sizeof(trigger_ip) - 1] = '\0';
        } else if ((strcmp(argv[i], "-tai") == 0 || strcmp(argv[i], "--target-ip") == 0) && (i + 1) < argc) {
            strncpy(target_ip, argv[++i], sizeof(target_ip) - 1);
            target_ip[sizeof(target_ip) - 1] = '\0';
        } else if ((strcmp(argv[i], "-kip") == 0 || strcmp(argv[i], "--kasu-ip") == 0) && (i + 1) < argc) {
            strncpy(kasu_ip, argv[++i], sizeof(kasu_ip) - 1);
            kasu_ip[sizeof(kasu_ip) - 1] = '\0';
        } else if (strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--time") == 0) {
            if ((i + 1) < argc) {
                int h = 0, m = 0, s = 0;
                if (sscanf(argv[++i], "%d:%d:%d", &h, &m, &s) == 3 && h >= 0 && h < 24 && m >= 0 && m < 60 && s >= 0 && s < 60) {
                    pending_target_sec = h * 3600 + m * 60 + s;
                    time_offset_sec = 0;
                    printf("Целевое время %02d:%02d:%02d, ожидание первого пакета для привязки\n", h, m, s);
                }
            }
        } else {
            fprintf(stderr, "Неизвестная опция: %s\n", argv[i]);
            fclose(log_file);
            return 1;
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

    printf("%s: %d <-> 192.168.17.%d: %d\n", target_ip, remote_target_port, local_ip_octet, local_target_port);
    printf("%s: %d -> 192.168.17.%d: %d\n", trigger_ip, REMOTE_TRIGGER_PORT, local_ip_octet, local_trigger_port);
    printf("192.168.17.%d: any -> %s: %d\n", local_ip_octet, kasu_ip, kasu_diag_port);
    printf("any: any -> 192.168.17.%d: %d\n", local_ip_octet, kasu_cyclogram_port);
    printf("any: any -> 192.168.17.%d: %d\n", local_ip_octet, kasu_cmd_port);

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
    trigger_addr.sin_port = htons(local_trigger_port);
    trigger_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", local_trigger_port);
        close(recv_sock);
        return 1;
    }

    send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) {
        fprintf(stderr, "send socket() failed\n");
        close(recv_sock);
        return 1;
    }

    {
        struct sockaddr_in send_addr;
        memset(&send_addr, 0, sizeof(send_addr));
        send_addr.sin_family = AF_INET;
        send_addr.sin_port = htons(local_target_port);
        send_addr.sin_addr.s_addr = INADDR_ANY;
        if (bind(send_sock, (struct sockaddr*)&send_addr, sizeof(send_addr)) < 0) {
            fprintf(stderr, "bind() failed on port %d\n", local_target_port);
            close(recv_sock);
            close(send_sock);
            return 1;
        }
    }

    ynp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (ynp_sock < 0) {
        fprintf(stderr, "ynp socket() failed\n");
        close(recv_sock);
        close(send_sock);
        return 1;
    }

    

    kasu_cmd_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (kasu_cmd_sock < 0) {
        fprintf(stderr, "kasu_cmd socket() failed\n");
        close(recv_sock);
        close(send_sock);
        close(ynp_sock);
        return 1;
    }

    struct sockaddr_in kasu_cmd_addr;
    memset(&kasu_cmd_addr, 0, sizeof(kasu_cmd_addr));
    kasu_cmd_addr.sin_family = AF_INET;
    kasu_cmd_addr.sin_port = htons(kasu_cmd_port);
    kasu_cmd_addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(kasu_cmd_sock, (struct sockaddr*)&kasu_cmd_addr, sizeof(kasu_cmd_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", kasu_cmd_port);
        close(recv_sock);
        close(send_sock);
        close(ynp_sock);
        close(kasu_cmd_sock);
        return 1;
    }

    memset(&kasu_addr, 0, sizeof(kasu_addr));
    kasu_addr.sin_family = AF_INET;
    kasu_addr.sin_port = htons(kasu_diag_port);
    inet_pton(AF_INET, kasu_ip, &kasu_addr.sin_addr);

    memset(&target_remote_addr, 0, sizeof(target_remote_addr));
    target_remote_addr.sin_family = AF_INET;
    target_remote_addr.sin_port = htons(remote_target_port);
    inet_pton(AF_INET, target_ip, &target_remote_addr.sin_addr);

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
        control_addr.sin_port = htons(kasu_cyclogram_port);
        control_addr.sin_addr.s_addr = INADDR_ANY;
        if (bind(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
            fprintf(stderr, "bind() failed on port %d\n", kasu_cyclogram_port);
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

    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    int nfds = 4 + (tftp_sock >= 0 ? 1 : 0);
    struct pollfd fds[5];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;
    fds[1].events = POLLIN;
    fds[2].fd = kasu_cmd_sock;
    fds[2].events = POLLIN;
    fds[3].fd = control_sock;
    fds[3].events = POLLIN;
    if (tftp_sock >= 0) {
        int tftp_idx = 4;
        fds[tftp_idx].fd = tftp_sock;
        fds[tftp_idx].events = POLLIN;
    }

    fprintf(log_file, "%s: %d <-> 192.168.17.%d: %d\n", target_ip, remote_target_port, local_ip_octet, local_target_port);
    fprintf(log_file, "%s: %d -> 192.168.17.%d: %d\n", trigger_ip, REMOTE_TRIGGER_PORT, local_ip_octet, local_trigger_port);
    fprintf(log_file, "192.168.17.%d: any -> %s: %d\n", local_ip_octet, kasu_ip, kasu_diag_port);
    fprintf(log_file, "any: any -> 192.168.17.%d: %d\n", local_ip_octet, kasu_cyclogram_port);
    fprintf(log_file, "any: any -> 192.168.17.%d: %d\n", local_ip_octet, kasu_cmd_port);

    uint32_t trigger_counter = 0;
    struct YVToYLSPacket last_response_pkt;
    int has_last_pkt = 0;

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

        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) {
            uint32_t lost = sent_to_230 - received_from_230;
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n",
                   sent_to_230, received_from_230, lost,
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f);
            last_loss_print = packet_counter;
        }

        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) {
            uint32_t lost = sent_to_230 - received_from_230;
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n",
                   sent_to_230, received_from_230, lost,
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f);
            last_loss_print = packet_counter;
        }

        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) {
            uint32_t lost = sent_to_230 - received_from_230;
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n",
                   sent_to_230, received_from_230, lost,
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f);
            last_loss_print = packet_counter;
        }

        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) {
            uint32_t lost = sent_to_230 - received_from_230;
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n",
                   sent_to_230, received_from_230, lost,
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f);
            last_loss_print = packet_counter;
        }

        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) {
            uint32_t lost = sent_to_230 - received_from_230;
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n",
                   sent_to_230, received_from_230, lost,
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f);
            last_loss_print = packet_counter;
        }

        if (countdown_mode && (packet_counter - last_countdown_print) >= 100) {
            print_countdown();
            last_countdown_print = packet_counter;
        }

        if (flight_countdown_mode && (packet_counter - last_countdown_print) >= 100) {
            if (timecode_active && active_timecode_count == 0 && current_timecode_index + 1 >= timecode_count) {
                flight_countdown_mode = 0;
            } else {
                print_flight_countdown();
            }
            last_countdown_print = packet_counter;
        }

        int ret = poll(fds, nfds, 10);
        if (ret < 0) continue;

        if (timecode_active) {
            if (debug_mode && (packet_counter - last_debug_print) >= 100) {
                printf("[DEBUG] elapsed_packets=%d, index=%d", timecode_elapsed_packets, current_timecode_index);
                if (current_timecode_index >= 0) {
                    printf(", tc=%s (%d packets)", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms);
                }
                printf("\n");
                last_debug_print = packet_counter;
            }
            if (debug_full) {
                int tick = packet_counter % 4;
                if (tick != last_debug_byte7_tick) {
                    int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
                    printf("[DEBUG-FULL] packet=%u elapsed=%d packets byte7=0x%02X, count=%d",
                           packet_counter, elapsed,
                           calc_active_byte7(), active_timecode_count);
                    for (int ai = 0; ai < active_timecode_count; ai++) {
                        printf(" | %s:0x%02X:%dpackets", active_timecodes[ai].name, active_timecodes[ai].byte7, active_timecodes[ai].lifetime_packets);
                    }
                    printf("\n");
                    last_debug_byte7_tick = tick;
                }
            }
        }

        if (fds[0].revents & POLLIN) {
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) { continue; }

            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));

            if (strcmp(from_ip, trigger_ip) != 0) { continue; }

            if (recvd >= 100) {
                trigger_skip_counter++;
                if (trigger_skip_counter < (uint32_t)trigger_skip_count) { continue; }
                trigger_skip_counter = 0;
                packet_counter++;
                log_packet_received();
                update_active_timecodes();
                if (timecode_active) {
                    int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
                    process_timecodes(elapsed);
                }
            }

            if (recvd < 4) { continue; }

            uint32_t trigger_tact = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) | ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24);
            current_trigger_tact = trigger_tact;

            if (prev_trigger_tact > 0 && trigger_tact < prev_trigger_tact && (prev_trigger_tact - trigger_tact) > UINT32_MAX / 2) {
                overflow_compensation += (int32_t)((uint64_t)UINT32_MAX / 100) + 1;
            }
            prev_trigger_tact = trigger_tact;

            if (pending_target_sec >= 0) {
                int64_t abs_sec = (int64_t)(trigger_tact / 100) + overflow_compensation;
                time_offset_sec = (int32_t)(pending_target_sec - (abs_sec % 86400));
                pending_target_sec = -1;
                save_time_offset();
            }

            trigger_counter++;

            if (send_enabled) {
                uint8_t byte7_value = calc_active_byte7();
                struct YVToYLSPacket led_pkt;
                fill_response_packet(&led_pkt, trigger_tact, byte7_value);
                sendto(send_sock, &led_pkt, sizeof(led_pkt), 0,
                       (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
                build_and_send_diag_frame(trigger_tact, 0, ynp_sock, send_sock);
            }
        }

        if (fds[1].revents & POLLIN) {
            ssize_t recvd = recvfrom(send_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd >= YLS_PACKET_SIZE) {
                memcpy(yls_cache, buffer, YLS_PACKET_SIZE);
                yls_valid = 1;
                received_from_230++;
            }
        }

        if (fds[2].revents & POLLIN) {
            ssize_t recvd = recvfrom(kasu_cmd_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd >= (ssize_t)sizeof(CmdFrame)) {
                CmdFrame* cmd = (CmdFrame*)buffer;
                if (cmd->magic == CMD_FRAME_MAGIC && cmd->version == CMD_FRAME_VERSION) {
                    if (cmd->cmd_seq != prev_cmd_seq) {
                        prev_cmd_seq = cmd->cmd_seq;
                        fuse_armed = (cmd->desired_fuse == 0) ? 1 : 0;
                        last_cmd_seq_echo = cmd->cmd_seq;
                    }
                }
            }
        }

        if (fds[3].revents & POLLIN) {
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
                            has_last_pkt = 0;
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
                        has_last_pkt = 0;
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

        if (tftp_sock >= 0) {
            int tftp_idx = 4;
            if (fds[tftp_idx].revents & POLLIN) {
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

                memset(tftp_buf, 0, sizeof(tftp_buf));
                memset(&tftp_client, 0, sizeof(tftp_client));
                tftp_client_len = sizeof(tftp_client);

                int tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0,
                                     (struct sockaddr*)&tftp_client, &tftp_client_len);
                if (tftp_n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) continue;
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

                printf("TFTP: '%s' опкод=%d от %s:%d\n",
                       tftp_filename, tftp_op,
                       inet_ntoa(tftp_client.sin_addr), ntohs(tftp_client.sin_port));
                fprintf(log_file, "TFTP: '%s' опкод=%d от %s:%d\n",
                        tftp_filename, tftp_op,
                        inet_ntoa(tftp_client.sin_addr), ntohs(tftp_client.sin_port));
                fflush(log_file);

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
                    printf("TFTP: ACK0 отправлен\n");
                    fprintf(log_file, "TFTP: ACK0 отправлен\n");
                    fflush(log_file);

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
                                                        has_last_pkt = 0;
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
                                                    has_last_pkt = 0;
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
        }
    }

    printf("Отправлено на %s: %u, принято от %s: %u\n",
           kasu_ip, sent_to_230, target_ip, received_from_230);
    fprintf(log_file, "Отправлено на %s: %u, принято от %s: %u\n",
            kasu_ip, sent_to_230, target_ip, received_from_230);
    fclose(log_file);
    close(recv_sock);
    close(send_sock);
    close(kasu_cmd_sock);
    close(control_sock);
    if (tftp_sock >= 0) { close(tftp_sock); }
    return 0;
}