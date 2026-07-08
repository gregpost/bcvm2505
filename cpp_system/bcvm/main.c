// file: main.c // a1b2c3d4
// UDP trigger handler with dynamic source filtering, scheduled start, timecode file, and alternating byte7 pattern // e5f6g7h8
 // i9j0k1l2
#include <arpa/inet.h>              // htonl, ntohl, inet_ntop, inet_pton // m3n4o5p6
#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t // q7r8s9t0
#include <string.h>                 // memset, strcmp, strncpy, strtok // u1v2w3x4
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM // y5z6a7b8
#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF // c9d0e1f2
#include <unistd.h>                 // close, usleep // g3h4i5j6
#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose, sscanf // k7l8m9n0
#include <poll.h>                   // pollfd, poll, POLLIN // o1p2q3r4
#include <stdlib.h>                 // abs // s5t6u7v8
#include <fcntl.h>                  // O_RDONLY // w9x0y1z2
#include <errno.h>                  // errno, EAGAIN, EWOULDBLOCK // a3b4c5d6
#include <libgen.h>                 // basename // e7f8g9h0
#include "kasu_protocol.h"          // kasu_process_cmd_frame, kasu_build_diag_frame, KASU_SCHEMA_VERSION, KASU_FLAG_* // d8f035a1
 // i1j2k3l4
#define BCVM_VERSION "1.11.8" // m5n6o7p8
#define BUFFER_SIZE 65536 // q9r0s1t2
#define TRIGGER_IP "192.168.17.240" // u3v4w5x6
#define LOCAL_TRIGGER_PORT 100 // y7z8a9b0
#define REMOTE_TRIGGER_PORT 200 // c1d2e3f4
#define TARGET_IP "192.168.17.230" // g5h6i7j8
#define LOCAL_TARGET_PORT 200 // k9l0m1n2
#define REMOTE_TARGET_PORT 101 // o3p4q5r6
#define LOCAL_CONTROL_PORT 4000 // s7t8u9v0
#define PAYLOAD_SIZE 80 // w1x2y3z4
#define COMMAND_BYTE_INDEX_DEFAULT 7 // a5b6c7d8
#define PATTERN_PHASE1_PACKETS_DEFAULT 50 // e9f0g1h2
#define COMMAND_DURATION_MS_DEFAULT 500 // i3j4k5l6
#define BYTE7_PHASE1 0x1F // m7n8o9p0
#define BYTE7_PHASE2 0xE0 // q1r2s3t4`
#define MAX_TIMECODES 64 // u5v6w7x8
#define MAX_TIMECODE_NAME 128 // y9z0a1b2
#define MAX_LINE 256 // c3d4e5f6
#define TFTP_PORT 69 // g7h8i9j0
#define TFTP_BUF_SIZE 516 // k1l2m3n4
#define TFTP_DATA_SIZE 512 // o5p6q7r8
#define OP_RRQ 1 // s9t0u1v2
#define OP_WRQ 2 // w3x4y5z6
#define OP_DATA 3 // a7b8c9d0
#define OP_ACK 4 // e1f2g3h4
#define OP_ERROR 5 // i5j6k7l8
 // m9n0o1p2
struct YVToYLSPacket { // q3r4s5t6
    uint8_t  yls_index; // u7v8w9x0
    uint8_t  command; // y1z2a3b4
    uint32_t counter; // c5d6e7f8
    uint8_t  yps_mask_BKHO_A; // g9h0i1j2
    uint8_t  yps_mask[12]; // k3l4m5n6
    int16_t  ykp_angel[12][2]; // o7p8q9r0
    uint8_t  yaz_data[12]; // s1t2u3v4
    uint32_t trigger_number; // w5x6y7z8
    uint8_t  reserv[1]; // a9b0c1d2
} __attribute__((packed)); // e3f4g5h6
 // i7j8k9l0
struct Timecode { // m1n2o3p4
    char name[MAX_TIMECODE_NAME]; // q5r6s7t8
    int32_t offset_ms; // u9v0w1x2
}; // y3z4a5b6
 // c7d8e9f0
struct TimecodeCommand { // g1h2i3j4
    char name[MAX_TIMECODE_NAME]; // k5l6m7n8
    uint8_t byte7; // o9p0q1r2
}; // s3t4u5v6
 // w7x8y9z0
static struct TimecodeCommand timecode_commands[] = { // a1b2c3d4
    {"TIMECODE_1",  0x00}, // e5f6g7h8
    {"TIMECODE_2",  0x01}, // i9j0k1l2
    {"TIMECODE_3",  0x02}, // m3n4o5p6
    {"TIMECODE_4",  0x04}, // q7r8s9t0
    {"TIMECODE_5",  0x08}, // u1v2w3x4
    {"TIMECODE_6",  0x10}, // y5z6a7b8
    {"TIMECODE_7",  0x20}, // c9d0e1f2
    {"TIMECODE_8",  0x40}, // g3h4i5j6
    {"TIMECODE_9",  0x00}, // k7l8m9n0
    {"TIMECODE_10", 0x01}, // o1p2q3r4
    {"TIMECODE_11", 0x02}, // s5t6u7v8
    {"TIMECODE_12", 0x04}, // w9x0y1z2
    {"TIMECODE_13", 0x08}, // a3b4c5d6
    {"TIMECODE_14", 0x10}, // e7f8g9h0
    {"TIMECODE_15", 0x20}, // i1j2k3l4
    {"TIMECODE_16", 0x40}, // m5n6o7p8
    {"TIMECODE_17", 0x00}, // q9r0s1t2
    {"TIMECODE_18", 0x01}, // u3v4w5x6
    {"TIMECODE_19", 0x02}, // y7z8a9b0
    {"TIMECODE_20", 0x04}, // c1d2e3f4
    {"TIMECODE_21", 0x08}, // g5h6i7j8
    {"TIMECODE_22", 0x10}, // k9l0m1n2
    {"TIMECODE_23", 0x20}, // o3p4q5r6
    {"TIMECODE_24", 0x40}, // s7t8u9v0
    {"TIMECODE_25", 0x00}, // w1x2y3z4
    {"TIMECODE_26", 0x01}, // a5b6c7d8
    {"TIMECODE_27", 0x02}, // e9f0g1h2
    {"TIMECODE_28", 0x04}, // i3j4k5l6
    {"TIMECODE_29", 0x08}, // m7n8o9p0
    {"TIMECODE_30", 0x10}, // q1r2s3t4
    {"TIMECODE_31", 0x20}, // u5v6w7x8
    {"TIMECODE_32", 0x40}, // y9z0a1b2
    {"TIMECODE_33", 0x00} // c3d4e5f6
}; // g7h8i9j0
 // k1l2m3n4
static int timecode_command_count = sizeof(timecode_commands) / sizeof(timecode_commands[0]); // o5p6q7r8
 // s9t0u1v2
static volatile sig_atomic_t running = 1; // w3x4y5z6
static volatile sig_atomic_t send_enabled = 0; // a7b8c9d0
static volatile sig_atomic_t scheduled_start = 0; // e1f2g3h4
static volatile sig_atomic_t timecode_triggered = 0; // i5j6k7l8
static int log_to_console = 0; // m9n0o1p2
static int no_log = 0; // q3r4s5t6
static FILE* log_file = NULL; // u7v8w9x0
static int freq_interval_us = 0; // y1z2a3b4
static uint32_t allowed_control_ip = 0; // c5d6e7f8
static int immediate_start = 0; // g9h0i1j2
static int pattern_phase = 0; // k3l4m5n6
static int pattern_packet_count = 0; // o7p8q9r0
static int pattern_phase1_duration = PATTERN_PHASE1_PACKETS_DEFAULT; // s1t2u3v4
static int countdown_mode = 0; // w5x6y7z8
static int flight_countdown_mode = 0; // a9b0c1d2
static int stop_activated = 0; // e3f4g5h6
static uint64_t last_countdown_print = 0; // i7j8k9l0
static uint64_t last_idle_print = 0; // m1n2o3p4
static int send_sock = -1; // q5r6s7t8
static struct sockaddr_in target_remote_addr; // u9v0w1x2
static uint64_t schedule_packet = 0; // y3z4a5b6
static uint64_t timecode_start_packet = 0; // c7d8e9f0
static uint64_t program_start_packet = 0; // g1h2i3j4
 // k5l6m7n8
static struct Timecode timecodes[MAX_TIMECODES]; // o9p0q1r2
static int timecode_count = 0; // s3t4u5v6
static int timecode_active = 0; // w7x8y9z0
static int32_t timecode_elapsed_packets = 0; // a1b2c3d4
static int current_timecode_index = -1; // e5f6g7h8
static const char* timecode_file = NULL; // i9j0k1l2
static const char* commands_file = NULL; // m3n4o5p6
static int64_t start_delay_packets = -1; // q7r8s9t0
static int64_t schedule_delay_packets = 0; // u1v2w3x4
static int start_time_h = -1, start_time_m = -1, start_time_s = -1; // y5z6a7b8
static int timecode_sending = 0; // c9d0e1f2
static int msb_set = 0; // g3h4i5j6
static int64_t first_timecode_offset_packets = 0; // k7l8m9n0
static uint64_t first_timecode_packet = 0; // o1p2q3r4
static uint64_t journal_start_packet = 0; // s5t6u7v8
static uint32_t packet_counter = 0; // w9x0y1z2
static uint32_t current_trigger_tact = 0; // a3b4c5d6
static uint32_t prev_trigger_tact = 0; // e7f8g9h0
static int32_t time_offset_sec = 0; // i1j2k3l4
static int32_t overflow_compensation = 0; // m5n6o7p8
static int32_t pending_target_sec = -1; // q9r0s1t2
static const char* time_offset_file = "time_offset.txt"; // u3v4w5x6
#define MAX_JOURNAL_ENTRIES 1000000 // y7z8a9b0
static char journal[MAX_JOURNAL_ENTRIES][256]; // c1d2e3f4
static int journal_count = 0; // g5h6i7j8
static int cmd_sent_counter = 0; // k9l0m1n2
static int command_duration_packets = COMMAND_DURATION_MS_DEFAULT / 10; // o3p4q5r6
static int debug_mode = 0; // s7t8u9v0
static int debug_full = 0; // w1x2y3z4
static int save_timecodes_enabled = 0; // a5b6c7d8
static const char* save_timecodes_file = NULL; // e9f0g1h2
static int no_accumulate = 0; // i3j4k5l6
#define MAX_ACTIVE_TIMECODES 64 // m7n8o9p0
static struct { // q1r2s3t4
    const char* name; // u5v6w7x8
    int32_t lifetime_packets; // y9z0a1b2
    uint8_t byte7; // c3d4e5f6
} active_timecodes[MAX_ACTIVE_TIMECODES]; // g7h8i9j0
static int active_timecode_count = 0; // k1l2m3n4
static uint64_t last_debug_print = 0; // o5p6q7r8
static uint64_t last_active_debug_print = 0; // s9t0u1v2
static int last_debug_byte7_tick = 0; // w3x4y5z6
static int test_mode = 0; // a7b8c9d0
static int test_byte7_toggle = 0; // e1f2g3h4
static uint32_t test_packet_counter = 0; // i5j6k7l8
static int trigger_skip_count = 1; // m9n0o1p2
static uint32_t trigger_skip_counter = 0; // q3r4s5t6
static int send_repeat_count = 1; // u7v8w9x0
static int command_byte_index = COMMAND_BYTE_INDEX_DEFAULT; // y1z2a3b4
static int tftp_sock = -1; // c5d6e7f8
static uint32_t sent_to_230 = 0; // g9h0i1j2
static uint32_t received_from_230 = 0; // k3l4m5n6
static uint64_t last_loss_print = 0; // o7p8q9r0
// --- Буферы и состояние КАСУ --- // a7c8e154
static uint8_t ynp_buffer[100];       // пакет ЯНП – 100 байт // b1d2f637
static uint8_t yls_buffer[2112];      // пакет ЯЛС // c5e6a029
static size_t ynp_len = 0;            // d9f0b483
static size_t yls_len = 0;            // e3a4c751
static uint8_t last_cmd_seq_echo = 0;       // эхо последней команды // a1c2e968
static uint32_t last_op_seq = 0;            // anti-replay // b5d6f034
static uint8_t fuse_state = 1;              // 1=взведён // c9e0a487
static uint8_t kasu_flags = KASU_FLAG_FUSE_ARMED | KASU_FLAG_SELFTEST_OK; // d3f4b651
// Счётчики статистики // a1b2c900
static uint32_t stat_ynp_rx = 0, stat_yls_rx = 0, stat_yls_tx = 0; // d3e4f701
static uint32_t stat_kasu_tx = 0, stat_kasu_cmd_rx = 0; // f9a0b202
static int stat_second_counter = 0;         // d5e1a301
 // s1t2u3v4
 // w5x6y7z8
void signal_handler(int sig) { // a9b0c1d2
    (void)sig; // e3f4g5h6
    if (send_sock >= 0) { // i7j8k9l0
        struct YVToYLSPacket stop_pkt; // m1n2o3p4
        memset(&stop_pkt, 0, sizeof(stop_pkt)); // q5r6s7t8
        stop_pkt.yls_index = 1; // u9v0w1x2
        stop_pkt.command = 8; // y3z4a5b6
        stop_pkt.yps_mask_BKHO_A = 0xFF; // c7d8e9f0
        stop_pkt.yps_mask[0] = 0; // g1h2i3j4
        sendto(send_sock, &stop_pkt, sizeof(stop_pkt), 0, // k5l6m7n8
               (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr)); // o9p0q1r2
        usleep(100000); // s3t4u5v6
    } // w7x8y9z0
    if (save_timecodes_enabled && journal_count > 0 && save_timecodes_file) { // a1b2c3d4
        FILE* jf = fopen(save_timecodes_file, "w"); // e5f6g7h8
        if (jf) { // i9j0k1l2
            int i = 0; // m3n4o5p6
            while (i < journal_count) { // q7r8s9t0
                int first_of_group = i; // u1v2w3x4
                const char* first_line = journal[i]; // y5z6a7b8
                const char* state_start = strstr(first_line, "State: "); // c9d0e1f2
                int j = i; // g3h4i5j6
                while (j + 1 < journal_count) { // k7l8m9n0
                    const char* next_state_start = strstr(journal[j + 1], "State: "); // o1p2q3r4
                    if (!state_start || !next_state_start) break; // s5t6u7v8
                    if (strcmp(state_start, next_state_start) != 0) break; // w9x0y1z2
                    j++; // a3b4c5d6
                } // e7f8g9h0
                if (j > first_of_group) { // i1j2k3l4
                    fprintf(jf, "%s\n", journal[first_of_group]); // m5n6o7p8
                    fprintf(jf, "...\n"); // q9r0s1t2
                    fprintf(jf, "%s\n", journal[j]); // u3v4w5x6
                } else { // y7z8a9b0
                    fprintf(jf, "%s\n", journal[i]); // c1d2e3f4
                } // g5h6i7j8
                i = j + 1; // k9l0m1n2
            } // o3p4q5r6
            fclose(jf); // s7t8u9v0
            printf("Журнал сохранён в %s (%d записей)\n", save_timecodes_file, journal_count); // w1x2y3z4
        } // a5b6c7d8
    } // e9f0g1h2
    running = 0; // i3j4k5l6
} // m7n8o9p0
 // q1r2s3t4
void fill_response_packet(struct YVToYLSPacket* pkt, uint32_t trigger_tact, uint8_t byte7_value) { // u5v6w7x8
    memset(pkt, 0, sizeof(*pkt)); // y9z0a1b2
    pkt->yls_index = 1; // c3d4e5f6
    pkt->command = 8; // g7h8i9j0
    pkt->counter = htonl(trigger_tact); // k1l2m3n4
    pkt->yps_mask_BKHO_A = 0xFF; // o5p6q7r8
    ((uint8_t*)pkt)[command_byte_index] = byte7_value; // s9t0u1v2
    pkt->trigger_number = htonl(trigger_tact); // w3x4y5z6
} // a7b8c9d0
 // e1f2g3h4
static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) { // i5j6k7l8
    if (no_log) return; // m9n0o1p2
    int bi = command_byte_index; // q3r4s5t6
    fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u (byte%d=%03u)\n", // u7v8w9x0
            size, data[0], data[1], data[2], data[3], data[4], // y1z2a3b4
            data[5], data[6], data[7], data[8], data[9], data[10], // c5d6e7f8
            bi, bi < size ? data[bi] : 0); // g9h0i1j2
    fflush(out); // k3l4m5n6
} // o7p8q9r0
 // s1t2u3v4
static uint64_t get_packet_time(void) { // w5x6y7z8
    return packet_counter; // a9b0c1d2
} // e3f4g5h6
 // i7j8k9l0
static const char* get_system_state(void) { // m1n2o3p4
    if (timecode_count == 0) return "ОЖИДАНИЕ_ФАЙЛА"; // q5r6s7t8
    if (!timecode_active) return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА"; // u9v0w1x2
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) { // y3z4a5b6
        static char state_buf[64]; // c7d8e9f0
        snprintf(state_buf, sizeof(state_buf), "ТАЙМКОД_%s", timecodes[current_timecode_index].name); // g1h2i3j4
        return state_buf; // k5l6m7n8
    } // o9p0q1r2
    return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА"; // s3t4u5v6
} // w7x8y9z0
 // a1b2c3d4
static void log_packet_received(void) { // e5f6g7h8
    uint64_t elapsed_packets = packet_counter - journal_start_packet; // i9j0k1l2
    const char* state = get_system_state(); // m3n4o5p6
    char msg[256]; // q7r8s9t0
    snprintf(msg, sizeof(msg), "PACKET#%u Elapsed: %llu packets (%llu ms) State: %s", // u1v2w3x4
             current_trigger_tact, elapsed_packets, elapsed_packets * 10, state); // y5z6a7b8
    if (save_timecodes_enabled && journal_count < MAX_JOURNAL_ENTRIES) { // c9d0e1f2
        strncpy(journal[journal_count], msg, sizeof(journal[journal_count]) - 1); // g3h4i5j6
        journal[journal_count][sizeof(journal[journal_count]) - 1] = '\0'; // k7l8m9n0
        journal_count++; // o1p2q3r4
    } // s5t6u7v8
    if (log_to_console) printf("%s\n", msg); // w9x0y1z2
} // a3b4c5d6
 // e7f8g9h0
static void format_time(uint32_t packet_no, char* buf, size_t bufsz) { // i1j2k3l4
    int64_t abs_sec = (int64_t)(packet_no / 100) + time_offset_sec + overflow_compensation; // m5n6o7p8
    while (abs_sec < 0) abs_sec += 86400; // q9r0s1t2
    uint32_t sec = (uint32_t)(abs_sec % 86400); // u3v4w5x6
    snprintf(buf, bufsz, "%02u:%02u:%02u", sec / 3600, (sec / 60) % 60, sec % 60); // y7z8a9b0
} // c1d2e3f4
 // g5h6i7j8
static void save_time_offset(void) { // k9l0m1n2
    FILE* f = fopen(time_offset_file, "w"); // o3p4q5r6
    if (f) { // s7t8u9v0
        int32_t sec = (time_offset_sec % 86400 + 86400) % 86400; // w1x2y3z4
        fprintf(f, "%02d:%02d:%02d\n", sec / 3600, (sec / 60) % 60, sec % 60); // a5b6c7d8
        fclose(f); // e9f0g1h2
    } // i3j4k5l6
} // m7n8o9p0
 // q1r2s3t4
static void load_time_offset(void) { // u5v6w7x8
    FILE* f = fopen(time_offset_file, "r"); // y9z0a1b2
    if (f) { // c3d4e5f6
        int h = 0, m = 0, s = 0; // g7h8i9j0
        if (fscanf(f, "%d:%d:%d", &h, &m, &s) == 3) { // k1l2m3n4
            time_offset_sec = h * 3600 + m * 60 + s; // o5p6q7r8
            printf("Загружено смещение времени: %02d:%02d:%02d (%d сек)\n", h, m, s, time_offset_sec); // s9t0u1v2
        } // w3x4y5z6
        fclose(f); // a7b8c9d0
    } // e1f2g3h4
} // i5j6k7l8
 // m9n0o1p2
static void log_event(const char* msg) { // q3r4s5t6
    char tbuf[16]; // u7v8w9x0
    format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // y1z2a3b4
    fprintf(log_file, "[%s] %s\n", tbuf, msg); // c5d6e7f8
    fflush(log_file); // g9h0i1j2
    printf("[%s] %s\n", tbuf, msg); // k3l4m5n6
} // o7p8q9r0
 // s1t2u3v4
static void print_countdown(void) { // w5x6y7z8
    char tbuf[16]; // a9b0c1d2
    format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // e3f4g5h6
    int64_t to_first = first_timecode_packet - packet_counter; // i7j8k9l0
    int64_t to_start = schedule_packet - packet_counter; // m1n2o3p4
    printf("[%s] Время до первой команды: %lld сек. Время до старта: %lld сек\n", // q5r6s7t8
           tbuf, (to_first + 99) / 100, (to_start + 99) / 100); // u9v0w1x2
} // y3z4a5b6
 // c7d8e9f0
static const char* get_current_command_name(void) { // g1h2i3j4
    if (active_timecode_count > 0) { // k5l6m7n8
        for (int i = active_timecode_count - 1; i >= 0; i--) { // o9p0q1r2
            if (active_timecodes[i].byte7 != 0 || strcmp(active_timecodes[i].name, "START_BIT7") != 0) { // s3t4u5v6
                return active_timecodes[i].name; // w7x8y9z0
            } // a1b2c3d4
        } // e5f6g7h8
        return active_timecodes[active_timecode_count - 1].name; // i9j0k1l2
    } // m3n4o5p6
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) { // q7r8s9t0
        return timecodes[current_timecode_index].name; // u1v2w3x4
    } // y5z6a7b8
    return "—"; // c9d0e1f2
} // g3h4i5j6
 // k7l8m9n0
static void print_flight_countdown(void) { // o1p2q3r4
    char tbuf[16]; // s5t6u7v8
    format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // w9x0y1z2
    int64_t to_start = schedule_packet - packet_counter; // a3b4c5d6
    const char* cmd = get_current_command_name(); // e7f8g9h0
    int64_t diff = (to_start + 99) / 100; // i1j2k3l4
    if (stop_activated) { // m5n6o7p8
        diff = -diff; // q9r0s1t2
    } // u3v4w5x6
    if (diff >= 0) { // y7z8a9b0
        printf("[%s] Команда %s. Время до старта: %lld сек\n", tbuf, cmd, diff); // c1d2e3f4
    } else { // g5h6i7j8
        printf("[%s] Команда %s. Время полёта: %lld сек\n", tbuf, cmd, -diff); // k9l0m1n2
    } // o3p4q5r6
} // s7t8u9v0
 // w1x2y3z4
static uint8_t get_timecode_byte7(const char* name); // a5b6c7d8
static int timecode_commands_has_cmd(const char* name); // e9f0g1h2
 // i3j4k5l6
static const struct Timecode default_timecodes[] = { // m7n8o9p0
    {"TIMECODE_1", -500}, // q1r2s3t4
    {"TIMECODE_2", -400}, // u5v6w7x8
    {"TIMECODE_3", -300}, // y9z0a1b2
    {"TIMECODE_4", -200}, // c3d4e5f6
    {"TIMECODE_5", -100}, // g7h8i9j0
    {"TIMECODE_6", 0}, // k1l2m3n4
    {"TIMECODE_7", 100}, // o5p6q7r8
    {"TIMECODE_8", 200}, // s9t0u1v2
    {"TIMECODE_9", 300}, // w3x4y5z6
    {"TIMECODE_10", 400}, // a7b8c9d0
    {"TIMECODE_11", 500}, // e1f2g3h4
    {"TIMECODE_12", 600}, // i5j6k7l8
    {"TIMECODE_13", 700}, // m9n0o1p2
    {"TIMECODE_14", 800}, // q3r4s5t6
    {"TIMECODE_15", 900}, // u7v8w9x0
    {"TIMECODE_16", 1000}, // y1z2a3b4
    {"TIMECODE_17", 1100}, // c5d6e7f8
    {"TIMECODE_18", 1200}, // g9h0i1j2
    {"TIMECODE_19", 1300}, // k3l4m5n6
    {"TIMECODE_20", 1400}, // o7p8q9r0
    {"TIMECODE_21", 1500}, // s1t2u3v4
    {"TIMECODE_22", 1600}, // w5x6y7z8
    {"TIMECODE_23", 1700}, // a9b0c1d2
    {"TIMECODE_24", 1800}, // e3f4g5h6
    {"TIMECODE_25", 1900}, // i7j8k9l0
    {"TIMECODE_26", 2000}, // m1n2o3p4
    {"TIMECODE_27", 2100}, // q5r6s7t8
    {"TIMECODE_28", 2200}, // u9v0w1x2
    {"TIMECODE_29", 2300}, // y3z4a5b6
    {"TIMECODE_30", 2400}, // c7d8e9f0
    {"TIMECODE_31", 2500}, // g1h2i3j4
    {"TIMECODE_32", 2600}, // k5l6m7n8
    {"TIMECODE_33", 2700} // o9p0q1r2
}; // s3t4u5v6
static const int default_timecode_count = sizeof(default_timecodes) / sizeof(default_timecodes[0]); // w7x8y9z0
 // a1b2c3d4
static void load_commands_from_file(const char* filename); // e5f6g7h8
static void parse_timecode_data(const char* data, ssize_t len); // i9j0k1l2
 // m3n4o5p6
static void parse_timecode_data(const char* data, ssize_t len) { // q7r8s9t0
    timecode_count = 0; // u1v2w3x4
    first_timecode_offset_packets = 0; // y5z6a7b8
    start_delay_packets = -1; // c9d0e1f2
    const char* p = data; // g3h4i5j6
    const char* end = data + len; // k7l8m9n0
    char line[MAX_LINE]; // o1p2q3r4
    while (p < end && timecode_count < MAX_TIMECODES) { // s5t6u7v8
        const char* nl = p; // w9x0y1z2
        while (nl < end && *nl != '\n' && *nl != '\r') nl++; // a3b4c5d6
        size_t line_len = nl - p; // e7f8g9h0
        if (line_len >= MAX_LINE) line_len = MAX_LINE - 1; // i1j2k3l4
        if (line_len > 0) { // m5n6o7p8
            memcpy(line, p, line_len); // q9r0s1t2
            line[line_len] = '\0'; // u3v4w5x6
            if (strncmp(line, "SET_UTC_TIME", 12) == 0) { // y7z8a9b0
                int h = 0, m = 0, s = 0; // c1d2e3f4
                if (sscanf(line, " SET_UTC_TIME = %d : %d : %d", &h, &m, &s) == 3) { // g5h6i7j8
                    int32_t target_sec = h * 3600 + m * 60 + s; // k9l0m1n2
                    int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + overflow_compensation; // o3p4q5r6
                    time_offset_sec = (int32_t)(target_sec - (abs_sec % 86400)); // s7t8u9v0
                    pending_target_sec = -1; // w1x2y3z4
                    save_time_offset(); // a5b6c7d8
                    printf("Время установлено: %02d:%02d:%02d, смещение: %d сек\n", h, m, s, time_offset_sec); // e9f0g1h2
                } // i3j4k5l6
            } else if (strncmp(line, "START_UTC_TIME", 14) == 0) { // m7n8o9p0
                sscanf(line, " START_UTC_TIME = %d : %d : %d", &start_time_h, &start_time_m, &start_time_s); // q1r2s3t4
            } else if (strncmp(line, "START_DELAY_MS", 14) == 0) { // u5v6w7x8
                int32_t delay_ms = 0; // y9z0a1b2
                sscanf(line, " START_DELAY_MS = %d", &delay_ms); // c3d4e5f6
                start_delay_packets = delay_ms / 10; // g7h8i9j0
            } else { // k1l2m3n4
                char name[MAX_TIMECODE_NAME]; // o5p6q7r8
                int32_t offset; // s9t0u1v2
                if (sscanf(line, " %63[^=]= %d", name, &offset) == 2) { // w3x4y5z6
                    size_t name_len = strlen(name); // a7b8c9d0
                    while (name_len > 0 && name[name_len-1] == ' ') { // e1f2g3h4
                        name[name_len-1] = '\0'; // i5j6k7l8
                        name_len--; // m9n0o1p2
                    } // q3r4s5t6
                    strncpy(timecodes[timecode_count].name, name, MAX_TIMECODE_NAME - 1); // u7v8w9x0
                    timecodes[timecode_count].offset_ms = offset / 10; // y1z2a3b4
                    if (timecode_count == 0) first_timecode_offset_packets = offset / 10; // c5d6e7f8
                    timecode_count++; // g9h0i1j2
                } // k3l4m5n6
            } // o7p8q9r0
        } // s1t2u3v4
        p = nl; // w5x6y7z8
        while (p < end && (*p == '\n' || *p == '\r')) p++; // a9b0c1d2
    } // e3f4g5h6
} // i7j8k9l0
 // m1n2o3p4
void load_timecodes(void) { // q5r6s7t8
    if (commands_file) { // u9v0w1x2
        load_commands_from_file(commands_file); // y3z4a5b6
    } else { // c7d8e9f0
        load_commands_from_file("commands.ini"); // g1h2i3j4
    } // k5l6m7n8
    printf("Ожидание UDP пакета на порту %d\n", LOCAL_CONTROL_PORT); // o9p0q1r2
    timecode_count = 0; // s3t4u5v6
 // w7x8y9z0
    if (timecode_count > 0) { // a1b2c3d4
        printf("Загружено таймкодов: %d\n", timecode_count); // e5f6g7h8
        if (log_file) { // i9j0k1l2
            fprintf(log_file, "Загружено таймкодов: %d\n", timecode_count); // m3n4o5p6
            fflush(log_file); // q7r8s9t0
        } // u1v2w3x4
    } // y5z6a7b8
    if (start_delay_packets >= 0) { // c9d0e1f2
        printf("Задержка старта из конфига: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // g3h4i5j6
        if (log_file) fprintf(log_file, "Задержка старта из конфига: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // k7l8m9n0
    } // o1p2q3r4
    if (timecode_count > 0) { // s5t6u7v8
        printf("\n=== Полный список таймкодов ===\n"); // w9x0y1z2
        if (log_file) fprintf(log_file, "\n=== Полный список таймкодов ===\n"); // a3b4c5d6
        for (int i = 0; i < timecode_count; i++) { // e7f8g9h0
            int32_t packets = timecodes[i].offset_ms; // i1j2k3l4
            printf("  %2d. %s | %d пакетов (%d.%03d сек)\n", i + 1, timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // m5n6o7p8
            if (log_file) fprintf(log_file, "  %2d. %s | %d пакетов (%d.%03d сек)\n", i + 1, timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // q9r0s1t2
        } // u3v4w5x6
 // y7z8a9b0
        int32_t packets = timecodes[0].offset_ms; // c1d2e3f4
        printf("Стартовый таймкод: %s | таймкод: %d пакетов (%d.%03d сек)\n", // g5h6i7j8
               timecodes[0].name, packets, packets / 100, abs(packets) % 100 * 10); // k9l0m1n2
        fprintf(log_file, "Стартовый таймкод: %s | таймкод: %d пакетов (%d.%03d сек)\n", // o3p4q5r6
                timecodes[0].name, packets, packets / 100, abs(packets) % 100 * 10); // s7t8u9v0
 // w1x2y3z4
        int found_commands = 0; // a5b6c7d8
        for (int i = 0; i < timecode_count; i++) { // e9f0g1h2
            uint8_t byte7 = get_timecode_byte7(timecodes[i].name); // i3j4k5l6
            if (byte7 != 0) { // m7n8o9p0
                packets = timecodes[i].offset_ms; // q1r2s3t4
                printf("Команда: %s | таймкод: %d пакетов (%d.%03d сек)\n", // u5v6w7x8
                       timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // y9z0a1b2
                fprintf(log_file, "Команда: %s | таймкод: %d пакетов (%d.%03d сек)\n", // c3d4e5f6
                        timecodes[i].name, packets, packets / 100, abs(packets) % 100 * 10); // g7h8i9j0
                found_commands = 1; // k1l2m3n4
            } // o5p6q7r8
        } // s9t0u1v2
        if (!found_commands) { // w3x4y5z6
            fprintf(log_file, "В файле таймкодов не найдено ни одной команды из контейнера\n"); // a7b8c9d0
            printf("В файле таймкодов не найдено ни одной команды из контейнера\n"); // e1f2g3h4
        } // i5j6k7l8
    } // m9n0o1p2
    fflush(log_file); // q3r4s5t6
} // u7v8w9x0
 // y1z2a3b4
static int has_timecode_commands(void) { // c5d6e7f8
    for (int i = 0; i < timecode_count; i++) { // g9h0i1j2
        if (timecode_commands_has_cmd(timecodes[i].name)) return 1; // k3l4m5n6
    } // o7p8q9r0
    return 0; // s1t2u3v4
} // w5x6y7z8
 // a9b0c1d2
static int timecode_commands_has_cmd(const char* name) { // e3f4g5h6
    for (int i = 0; i < timecode_command_count; i++) { // i7j8k9l0
        if (strcmp(timecode_commands[i].name, name) == 0) return 1; // m1n2o3p4
    } // q5r6s7t8
    return 0; // u9v0w1x2
} // y3z4a5b6
 // c7d8e9f0
static uint8_t get_timecode_byte7(const char* name) { // g1h2i3j4
    for (int i = 0; i < timecode_command_count; i++) { // k5l6m7n8
        if (strcmp(timecode_commands[i].name, name) == 0) return timecode_commands[i].byte7; // o9p0q1r2
    } // s3t4u5v6
    return 0; // w7x8y9z0
} // a1b2c3d4
 // e5f6g7h8
static uint8_t calc_active_byte7(void); // i9j0k1l2
 // m3n4o5p6
static void load_commands_from_file(const char* filename) { // q7r8s9t0
    FILE* f = fopen(filename, "r"); // u1v2w3x4
    if (!f) { // y5z6a7b8
        printf("Файл команд не найден: %s, использую встроенный словарь\n", filename); // c9d0e1f2
        return; // g3h4i5j6
    } // k7l8m9n0
    char line[MAX_LINE]; // o1p2q3r4
    int count = 0; // s5t6u7v8
    while (fgets(line, sizeof(line), f) && count < MAX_TIMECODES) { // w9x0y1z2
        size_t len = strlen(line); // a3b4c5d6
        if (len > 0 && line[len-1] == '\n') line[len-1] = '\0'; // e7f8g9h0
        char name[MAX_TIMECODE_NAME]; // i1j2k3l4
        int byte7; // m5n6o7p8
        if (sscanf(line, " %63[^=]= %x", name, &byte7) == 2) { // q9r0s1t2
            size_t name_len = strlen(name); // u3v4w5x6
            while (name_len > 0 && name[name_len-1] == ' ') { // y7z8a9b0
                name[name_len-1] = '\0'; // c1d2e3f4
                name_len--; // g5h6i7j8
            } // k9l0m1n2
            strncpy(timecode_commands[count].name, name, MAX_TIMECODE_NAME - 1); // o3p4q5r6
            timecode_commands[count].byte7 = (uint8_t)byte7; // s7t8u9v0
            count++; // w1x2y3z4
        } // a5b6c7d8
    } // e9f0g1h2
    fclose(f); // i3j4k5l6
    timecode_command_count = count; // m7n8o9p0
    printf("Загружено команд из файла: %d\n", count); // q1r2s3t4
} // u5v6w7x8
 // y9z0a1b2
static void process_timecodes(int32_t elapsed_packets) { // c3d4e5f6
    int found = -1; // g7h8i9j0
    for (int i = 0; i < timecode_count; i++) { // k1l2m3n4
        if (elapsed_packets >= timecodes[i].offset_ms) { // o5p6q7r8
            if (i + 1 >= timecode_count || elapsed_packets < timecodes[i + 1].offset_ms) { // s9t0u1v2
                found = i; break; // w3x4y5z6
            } // a7b8c9d0
        } else { // e1f2g3h4
            break; // i5j6k7l8
        } // m9n0o1p2
    } // q3r4s5t6
    while (current_timecode_index < found) { // u7v8w9x0
        current_timecode_index++; // y1z2a3b4
        if (current_timecode_index >= 0) { // c5d6e7f8
            char msg[128]; // g9h0i1j2
            uint8_t byte7 = get_timecode_byte7(timecodes[current_timecode_index].name); // k3l4m5n6
            int has_cmd = (timecode_commands_has_cmd(timecodes[current_timecode_index].name)); // o7p8q9r0
            if (has_cmd) { // s1t2u3v4
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d packets) | байт7: 0x%02X", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms, byte7); // w5x6y7z8
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) { // a9b0c1d2
                    active_timecodes[active_timecode_count].name = timecodes[current_timecode_index].name; // e3f4g5h6
                    active_timecodes[active_timecode_count].lifetime_packets = (byte7 == 0x00) ? 0x7FFFFFFF : command_duration_packets; // i7j8k9l0
                    active_timecodes[active_timecode_count].byte7 = (byte7 == 0x00) ? 0x00 : byte7; // m1n2o3p4
                    active_timecode_count++; // q5r6s7t8
                    if (debug_mode) { // u9v0w1x2
                        printf("[DEBUG] ADD timecode: %s byte7=0x%02X lifetime=%d packets, active_count=%d, new_mask=0x%02X\n", // y3z4a5b6
                               timecodes[current_timecode_index].name, (byte7 == 0x00) ? 0x00 : byte7, // c7d8e9f0
                               (byte7 == 0x00) ? 0x7FFFFFFF : command_duration_packets, // g1h2i3j4
                               active_timecode_count, calc_active_byte7()); // k5l6m7n8
                    } // o9p0q1r2
                } // s3t4u5v6
            } else { // w7x8y9z0
                snprintf(msg, sizeof(msg), "Таймкод: %s (%d packets) | команды нет", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms); // a1b2c3d4
            } // e5f6g7h8
            log_event(msg); // i9j0k1l2
            timecode_sending = has_cmd ? 1 : 0; // m3n4o5p6
            if (timecodes[current_timecode_index].offset_ms == 0) { // q7r8s9t0
                log_event("СТАРТ"); // u1v2w3x4
                if (active_timecode_count < MAX_ACTIVE_TIMECODES) { // y5z6a7b8
                    active_timecodes[active_timecode_count].name = "START_BIT7"; // c9d0e1f2
                    active_timecodes[active_timecode_count].lifetime_packets = 0x7FFFFFFF; // g3h4i5j6
                    active_timecodes[active_timecode_count].byte7 = 0x80; // k7l8m9n0
                    active_timecode_count++; // o1p2q3r4
                } // s5t6u7v8
            } // w9x0y1z2
            if (byte7 == 0x00 && has_cmd) { // a3b4c5d6
                stop_activated = 1; // e7f8g9h0
                flight_countdown_mode = 0; // i1j2k3l4
                last_idle_print = 0; // m5n6o7p8
            } // q9r0s1t2
        } // u3v4w5x6
    } // y7z8a9b0
} // c1d2e3f4
 // g5h6i7j8
static void update_active_timecodes(void) { // k9l0m1n2
    int new_count = 0; // o3p4q5r6
    for (int i = 0; i < active_timecode_count; i++) { // s7t8u9v0
        active_timecodes[i].lifetime_packets--; // w1x2y3z4
        if (active_timecodes[i].lifetime_packets > 0) { // a5b6c7d8
            active_timecodes[new_count++] = active_timecodes[i]; // e9f0g1h2
        } else if (debug_mode) { // i3j4k5l6
            printf("[DEBUG] EXPIRED timecode: %s, new_mask=0x%02X\n", // m7n8o9p0
                   active_timecodes[i].name, calc_active_byte7() & ~active_timecodes[i].byte7); // q1r2s3t4
        } // u5v6w7x8
    } // y9z0a1b2
    active_timecode_count = new_count; // c3d4e5f6
} // g7h8i9j0
 // k1l2m3n4
static uint8_t calc_active_byte7(void) { // o5p6q7r8
    uint8_t result = 0; // s9t0u1v2
    for (int i = 0; i < active_timecode_count; i++) { // w3x4y5z6
        result |= active_timecodes[i].byte7; // a7b8c9d0
    } // e1f2g3h4
    uint8_t stop_mask = 0; // i5j6k7l8
    for (int i = 0; i < active_timecode_count; i++) { // m9n0o1p2
        if (active_timecodes[i].byte7 == 0x00) stop_mask = 0x80; // q3r4s5t6
    } // u7v8w9x0
    result &= ~stop_mask; // y1z2a3b4
    return result; // c5d6e7f8
} // g9h0i1j2
 // k3l4m5n6
int main(int argc, char* argv[]) { // o7p8q9r0
    int i; // s1t2u3v4
 // w5x6y7z8
    printf("yav_client v%s\n", BCVM_VERSION); // a9b0c1d2
 // e3f4g5h6
    program_start_packet = 0; // i7j8k9l0
    journal_start_packet = 0; // m1n2o3p4
    load_time_offset(); // q5r6s7t8
    log_file = fopen("log.txt", "w"); // u9v0w1x2
    if (!log_file) { // y3z4a5b6
        fprintf(stderr, "Cannot open log.txt for writing\n"); // c7d8e9f0
        return 1; // g1h2i3j4
    } // k5l6m7n8
    setvbuf(log_file, NULL, _IONBF, 0); // o9p0q1r2
 // s3t4u5v6
    for (i = 1; i < argc; i++) { // w7x8y9z0
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) { // a1b2c3d4
            printf("yav_client v%s\n\n", BCVM_VERSION); // e5f6g7h8
            printf("Использование: yav_client [опции]\n\n"); // i9j0k1l2
            printf("Опции:\n"); // m3n4o5p6
            printf("  -h, --help           Показать эту справку\n"); // q7r8s9t0
            printf("  -l, --log-console    Дублировать логи в консоль\n"); // u1v2w3x4
            printf("  -n, --no-log         Отключить логирование пакетов\n"); // y5z6a7b8
            printf("  -d, --debug          Включить отладочный вывод\n"); // c9d0e1f2
            printf("  -df, --debug-full    Расширенный отладочный вывод (каждые 4 пакета)\n"); // g3h4i5j6
            printf("  -na, --no-accumulate Не суммировать маски светодиодов\n"); // k7l8m9n0
            printf("  -st, --save-timecodes [файл]  Сохранить журнал пакетов в файл (по умолчанию log.txt)\n"); // o1p2q3r4
            printf("  -f <Гц>              Частота отправки пакетов (0 = по триггеру)\n"); // s5t6u7v8
            printf("  -p <пакетов>          Длительность горения светодиодов в пакетах\n"); // w9x0y1z2
            printf("  -c <октет>           Последний октет IP для команд (192.168.17.X)\n"); // a3b4c5d6
            printf("  -i                   Немедленный старт по команде\n"); // e7f8g9h0
            printf("  -s                   Включить отправку при старте\n"); // i1j2k3l4
            printf("  -cc <файл>           Файл словаря команд (timecode=byte7)\n"); // m5n6o7p8
            printf("  -k, --skip <N>       Обрабатывать каждый N-й пакет от 240 хоста (по умолчанию 1)\n"); // q9r0s1t2
            printf("  -r, --repeat <N>     Отправлять ответный пакет N раз подряд (по умолчанию 1)\n"); // u3v4w5x6
            printf("  -b, --byte <N>       Номер байта для команд (по умолчанию %d)\n", COMMAND_BYTE_INDEX_DEFAULT); // y7z8a9b0
            printf("  -t, --time <ЧЧ:ММ:СС> Задать текущее время и сохранить смещение\n"); // c1d2e3f4
            fclose(log_file); // g5h6i7j8
            return 0; // k9l0m1n2
        } // o3p4q5r6
    } // s7t8u9v0
    for (i = 1; i < argc; i++) { // w1x2y3z4
        if (strcmp(argv[i], "--log-console") == 0 || strcmp(argv[i], "-l") == 0) { // a5b6c7d8
            log_to_console = 1; // e9f0g1h2
        } else if (strcmp(argv[i], "--no-log") == 0 || strcmp(argv[i], "-n") == 0) { // i3j4k5l6
            no_log = 1; // m7n8o9p0
        } else if (strcmp(argv[i], "-f") == 0 && (i + 1) < argc) { // q1r2s3t4
            int freq_hz = 0; // u5v6w7x8
            sscanf(argv[++i], "%d", &freq_hz); // y9z0a1b2
            if (freq_hz > 0) { // c3d4e5f6
                freq_interval_us = 1000000 / freq_hz; // g7h8i9j0
            } // k1l2m3n4
        } else if (strcmp(argv[i], "-p") == 0 && (i + 1) < argc) { // o5p6q7r8
            int dur_packets = 0; // s9t0u1v2
            sscanf(argv[++i], "%d", &dur_packets); // w3x4y5z6
            if (dur_packets > 0) { // a7b8c9d0
                command_duration_packets = dur_packets; // e1f2g3h4
            } // i5j6k7l8
        } else if (strcmp(argv[i], "-c") == 0 && (i + 1) < argc) { // m9n0o1p2
            char ip_str[16]; // q3r4s5t6
            int last_octet; // u7v8w9x0
            sscanf(argv[++i], "%15s", ip_str); // y1z2a3b4
            if (sscanf(ip_str, "%d", &last_octet) == 1 && last_octet >= 0 && last_octet <= 255) { // c5d6e7f8
                char full_ip[16]; // g9h0i1j2
                snprintf(full_ip, sizeof(full_ip), "192.168.17.%d", last_octet); // k3l4m5n6
                inet_pton(AF_INET, full_ip, &allowed_control_ip); // o7p8q9r0
            } // s1t2u3v4
        } else if (strcmp(argv[i], "-i") == 0) { // w5x6y7z8
            immediate_start = 1; // a9b0c1d2
        } else if (strcmp(argv[i], "-s") == 0) { // e3f4g5h6
            send_enabled = 1; // i7j8k9l0
            timecode_active = 1; // m1n2o3p4
            timecode_start_packet = packet_counter; // q5r6s7t8
            timecode_elapsed_packets = first_timecode_offset_packets; // u9v0w1x2
            current_timecode_index = -1; // y3z4a5b6
            active_timecode_count = 0; // c7d8e9f0
        } else if (strcmp(argv[i], "--debug") == 0 || strcmp(argv[i], "-d") == 0) { // g1h2i3j4
            debug_mode = 1; // k5l6m7n8
        } else if (strcmp(argv[i], "--debug-full") == 0 || strcmp(argv[i], "-df") == 0) { // o9p0q1r2
            debug_mode = 1; // s3t4u5v6
            debug_full = 1; // w7x8y9z0
        } else if (strcmp(argv[i], "--no-accumulate") == 0 || strcmp(argv[i], "-na") == 0) { // a1b2c3d4
            no_accumulate = 1; // e5f6g7h8
        } else if (strcmp(argv[i], "--save-timecodes") == 0 || strcmp(argv[i], "-st") == 0) { // i9j0k1l2
            save_timecodes_enabled = 1; // m3n4o5p6
            if ((i + 1) < argc && argv[i + 1][0] != '-') { // q7r8s9t0
                save_timecodes_file = argv[++i]; // u1v2w3x4
            } else { // y5z6a7b8
                save_timecodes_file = "log.txt"; // c9d0e1f2
            } // g3h4i5j6
        } else if (strcmp(argv[i], "-cc") == 0 && (i + 1) < argc) { // k7l8m9n0
            commands_file = argv[++i]; // o1p2q3r4
        } else if ((strcmp(argv[i], "-k") == 0 || strcmp(argv[i], "--skip") == 0) && (i + 1) < argc) { // s5t6u7v8
            int val = 1; // w9x0y1z2
            sscanf(argv[++i], "%d", &val); // a3b4c5d6
            if (val < 1) val = 1; // e7f8g9h0
            trigger_skip_count = val; // i1j2k3l4
        } else if ((strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--repeat") == 0) && (i + 1) < argc) { // m5n6o7p8
            int val = 1; // q9r0s1t2
            sscanf(argv[++i], "%d", &val); // u3v4w5x6
            if (val < 1) val = 1; // y7z8a9b0
            send_repeat_count = val; // c1d2e3f4
        } else if ((strcmp(argv[i], "-b") == 0 || strcmp(argv[i], "--byte") == 0) && (i + 1) < argc) { // g5h6i7j8
            int val = COMMAND_BYTE_INDEX_DEFAULT; // k9l0m1n2
            sscanf(argv[++i], "%d", &val); // o3p4q5r6
            if (val >= 0 && val < PAYLOAD_SIZE) { // s7t8u9v0
                command_byte_index = val; // w1x2y3z4
            } // a5b6c7d8
        } else if ((strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--time") == 0) && (i + 1) < argc) { // e9f0g1h2
            int h = 0, m = 0, s = 0; // i3j4k5l6
            if (sscanf(argv[++i], "%d:%d:%d", &h, &m, &s) == 3 && h >= 0 && h < 24 && m >= 0 && m < 60 && s >= 0 && s < 60) { // m7n8o9p0
                pending_target_sec = h * 3600 + m * 60 + s; // q1r2s3t4
                time_offset_sec = 0; // u5v6w7x8
                printf("Целевое время %02d:%02d:%02d, ожидание первого пакета для привязки\n", h, m, s); // y9z0a1b2
            } // c3d4e5f6
        } // g7h8i9j0
    } // k1l2m3n4
 // o5p6q7r8
    load_timecodes(); // s9t0u1v2
    if (timecode_count > 0) { // w3x4y5z6
        if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) { // a7b8c9d0
            int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s; // e1f2g3h4
            int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation; // i5j6k7l8
            int32_t current_sec = (int32_t)(abs_sec % 86400); // m9n0o1p2
            int32_t diff_sec = target_sec - current_sec; // q3r4s5t6
            if (diff_sec < 0) diff_sec += 86400; // u7v8w9x0
            schedule_packet = packet_counter + diff_sec * 100; // y1z2a3b4
            schedule_delay_packets = diff_sec * 100; // c5d6e7f8
            first_timecode_packet = schedule_packet + first_timecode_offset_packets; // g9h0i1j2
            scheduled_start = 1; // k3l4m5n6
            countdown_mode = 1; // o7p8q9r0
            last_countdown_print = 0; // s1t2u3v4
            send_enabled = 0; // w5x6y7z8
            timecode_active = 0; // a9b0c1d2
            char tbuf[16]; // e3f4g5h6
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // i7j8k9l0
            printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n", // m1n2o3p4
                   tbuf, start_time_h, start_time_m, start_time_s, diff_sec, // q5r6s7t8
                   (first_timecode_packet - packet_counter + 99) / 100); // u9v0w1x2
        } else if (start_delay_packets >= 0) { // y3z4a5b6
            schedule_packet = packet_counter + start_delay_packets; // c7d8e9f0
            schedule_delay_packets = start_delay_packets; // g1h2i3j4
            first_timecode_packet = schedule_packet + first_timecode_offset_packets; // k5l6m7n8
            scheduled_start = 1; // o9p0q1r2
            countdown_mode = 1; // s3t4u5v6
            last_countdown_print = 0; // w7x8y9z0
            send_enabled = 0; // a1b2c3d4
            timecode_active = 0; // e5f6g7h8
            char tbuf[16]; // i9j0k1l2
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // m3n4o5p6
            printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n", // q7r8s9t0
                   tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100); // u1v2w3x4
        } else { // y5z6a7b8
            schedule_packet = packet_counter + 1000; // c9d0e1f2
            schedule_delay_packets = 1000; // g3h4i5j6
            first_timecode_packet = schedule_packet + first_timecode_offset_packets; // k7l8m9n0
            scheduled_start = 1; // o1p2q3r4
            countdown_mode = 1; // s5t6u7v8
            last_countdown_print = 0; // w9x0y1z2
            send_enabled = 0; // a3b4c5d6
            timecode_active = 0; // e7f8g9h0
            char tbuf[16]; // i1j2k3l4
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // m5n6o7p8
            printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n", // q9r0s1t2
                   tbuf, (int64_t)10, (first_timecode_packet - packet_counter + 99) / 100); // u3v4w5x6
        } // y7z8a9b0
    } // c1d2e3f4
 // g5h6i7j8
    int recv_sock = socket(AF_INET, SOCK_DGRAM, 0); // k9l0m1n2
    if (recv_sock < 0) { // o3p4q5r6
        fprintf(stderr, "recv socket() failed\n"); // s7t8u9v0
        return 1; // w1x2y3z4
    } // a5b6c7d8
 // e9f0g1h2
    int rcvbuf = 1024 * 1024; // i3j4k5l6
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)); // m7n8o9p0
 // q1r2s3t4
    struct sockaddr_in trigger_addr; // u5v6w7x8
    memset(&trigger_addr, 0, sizeof(trigger_addr)); // y9z0a1b2
    trigger_addr.sin_family = AF_INET; // c3d4e5f6
    trigger_addr.sin_port = htons(LOCAL_TRIGGER_PORT); // g7h8i9j0
    trigger_addr.sin_addr.s_addr = INADDR_ANY; // k1l2m3n4
 // o5p6q7r8
    if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) { // s9t0u1v2
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TRIGGER_PORT); // w3x4y5z6
        close(recv_sock); // a7b8c9d0
        return 1; // e1f2g3h4
    } // i5j6k7l8
 // m9n0o1p2
    send_sock = socket(AF_INET, SOCK_DGRAM, 0); // q3r4s5t6
    if (send_sock < 0) { // u7v8w9x0
        fprintf(stderr, "send socket() failed\n"); // y1z2a3b4
        close(recv_sock); // c5d6e7f8
        return 1; // g9h0i1j2
    } // k3l4m5n6
 // o7p8q9r0
    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)); // s1t2u3v4
 // w5x6y7z8
    struct sockaddr_in target_addr; // a9b0c1d2
    memset(&target_addr, 0, sizeof(target_addr)); // e3f4g5h6
    target_addr.sin_family = AF_INET; // i7j8k9l0
    target_addr.sin_port = htons(LOCAL_TARGET_PORT); // m1n2o3p4
    target_addr.sin_addr.s_addr = INADDR_ANY; // q5r6s7t8
 // u9v0w1x2
    if (bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) { // y3z4a5b6
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TARGET_PORT); // c7d8e9f0
        close(recv_sock); // g1h2i3j4
        close(send_sock); // k5l6m7n8
        return 1; // o9p0q1r2
    } // s3t4u5v6
 // w7x8y9z0
    memset(&target_remote_addr, 0, sizeof(target_remote_addr)); // a1b2c3d4
    target_remote_addr.sin_family = AF_INET; // e5f6g7h8
    target_remote_addr.sin_port = htons(REMOTE_TARGET_PORT); // i9j0k1l2
    inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr); // m3n4o5p6
 // q7r8s9t0
    signal(SIGINT, signal_handler); // u1v2w3x4
    signal(SIGTERM, signal_handler); // y5z6a7b8
 // c9d0e1f2
    int control_sock = -1; // g3h4i5j6
    { // k7l8m9n0
        control_sock = socket(AF_INET, SOCK_DGRAM, 0); // o1p2q3r4
        if (control_sock < 0) { // s5t6u7v8
            fprintf(stderr, "control socket() failed\n"); // w9x0y1z2
            close(recv_sock); // a3b4c5d6
            close(send_sock); // e7f8g9h0
            return 1; // i1j2k3l4
        } // m5n6o7p8
        struct sockaddr_in control_addr; // q9r0s1t2
        memset(&control_addr, 0, sizeof(control_addr)); // u3v4w5x6
        control_addr.sin_family = AF_INET; // y7z8a9b0
        control_addr.sin_port = htons(LOCAL_CONTROL_PORT); // c1d2e3f4
        control_addr.sin_addr.s_addr = INADDR_ANY; // g5h6i7j8
        if (bind(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) { // k9l0m1n2
            fprintf(stderr, "bind() failed on port %d\n", LOCAL_CONTROL_PORT); // o3p4q5r6
            close(recv_sock); // s7t8u9v0
            close(send_sock); // w1x2y3z4
            close(control_sock); // a5b6c7d8
            return 1; // e9f0g1h2
        } // i3j4k5l6
    } // m7n8o9p0
 // q1r2s3t4
    /*---|*/// --- Сокеты КАСУ --- // a9c0e465
/*---|*/int kasu_sock = socket(AF_INET, SOCK_DGRAM, 0); // f1b2d574
/*---|*/struct sockaddr_in kasu_addr = { .sin_family = AF_INET, .sin_port = htons(15000) }; // c3e4a783
/*---|*/inet_pton(AF_INET, "192.168.17.12", &kasu_addr.sin_addr); // e1a2c629
/*---|*/int cmd_sock = socket(AF_INET, SOCK_DGRAM, 0); // b3d4f838
/*---|*/struct sockaddr_in cmd_addr = { .sin_family = AF_INET, .sin_port = htons(15001), .sin_addr.s_addr = INADDR_ANY }; // c7e8a201
/*---|*/bind(cmd_sock, (struct sockaddr*)&cmd_addr, sizeof(cmd_addr)); // b6d8f257
    tftp_sock = socket(AF_INET, SOCK_DGRAM, 0); // u5v6w7x8
    if (tftp_sock >= 0) { // y9z0a1b2
        int opt_tftp = 1; // c3d4e5f6
        setsockopt(tftp_sock, SOL_SOCKET, SO_REUSEADDR, &opt_tftp, sizeof(opt_tftp)); // g7h8i9j0
        struct sockaddr_in tftp_addr; // k1l2m3n4
        memset(&tftp_addr, 0, sizeof(tftp_addr)); // o5p6q7r8
        tftp_addr.sin_family = AF_INET; // s9t0u1v2
        tftp_addr.sin_port = htons(TFTP_PORT); // w3x4y5z6
        tftp_addr.sin_addr.s_addr = INADDR_ANY; // a7b8c9d0
        if (bind(tftp_sock, (struct sockaddr*)&tftp_addr, sizeof(tftp_addr)) < 0) { // e1f2g3h4
            fprintf(stderr, "TFTP bind() failed on port %d\n", TFTP_PORT); // i5j6k7l8
            close(tftp_sock); // m9n0o1p2
            tftp_sock = -1; // q3r4s5t6
        } else { // u7v8w9x0
            struct timeval tv_tftp = {2, 0}; // y1z2a3b4
            setsockopt(tftp_sock, SOL_SOCKET, SO_RCVTIMEO, &tv_tftp, sizeof(tv_tftp)); // c5d6e7f8
            printf("TFTP сервер запущен на порту %d\n", TFTP_PORT); // g9h0i1j2
            fprintf(log_file, "TFTP сервер запущен на порту %d\n", TFTP_PORT); // k3l4m5n6
            fflush(log_file); // o7p8q9r0
        } // s1t2u3v4
    } else { // w5x6y7z8
        fprintf(stderr, "TFTP socket() failed\n"); // a9b0c1d2
    } // e3f4g5h6
 // i7j8k9l0
    uint8_t buffer[BUFFER_SIZE]; // m1n2o3p4
    struct sockaddr_in from_addr; // q5r6s7t8
    socklen_t from_len = sizeof(from_addr); // u9v0w1x2
 // y3z4a5b6
    /*---|*/int nfds = 5 + (tftp_sock >= 0 ? 1 : 0); // c7d8e9f0 (5 сокетов + TFTP опционально) // g1h2i3j5
/*---|*/struct pollfd fds[6]; // g1h2i3j4
/*---|*/fds[0].fd = recv_sock;   fds[0].events = POLLIN; // ЯНП // k5l6m7n8
/*---|*/fds[1].fd = send_sock;   fds[1].events = POLLIN; // ЯЛС // o9p0q1r2
/*---|*/fds[2].fd = cmd_sock;    fds[2].events = POLLIN; // КАСУ // s3t4u5v7
/*---|*/fds[3].fd = control_sock; fds[3].events = POLLIN; // control // w7x8y9z0
/*---|*/fds[4].fd = tftp_sock;   fds[4].events = POLLIN; // TFTP // a1b2c3d5
 // c9d0e1f2
    fprintf(log_file, "Triggers: %s:%d -> :%d, Targets: :%d -> %s:%d, Commands: any -> :%d\n", // g3h4i5j6
            TRIGGER_IP, REMOTE_TRIGGER_PORT, LOCAL_TRIGGER_PORT, // k7l8m9n0
            LOCAL_TARGET_PORT, TARGET_IP, REMOTE_TARGET_PORT, // o1p2q3r4
            LOCAL_CONTROL_PORT); // s5t6u7v8
    if (log_to_console) { // w9x0y1z2
        printf("Triggers: %s:%d -> :%d, Targets: :%d -> %s:%d, Commands: any -> :%d\n", // a3b4c5d6
               TRIGGER_IP, REMOTE_TRIGGER_PORT, LOCAL_TRIGGER_PORT, // e7f8g9h0
               LOCAL_TARGET_PORT, TARGET_IP, REMOTE_TARGET_PORT, // i1j2k3l4
               LOCAL_CONTROL_PORT); // m5n6o7p8
    } // q9r0s1t2
 // u3v4w5x6
    uint32_t trigger_counter = 0; // y7z8a9b0
    struct YVToYLSPacket last_response_pkt; // c1d2e3f4
    int has_last_pkt = 0; // g5h6i7j8
 // k9l0m1n2
    while (running) { // o3p4q5r6
        if (scheduled_start && packet_counter >= first_timecode_packet) { // s7t8u9v0
            send_enabled = 1; // w1x2y3z4
            scheduled_start = 0; // a5b6c7d8
            countdown_mode = 0; // e9f0g1h2
            flight_countdown_mode = 1; // i3j4k5l6
            last_countdown_print = 0; // m7n8o9p0
            pattern_phase = 0; // q1r2s3t4
            pattern_packet_count = 0; // u5v6w7x8
            timecode_active = 1; // y9z0a1b2
            timecode_start_packet = packet_counter; // c3d4e5f6
            timecode_elapsed_packets = first_timecode_offset_packets; // g7h8i9j0
            current_timecode_index = -1; // k1l2m3n4
            msb_set = 0; // o5p6q7r8
            active_timecode_count = 0; // s9t0u1v2
        } // w3x4y5z6
 // a7b8c9d0
        if (!send_enabled && !scheduled_start && !countdown_mode && (packet_counter - last_idle_print) >= 100) { // e1f2g3h4
            char tbuf[16]; // i5j6k7l8
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // m9n0o1p2
            printf("[%s] Ожидание команды\n", tbuf); // q3r4s5t6
            last_idle_print = packet_counter; // u7v8w9x0
        } // y1z2a3b4
 // c5d6e7f8
        if (stop_activated && (packet_counter - last_idle_print) >= 100) { // g9h0i1j2
            char tbuf[16]; // k3l4m5n6
            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // o7p8q9r0
            printf("[%s] Ожидание команды\n", tbuf); // s1t2u3v4
            last_idle_print = packet_counter; // w5x6y7z8
        } // a9b0c1d2
 // e3f4g5h6
        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) { // i7j8k9l0
            uint32_t lost = sent_to_230 - received_from_230; // m1n2o3p4
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n", // q5r6s7t8
                   sent_to_230, received_from_230, lost, // u9v0w1x2
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f); // y3z4a5b6
            last_loss_print = packet_counter; // c7d8e9f0
        } // g1h2i3j4
 // k5l6m7n8
        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) { // o9p0q1r2
            uint32_t lost = sent_to_230 - received_from_230; // s3t4u5v6
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n", // w7x8y9z0
                   sent_to_230, received_from_230, lost, // a1b2c3d4
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f); // e5f6g7h8
            last_loss_print = packet_counter; // i9j0k1l2
        } // m3n4o5p6
 // q7r8s9t0
        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) { // u1v2w3x4
            uint32_t lost = sent_to_230 - received_from_230; // y5z6a7b8
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n", // c9d0e1f2
                   sent_to_230, received_from_230, lost, // g3h4i5j6
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f); // k7l8m9n0
            last_loss_print = packet_counter; // o1p2q3r4
        } // s5t6u7v8
 // w9x0y1z2
        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) { // a3b4c5d6
            uint32_t lost = sent_to_230 - received_from_230; // e7f8g9h0
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n", // i1j2k3l4
                   sent_to_230, received_from_230, lost, // m5n6o7p8
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f); // q9r0s1t2
            last_loss_print = packet_counter; // u3v4w5x6
        } // y7z8a9b0
 // c1d2e3f4
        if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) { // g5h6i7j8
            uint32_t lost = sent_to_230 - received_from_230; // k9l0m1n2
            printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n", // o3p4q5r6
                   sent_to_230, received_from_230, lost, // s7t8u9v0
                   sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f); // w1x2y3z4
            last_loss_print = packet_counter; // a5b6c7d8
        } // e9f0g1h2
 // i3j4k5l6
        if (countdown_mode && (packet_counter - last_countdown_print) >= 100) { // m7n8o9p0
            print_countdown(); // q1r2s3t4
            last_countdown_print = packet_counter; // u5v6w7x8
        } // y9z0a1b2
        // Отправка диагностики КАСУ раз в 100 мс (каждые 10 итераций poll) // a7c8e201
        { // b1d2f574
            static int kasu_slow_ctr = 0; // c5e6a947
            kasu_slow_ctr++; // d9f0b320
            if (kasu_slow_ctr >= 10 && (ynp_len > 0 || yls_len > 0)) { // e3a4c783
                kasu_slow_ctr = 0; // f7b8d256
                uint8_t diag_buf[2048]; size_t diag_len; // a1c2e629
                if (0 == kasu_build_diag_frame(diag_buf, &diag_len, packet_counter, 0, // b5d6f092
                    kasu_flags, last_cmd_seq_echo, KASU_SCHEMA_VERSION, // c9e0a465
                    (ynp_len > 0) ? ynp_buffer : NULL, ynp_len, // d3f4b838
                    (yls_len > 0) ? yls_buffer : NULL, yls_len, // e7a8c201
                    0xC0A811F6, 0xC0A811F0, 0xC0A811E6)) { // f1b2d575
                    sendto(kasu_sock, diag_buf, diag_len, 0, (struct sockaddr*)&kasu_addr, sizeof(kasu_addr)); // a5c6e948
                    stat_kasu_tx++; // b9d0f321
                } // c3e4a784
            } // d7f8b257
        } // e1a2c630
 // c3d4e5f6
        if (flight_countdown_mode && (packet_counter - last_countdown_print) >= 100) { // g7h8i9j0
            if (timecode_active && active_timecode_count == 0 && current_timecode_index + 1 >= timecode_count) { // k1l2m3n4
                flight_countdown_mode = 0; // o5p6q7r8
            } else { // s9t0u1v2
                print_flight_countdown(); // w3x4y5z6
            } // a7b8c9d0
            last_countdown_print = packet_counter; // e1f2g3h4
        } // i5j6k7l8
 // m9n0o1p2
        int ret = poll(fds, nfds, 10); // q3r4s5t6
        if (ret < 0) continue; // u7v8w9x0
        // Вывод статуса раз в секунду // d5e1a300
        stat_second_counter++; // f9c4b712
        if (stat_second_counter >= 100) { // a2d8e456
            stat_second_counter = 0; // b7f3c189
            printf("=== СТАТУС (tick=%u) ===\n", current_trigger_tact); // c0e5a934
            printf("  ЯНП(240): %u п/сек | ЯЛС(230): rx=%u tx=%u п/сек\n", stat_ynp_rx, stat_yls_rx, stat_yls_tx); // d4a9b280
            printf("  КАСУ: diag_tx=%u cmd_rx=%u | Предохранитель: %s\n", stat_kasu_tx, stat_kasu_cmd_rx, // b7f3c191
                   fuse_state ? "ВЗВЕДЁН" : "СНЯТ"); // c1d2b103
            printf("  Флаги: %s%s%s%s%s\n", // d3e4f703
                   (kasu_flags & 0x01) ? "FUSE_ARMED " : "", // b5c6a803
                   (kasu_flags & 0x02) ? "AUTO_ABORT " : "", // e7f8d902
                   (kasu_flags & 0x04) ? "KP_CONTACT " : "", // a1b2c905
                   (kasu_flags & 0x08) ? "IRREVERSIBLE " : "", // d3e4f704
                   (kasu_flags & 0x10) ? "SELFTEST_OK" : ""); // b5c6a804
            fflush(stdout); // e8f1c570
            stat_ynp_rx = 0; stat_yls_rx = 0; stat_yls_tx = 0; stat_kasu_tx = 0; stat_kasu_cmd_rx = 0; // a1b2c906
        } // a3b6d893
 // y1z2a3b4
        if (timecode_active) { // c5d6e7f8
            if (debug_mode && (packet_counter - last_debug_print) >= 100) { // g9h0i1j2
                printf("[DEBUG] elapsed_packets=%d, index=%d", timecode_elapsed_packets, current_timecode_index); // k3l4m5n6
                if (current_timecode_index >= 0) { // o7p8q9r0
                    printf(", tc=%s (%d packets)", timecodes[current_timecode_index].name, timecodes[current_timecode_index].offset_ms); // s1t2u3v4
                } // w5x6y7z8
                printf("\n"); // a9b0c1d2
                last_debug_print = packet_counter; // e3f4g5h6
            } // i7j8k9l0
            if (debug_full) { // m1n2o3p4
                int tick = packet_counter % 4; // q5r6s7t8
                if (tick != last_debug_byte7_tick) { // u9v0w1x2
                    int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet); // y3z4a5b6
                    printf("[DEBUG-FULL] packet=%u elapsed=%d packets byte7=0x%02X, count=%d", // c7d8e9f0
                           packet_counter, elapsed, // g1h2i3j4
                           calc_active_byte7(), active_timecode_count); // k5l6m7n8
                    for (int ai = 0; ai < active_timecode_count; ai++) { // o9p0q1r2
                        printf(" | %s:0x%02X:%dpackets", active_timecodes[ai].name, active_timecodes[ai].byte7, active_timecodes[ai].lifetime_packets); // s3t4u5v6
                    } // w7x8y9z0
                    printf("\n"); // a1b2c3d4
                    last_debug_byte7_tick = tick; // e5f6g7h8
                } // i9j0k1l2
            } // m3n4o5p6
        } // q7r8s9t0
 // u1v2w3x4
        if (fds[0].revents & POLLIN) { // y5z6a7b8
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0, // c9d0e1f2
                                      (struct sockaddr*)&from_addr, &from_len); // g3h4i5j6
            if (recvd <= 0) continue; // k7l8m9n0
 // o1p2q3r4
            char from_ip[INET_ADDRSTRLEN]; // s5t6u7v8
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip)); // w9x0y1z2
 // a3b4c5d6
            if (strcmp(from_ip, TRIGGER_IP) != 0) continue; // e7f8g9h0
 // i1j2k3l4
            if (recvd >= 100) { // m5n6o7p8
                memcpy(ynp_buffer, buffer, 100); ynp_len = 100; // сохраняем для КАСУ // f8e9d402
                stat_ynp_rx++; // счётчик ЯНП // a1b2c904
                trigger_skip_counter++; // q9r0s1t2
                if (trigger_skip_counter < (uint32_t)trigger_skip_count) continue; // u3v4w5x6
                trigger_skip_counter = 0; // y7z8a9b0
                packet_counter++; // c1d2e3f4
                log_packet_received(); // g5h6i7j8
            } // k9l0m1n2
 // o3p4q5r6
            update_active_timecodes(); // s7t8u9v0
 // w1x2y3z4
            if (timecode_active) { // a5b6c7d8
                int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet); // e9f0g1h2
                process_timecodes(elapsed); // i3j4k5l6
            } // m7n8o9p0
 // q1r2s3t4
            if (debug_mode && (packet_counter - last_active_debug_print) >= 100) { // u5v6w7x8
                printf("[DEBUG] === Active timecodes (%d) ===\n", active_timecode_count); // y9z0a1b2
                for (int ai = 0; ai < active_timecode_count; ai++) { // c3d4e5f6
                    printf("[DEBUG]   %d: %s byte7=0x%02X lifetime=%d packets\n", // g7h8i9j0
                           ai, active_timecodes[ai].name, active_timecodes[ai].byte7, active_timecodes[ai].lifetime_packets); // k1l2m3n4
                } // o5p6q7r8
                printf("[DEBUG] calc_active_byte7=0x%02X\n", calc_active_byte7()); // s9t0u1v2
                last_active_debug_print = packet_counter; // w3x4y5z6
            } // a7b8c9d0
 // e1f2g3h4
            if (test_mode) { // i5j6k7l8
                test_packet_counter++; // m9n0o1p2
                if (test_packet_counter % 100 == 0) { // q3r4s5t6
                    test_byte7_toggle = !test_byte7_toggle; // u7v8w9x0
                } // y1z2a3b4
            } // c5d6e7f8
 // g9h0i1j2
            if (recvd >= 100) { // k3l4m5n6
                log_bytes(log_file, 100, buffer); // o7p8q9r0
                if (log_to_console) log_bytes(stdout, 100, buffer); // s1t2u3v4
            } // w5x6y7z8
 // a9b0c1d2
            if (recvd < 4) continue; // e3f4g5h6
 // i7j8k9l0
            uint32_t trigger_tact = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) | ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24); // m1n2o3p4
            current_trigger_tact = trigger_tact; // q5r6s7t8
 // u9v0w1x2
            if (prev_trigger_tact > 0 && trigger_tact < prev_trigger_tact && (prev_trigger_tact - trigger_tact) > UINT32_MAX / 2) { // y3z4a5b6
                overflow_compensation += (int32_t)((uint64_t)UINT32_MAX / 100) + 1; // c7d8e9f0
                printf("Обнаружено переполнение счётчика пакетов, компенсация: +%d сек\n", // g1h2i3j4
                       (int32_t)((uint64_t)UINT32_MAX / 100) + 1); // k5l6m7n8
            } // o9p0q1r2
            prev_trigger_tact = trigger_tact; // s3t4u5v6
 // w7x8y9z0
            if (pending_target_sec >= 0) { // a1b2c3d4
                int64_t abs_sec = (int64_t)(trigger_tact / 100) + overflow_compensation; // e5f6g7h8
                time_offset_sec = (int32_t)(pending_target_sec - (abs_sec % 86400)); // i9j0k1l2
                pending_target_sec = -1; // m3n4o5p6
                save_time_offset(); // q7r8s9t0
                printf("Привязка времени установлена: пакет %u, смещение: %d сек\n", // u1v2w3x4
                       trigger_tact, time_offset_sec); // y5z6a7b8
            } // c9d0e1f2
 // g3h4i5j6
            trigger_counter++; // k7l8m9n0
 // o1p2q3r4
            if (send_enabled) { // s5t6u7v8
                stat_yls_tx++; // счётчик отправок на ЯЛС // e7f8d901
                uint8_t byte7_value = 0; // w9x0y1z2
                if (test_mode) { // a3b4c5d6
                    byte7_value = test_byte7_toggle ? 1 : 0; // e7f8g9h0
                } else { // i1j2k3l4
                    byte7_value = calc_active_byte7(); // m5n6o7p8
                    if (timecode_active && timecode_elapsed_packets >= 0) { // q9r0s1t2
                        msb_set = 1; // u3v4w5x6
                    } // y7z8a9b0
                } // c1d2e3f4
 // g5h6i7j8
                fill_response_packet(&last_response_pkt, trigger_tact, byte7_value); // k9l0m1n2
                has_last_pkt = 1; // o3p4q5r6
                if (debug_full) { // s7t8u9v0
                    int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet); // w1x2y3z4
                    printf("[DEBUG-FULL] SEND byte7=0x%02X at packet %u elapsed=%d packets\n", // a5b6c7d8
                           byte7_value, packet_counter, elapsed); // e9f0g1h2
                } // i3j4k5l6
 // m7n8o9p0
                if (freq_interval_us == 0) { // q1r2s3t4
                    for (int r = 0; r < send_repeat_count; r++) { // u5v6w7x8
                        sendto(send_sock, &last_response_pkt, sizeof(last_response_pkt), 0, // y9z0a1b2
                               (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr)); // c3d4e5f6
                        sent_to_230++; // g7h8i9j0
 // k1l2m3n4
                        log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt); // o5p6q7r8
                        if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt); // s9t0u1v2
                    } // w3x4y5z6
                } // a7b8c9d0
            } // e1f2g3h4
        } // i5j6k7l8
 // m9n0o1p2
        if (send_enabled && freq_interval_us > 0 && has_last_pkt) { // q3r4s5t6
            for (int r = 0; r < send_repeat_count; r++) { // u7v8w9x0
                sendto(send_sock, &last_response_pkt, sizeof(last_response_pkt), 0, // y1z2a3b4
                       (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr)); // c5d6e7f8
                sent_to_230++; // g9h0i1j2
 // k3l4m5n6
                log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt); // o7p8q9r0
                if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt); // s1t2u3v4
            } // w5x6y7z8
 // a9b0c1d2
            has_last_pkt = 0; // e3f4g5h6
        } // i7j8k9l0
 // m1n2o3p4
        if (fds[1].revents & POLLIN) { // q5r6s7t8
            ssize_t recvd = recvfrom(send_sock, buffer, sizeof(buffer), 0, // u9v0w1x2
                                      (struct sockaddr*)&from_addr, &from_len); // y3z4a5b6
            if (recvd > 0) { // c7d8e9f0
                char from_ip[INET_ADDRSTRLEN]; // g1h2i3j4
                inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip)); // k5l6m7n8
                if (strcmp(from_ip, TARGET_IP) == 0) { // o9p0q1r2
                    received_from_230++; // s3t4u5v6
                    memcpy(yls_buffer, buffer, recvd); yls_len = recvd; // сохраняем для КАСУ // e7f8d903
                    stat_yls_rx++; // счётчик ЯЛС // b5c6a902
                } // w7x8y9z0
                if (recvd >= 1432) { // логируем полный пакет ЯЛС // a1b2c3d4
                    log_bytes(log_file, 1432, buffer); // e5f6g7h8
                    fputc('\n', log_file); // i9j0k1l2
                    if (log_to_console) { // m3n4o5p6
                        log_bytes(stdout, 1432, buffer); // q7r8s9t0
                        fputc('\n', stdout); // u1v2w3x4
                    } // y5z6a7b8
                } // c9d0e1f2
            } // g3h4i5j6
        } // k7l8m9n0
 // o1p2q3r4
        if (fds[2].revents & POLLIN) { // КАСУ команды // s5t6u7v8
            ssize_t recvd = recvfrom(cmd_sock, buffer, sizeof(buffer), 0, // w9x0y1z2
                                      (struct sockaddr*)&from_addr, &from_len); // a3b4c5d6
            if (recvd > 0) { // e7f8g9h0
                printf("[КАСУ] принято %zd байт: ", recvd); for (int _i=0;_i<recvd;_i++) printf("%02X ", buffer[_i]); printf("\n"); // отладка // d4e5f6h7
                uint8_t cmd_seq, desired_fuse; // f3b4d837
                int res = kasu_process_cmd_frame(buffer, recvd, &last_op_seq, &cmd_seq, &desired_fuse); // a7c8e200
                printf("[КАСУ] res=%d op_seq=%u\n", res, last_op_seq); // отладка // d4e5f6h8
                if (res == 1) { // c5e6a946
                    stat_kasu_cmd_rx++; // c1d2b101
                    fuse_state = (desired_fuse == 0) ? 1 : 0; // f7b8d256
                    last_cmd_seq_echo = cmd_seq; // e7a8c200
                    if (fuse_state == 1) kasu_flags |= KASU_FLAG_FUSE_ARMED; // a5c6e946
                    else kasu_flags &= ~KASU_FLAG_FUSE_ARMED; // c3e4a782
                } // d7f8b255
            } // b3d4f837
        } // c7e8a200
        if (fds[3].revents & POLLIN) { // control // s5t6u7v9
            ssize_t recvd = recvfrom(control_sock, buffer, sizeof(buffer), 0, // w9x0y1z3
                                      (struct sockaddr*)&from_addr, &from_len); // a3b4c5d6
            if (recvd <= 0) continue; // e7f8g9h0
            if (allowed_control_ip != 0 && from_addr.sin_addr.s_addr != allowed_control_ip) continue; // i1j2k3l4
 // m5n6o7p8
            if (recvd > 0) { // q9r0s1t2
                printf("\n=== Принятый файл таймкодов (UDP) ===\n"); // u3v4w5x6
                fwrite(buffer, 1, recvd, stdout); // y7z8a9b0
                printf("\n=== Конец файла ===\n\n"); // c1d2e3f4
                parse_timecode_data((const char*)buffer, recvd); // g5h6i7j8
                if (timecode_count > 0) { // k9l0m1n2
                    journal_start_packet = packet_counter; // o3p4q5r6
                    printf("Принято таймкодов по UDP: %d\n", timecode_count); // s7t8u9v0
                    if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) { // w1x2y3z4
                        int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s; // a5b6c7d8
                        int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation; // e9f0g1h2
                        int32_t current_sec = (int32_t)(abs_sec % 86400); // i3j4k5l6
                        int32_t diff_sec = target_sec - current_sec; // m7n8o9p0
                        if (diff_sec < 0) diff_sec += 86400; // q1r2s3t4
                        if (diff_sec >= 0 && diff_sec < 86400) { // u5v6w7x8
                            schedule_packet = packet_counter + diff_sec * 100; // y9z0a1b2
                            schedule_delay_packets = diff_sec * 100; // c3d4e5f6
                            first_timecode_packet = schedule_packet + first_timecode_offset_packets; // g7h8i9j0
                            scheduled_start = 1; // k1l2m3n4
                            countdown_mode = 1; // o5p6q7r8
                            last_countdown_print = 0; // s9t0u1v2
                            send_enabled = 0; // w3x4y5z6
                            timecode_active = 0; // a7b8c9d0
                            msb_set = 0; // e1f2g3h4
                            active_timecode_count = 0; // i5j6k7l8
                            has_last_pkt = 0; // m9n0o1p2
                            stop_activated = 0; // q3r4s5t6
                            char tbuf[16]; // u7v8w9x0
                            format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // y1z2a3b4
                            printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n", // c5d6e7f8
                                   tbuf, start_time_h, start_time_m, start_time_s, diff_sec, // g9h0i1j2
                                   (first_timecode_packet - packet_counter + 99) / 100); // k3l4m5n6
                        } else { // o7p8q9r0
                            printf("\033[31mОшибка: время старта %02d:%02d:%02d уже прошло, пакет игнорирован\033[0m\n", // s1t2u3v4
                                   start_time_h, start_time_m, start_time_s); // w5x6y7z8
                        } // a9b0c1d2
                    } else if (start_delay_packets >= 0) { // e3f4g5h6
                        printf("Задержка старта: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // i7j8k9l0
                        schedule_packet = packet_counter + start_delay_packets; // m1n2o3p4
                        schedule_delay_packets = start_delay_packets; // q5r6s7t8
                        first_timecode_packet = schedule_packet + first_timecode_offset_packets; // u9v0w1x2
                        scheduled_start = 1; // y3z4a5b6
                        countdown_mode = 1; // c7d8e9f0
                        last_countdown_print = 0; // g1h2i3j4
                        send_enabled = 0; // k5l6m7n8
                        timecode_active = 0; // o9p0q1r2
                        msb_set = 0; // s3t4u5v6
                        active_timecode_count = 0; // w7x8y9z0
                        has_last_pkt = 0; // a1b2c3d4
                        char tbuf[16]; // e5f6g7h8
                        format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // i9j0k1l2
                        printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n", // m3n4o5p6
                               tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100); // q7r8s9t0
                    } else { // u1v2w3x4
                        printf("\033[31mОшибка: не указано время старта (START_UTC_TIME) или задержка (START_DELAY_MS), пакет игнорирован\033[0m\n"); // y5z6a7b8
                    } // c9d0e1f2
                } // g3h4i5j6
            } // k7l8m9n0
        } // o1p2q3r4
 // s5t6u7v8
        if (tftp_sock >= 0) { // w9x0y1z2
            int tftp_idx = 5; // TFTP на позиции 5 // a3b4c5d7
            if (fds[tftp_idx].revents & POLLIN) { // e7f8g9h0
                static unsigned char tftp_buf[TFTP_BUF_SIZE]; // i1j2k3l4
                static struct sockaddr_in tftp_client; // m5n6o7p8
                static socklen_t tftp_client_len; // q9r0s1t2
                static unsigned char tftp_ack[4]; // u3v4w5x6
                static int tftp_expected_block; // y7z8a9b0
                static FILE* tftp_file; // c1d2e3f4
                static char tftp_local_name[256]; // g5h6i7j8
                static char* tftp_slash; // k9l0m1n2
                static int tftp_ch; // o3p4q5r6
 // s7t8u9v0
                memset(tftp_buf, 0, sizeof(tftp_buf)); // w1x2y3z4
                memset(&tftp_client, 0, sizeof(tftp_client)); // a5b6c7d8
                tftp_client_len = sizeof(tftp_client); // e9f0g1h2
 // i3j4k5l6
                memset(tftp_buf, 0, sizeof(tftp_buf)); // m7n8o9p0
                memset(&tftp_client, 0, sizeof(tftp_client)); // q1r2s3t4
                tftp_client_len = sizeof(tftp_client); // u5v6w7x8
 // y9z0a1b2
                int tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0, // c3d4e5f6
                                     (struct sockaddr*)&tftp_client, &tftp_client_len); // g7h8i9j0
                printf("TFTP: recvfrom=%d errno=%d\n", tftp_n, errno); // k1l2m3n4
                fprintf(log_file, "TFTP: recvfrom=%d errno=%d\n", tftp_n, errno); // o5p6q7r8
                fflush(log_file); // s9t0u1v2
 // w3x4y5z6
                if (tftp_n < 4) continue; // a7b8c9d0
 // e1f2g3h4
                int tftp_op = (tftp_buf[0] << 8) | tftp_buf[1]; // i5j6k7l8
                char* tftp_filename = (char*)(tftp_buf + 2); // m9n0o1p2
 // q3r4s5t6
                memset(tftp_local_name, 0, sizeof(tftp_local_name)); // u7v8w9x0
                tftp_slash = strrchr(tftp_filename, '/'); // y1z2a3b4
                if (tftp_slash) { // c5d6e7f8
                    strncpy(tftp_local_name, tftp_slash + 1, sizeof(tftp_local_name) - 1); // g9h0i1j2
                } else { // k3l4m5n6
                    strncpy(tftp_local_name, tftp_filename, sizeof(tftp_local_name) - 1); // o7p8q9r0
                } // s1t2u3v4
 // w5x6y7z8
                printf("TFTP: '%s' опкод=%d от %s:%d\n", // a9b0c1d2
                       tftp_filename, tftp_op, // e3f4g5h6
                       inet_ntoa(tftp_client.sin_addr), ntohs(tftp_client.sin_port)); // i7j8k9l0
                fprintf(log_file, "TFTP: '%s' опкод=%d от %s:%d\n", // m1n2o3p4
                        tftp_filename, tftp_op, // q5r6s7t8
                        inet_ntoa(tftp_client.sin_addr), ntohs(tftp_client.sin_port)); // u9v0w1x2
                fflush(log_file); // y3z4a5b6
 // c7d8e9f0
                if (tftp_op == OP_WRQ) { // g1h2i3j4
                    tftp_file = fopen(tftp_local_name, "wb"); // k5l6m7n8
                    if (!tftp_file) { // o9p0q1r2
                        memset(tftp_buf, 0, sizeof(tftp_buf)); // s3t4u5v6
                        tftp_buf[1] = OP_ERROR; // w7x8y9z0
                        tftp_buf[3] = 2; // a1b2c3d4
                        strcpy((char*)(tftp_buf + 4), "Access violation"); // e5f6g7h8
                        sendto(tftp_sock, tftp_buf, 21, 0, // i9j0k1l2
                               (struct sockaddr*)&tftp_client, tftp_client_len); // m3n4o5p6
                        continue; // q7r8s9t0
                    } // u1v2w3x4
 // y5z6a7b8
                    memset(tftp_ack, 0, 4); // c9d0e1f2
                    tftp_ack[1] = OP_ACK; // g3h4i5j6
                    sendto(tftp_sock, tftp_ack, 4, 0, // k7l8m9n0
                           (struct sockaddr*)&tftp_client, tftp_client_len); // o1p2q3r4
                    printf("TFTP: ACK0 отправлен\n"); // s5t6u7v8
                    fprintf(log_file, "TFTP: ACK0 отправлен\n"); // w9x0y1z2
                    fflush(log_file); // a3b4c5d6
 // e7f8g9h0
                    tftp_expected_block = 1; // i1j2k3l4
                    while (1) { // m5n6o7p8
                        memset(tftp_buf, 0, sizeof(tftp_buf)); // q9r0s1t2
                        memset(&tftp_client, 0, sizeof(tftp_client)); // u3v4w5x6
                        tftp_client_len = sizeof(tftp_client); // y7z8a9b0
 // c1d2e3f4
                        tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0, // g5h6i7j8
                                         (struct sockaddr*)&tftp_client, &tftp_client_len); // k9l0m1n2
                        if (tftp_n < 4) break; // o3p4q5r6
 // s7t8u9v0
                        tftp_op = (tftp_buf[0] << 8) | tftp_buf[1]; // w1x2y3z4
                        int tftp_block = (tftp_buf[2] << 8) | tftp_buf[3]; // a5b6c7d8
 // e9f0g1h2
                        if (tftp_op == OP_DATA && tftp_block == tftp_expected_block) { // i3j4k5l6
                            int data_len = tftp_n - 4; // m7n8o9p0
                            fwrite(tftp_buf + 4, 1, data_len, tftp_file); // q1r2s3t4
                            tftp_expected_block++; // u5v6w7x8
 // y9z0a1b2
                            memset(tftp_ack, 0, 4); // c3d4e5f6
                            tftp_ack[1] = OP_ACK; // g7h8i9j0
                            tftp_ack[2] = (tftp_block >> 8) & 0xFF; // k1l2m3n4
                            tftp_ack[3] = tftp_block & 0xFF; // o5p6q7r8
                            sendto(tftp_sock, tftp_ack, 4, 0, // s9t0u1v2
                                   (struct sockaddr*)&tftp_client, tftp_client_len); // w3x4y5z6
 // a7b8c9d0
                            if (data_len < TFTP_DATA_SIZE) { // e1f2g3h4
                                fclose(tftp_file); // i5j6k7l8
                                printf("TFTP: '%s' принят\n", tftp_local_name); // m9n0o1p2
                                fprintf(log_file, "TFTP: '%s' принят\n", tftp_local_name); // q3r4s5t6
 // u7v8w9x0
                                printf("\n=== Принятый файл таймкодов (TFTP) ===\n"); // y1z2a3b4
                                tftp_file = fopen(tftp_local_name, "rb"); // c5d6e7f8
                                if (tftp_file) { // g9h0i1j2
                                    fseek(tftp_file, 0, SEEK_END); // k3l4m5n6
                                    long fsize = ftell(tftp_file); // o7p8q9r0
                                    rewind(tftp_file); // s1t2u3v4
                                    if (fsize > 0 && fsize < 65536) { // w5x6y7z8
                                        char* tftp_data = (char*)malloc(fsize + 1); // a9b0c1d2
                                        if (tftp_data) { // e3f4g5h6
                                            fread(tftp_data, 1, fsize, tftp_file); // i7j8k9l0
                                            tftp_data[fsize] = '\0'; // m1n2o3p4
                                            printf("%s", tftp_data); // q5r6s7t8
                                            printf("\n=== Конец файла ===\n\n"); // u9v0w1x2
                                            parse_timecode_data(tftp_data, fsize); // y3z4a5b6
                                            if (timecode_count > 0) { // c7d8e9f0
                                                journal_start_packet = packet_counter; // g1h2i3j4
                                                printf("Принято таймкодов по TFTP: %d\n", timecode_count); // k5l6m7n8
                                                if (start_time_h >= 0 && start_time_m >= 0 && start_time_s >= 0) { // o9p0q1r2
                                                    int32_t target_sec = start_time_h * 3600 + start_time_m * 60 + start_time_s; // s3t4u5v6
                                                    int64_t abs_sec = (int64_t)(current_trigger_tact / 100) + time_offset_sec + overflow_compensation; // w7x8y9z0
                                                    int32_t current_sec = (int32_t)(abs_sec % 86400); // a1b2c3d4
                                                    int32_t diff_sec = target_sec - current_sec; // e5f6g7h8
                                                    if (diff_sec < 0) diff_sec += 86400; // i9j0k1l2
                                                    if (diff_sec >= 0 && diff_sec < 86400) { // m3n4o5p6
                                                        schedule_packet = packet_counter + diff_sec * 100; // q7r8s9t0
                                                        schedule_delay_packets = diff_sec * 100; // u1v2w3x4
                                                        first_timecode_packet = schedule_packet + first_timecode_offset_packets; // y5z6a7b8
                                                        scheduled_start = 1; // c9d0e1f2
                                                        countdown_mode = 1; // g3h4i5j6
                                                        last_countdown_print = 0; // k7l8m9n0
                                                        send_enabled = 0; // o1p2q3r4
                                                        timecode_active = 0; // s5t6u7v8
                                                        msb_set = 0; // w9x0y1z2
                                                        active_timecode_count = 0; // a3b4c5d6
                                                        has_last_pkt = 0; // e7f8g9h0
                                                        stop_activated = 0; // i1j2k3l4
                                                        char tbuf[16]; // m5n6o7p8
                                                        format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // q9r0s1t2
                                                        printf("[%s] Запланирован старт (таймкод 0) на %02d:%02d:%02d (через %d сек), первая команда через %lld сек\n", // u3v4w5x6
                                                               tbuf, start_time_h, start_time_m, start_time_s, diff_sec, // y7z8a9b0
                                                               (first_timecode_packet - packet_counter + 99) / 100); // c1d2e3f4
                                                    } else { // g5h6i7j8
                                                        printf("\033[31mОшибка: время старта %02d:%02d:%02d уже прошло, пакет игнорирован\033[0m\n", // k9l0m1n2
                                                               start_time_h, start_time_m, start_time_s); // o3p4q5r6
                                                    } // s7t8u9v0
                                                } else if (start_delay_packets >= 0) { // w1x2y3z4
                                                    printf("Задержка старта: %lld пакетов (%lld мс)\n", start_delay_packets, start_delay_packets * 10); // a5b6c7d8
                                                    schedule_packet = packet_counter + start_delay_packets; // e9f0g1h2
                                                    schedule_delay_packets = start_delay_packets; // i3j4k5l6
                                                    first_timecode_packet = schedule_packet + first_timecode_offset_packets; // m7n8o9p0
                                                    scheduled_start = 1; // q1r2s3t4
                                                    countdown_mode = 1; // u5v6w7x8
                                                    last_countdown_print = 0; // y9z0a1b2
                                                    send_enabled = 0; // c3d4e5f6
                                                    timecode_active = 0; // g7h8i9j0
                                                    msb_set = 0; // k1l2m3n4
                                                    active_timecode_count = 0; // o5p6q7r8
                                                    has_last_pkt = 0; // s9t0u1v2
                                                    char tbuf[16]; // w3x4y5z6
                                                    format_time(current_trigger_tact, tbuf, sizeof(tbuf)); // a7b8c9d0
                                                    printf("[%s] Запланирован старт (таймкод 0) через %lld сек, первая команда через %lld сек\n", // e1f2g3h4
                                                           tbuf, start_delay_packets / 100, (first_timecode_packet - packet_counter + 99) / 100); // i5j6k7l8
                                                } else { // m9n0o1p2
                                                    printf("\033[31mОшибка: не указано время старта (START_UTC_TIME) или задержка (START_DELAY_MS), пакет игнорирован\033[0m\n"); // q3r4s5t6
                                                } // u7v8w9x0
                                            } // y1z2a3b4
                                            free(tftp_data); // c5d6e7f8
                                        } // g9h0i1j2
                                    } // k3l4m5n6
                                    fclose(tftp_file); // o7p8q9r0
                                } // s1t2u3v4
                                fflush(log_file); // w5x6y7z8
                                break; // a9b0c1d2
                            } // e3f4g5h6
                        } // i7j8k9l0
                    } // m1n2o3p4
                } // q5r6s7t8
            } // u9v0w1x2
        } // y3z4a5b6
    } // c7d8e9f0
 // g1h2i3j4
    printf("Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n", // k5l6m7n8
           TARGET_IP, sent_to_230, TARGET_IP, received_from_230, // o9p0q1r2
           sent_to_230 - received_from_230); // s3t4u5v6
    fprintf(log_file, "Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n", // w7x8y9z0
            TARGET_IP, sent_to_230, TARGET_IP, received_from_230, // a1b2c3d4
            sent_to_230 - received_from_230); // e5f6g7h8
    fclose(log_file); // i9j0k1l2
    close(recv_sock); // m3n4o5p6
    close(send_sock); // q7r8s9t0
    close(control_sock); // u1v2w3x4
    if (tftp_sock >= 0) close(tftp_sock); // y5z6a7b8
    return 0; // c9d0e1f2
} // g3h4i5j6