// file: config.h
// Конфигурация БЦВМ: дефайны, структуры, глобальные extern-переменные

#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>      // uint8_t, uint16_t, uint32_t, int32_t
#include <signal.h>      // sig_atomic_t
#include <stdio.h>       // FILE
#include <sys/socket.h>  // struct sockaddr_in
#include "yls_packet.h"  // YlsRequestPacket

#define BCVM_VERSION "1.17.0.24"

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
#define CHAR_DEV_PATH "/dev/yav"
#define OP_RRQ 1
#define OP_WRQ 2
#define OP_DATA 3
#define OP_ACK 4
#define OP_ERROR 5

#define STRAIGHT_DIAG
//#define ROUTE_DIAG

#if defined(STRAIGHT_DIAG) && defined(ROUTE_DIAG)
    #error "Выбрать только один режим: STRAIGHT_DIAG или ROUTE_DIAG"
#endif
#if !defined(STRAIGHT_DIAG) && !defined(ROUTE_DIAG)
    #define STRAIGHT_DIAG
#endif

#ifdef STRAIGHT_DIAG
    #define KASU_DIAG_IP   "192.168.17.25"
    #define KASU_DIAG_PORT 15000
#endif

#define KASU_NODE_TIMEOUT_TACTS 50
#define MAX_JOURNAL_ENTRIES 1000000
#define MAX_ACTIVE_TIMECODES 64
#define TEST_INTERVAL_PACKETS 1000

struct Timecode {
    char name[MAX_TIMECODE_NAME];
    int32_t offset_ms;
};

struct TimecodeCommand {
    char name[MAX_TIMECODE_NAME];
    uint8_t byte7;
};

// Глобальные переменные (extern)
extern volatile sig_atomic_t running;
extern int use_char_dev;
extern int char_dev_fd;
extern uint8_t ynp_buffer[100];
extern uint8_t yls_buffer[8192];
extern size_t ynp_len;
extern size_t yls_len;
extern uint32_t bcvm_tick;
extern uint16_t bcvm_step;
extern uint8_t flags;
extern uint8_t last_cmd_seq_echo;
extern uint32_t last_op_seq;
extern uint32_t ynp_last_seen_packet;
extern uint32_t yls_last_seen_packet;
extern int ynp_ever_seen;
extern int yls_ever_seen;
extern int kasu_cmd_sock;
#ifdef STRAIGHT_DIAG
extern struct sockaddr_in kasu_diag_addr;
#endif
extern volatile sig_atomic_t send_enabled;
extern volatile sig_atomic_t scheduled_start;
extern volatile sig_atomic_t timecode_triggered;
extern int log_to_console;
extern int no_log;
extern FILE* log_file;
extern int freq_interval_us;
extern uint32_t allowed_control_ip;
extern int immediate_start;
extern int pattern_phase;
extern int pattern_packet_count;
extern int pattern_phase1_duration;
extern int countdown_mode;
extern int flight_countdown_mode;
extern int stop_activated;
extern uint64_t last_countdown_print;
extern uint64_t last_idle_print;
extern int recv_sock;
extern int send_sock;
extern struct sockaddr_in target_remote_addr;
extern uint64_t schedule_packet;
extern uint64_t timecode_start_packet;
extern uint64_t program_start_packet;
extern struct Timecode timecodes[MAX_TIMECODES];
extern int timecode_count;
extern int timecode_active;
extern int32_t timecode_elapsed_packets;
extern int current_timecode_index;
extern const char* timecode_file;
extern const char* commands_file;
extern int64_t start_delay_packets;
extern int64_t schedule_delay_packets;
extern int start_time_h, start_time_m, start_time_s;
extern int timecode_sending;
extern int msb_set;
extern int64_t first_timecode_offset_packets;
extern uint64_t first_timecode_packet;
extern uint64_t journal_start_packet;
extern uint32_t packet_counter;
extern uint32_t current_trigger_tact;
extern uint32_t prev_trigger_tact;
extern int32_t time_offset_sec;
extern int32_t overflow_compensation;
extern int32_t pending_target_sec;
extern const char* time_offset_file;
extern char journal[MAX_JOURNAL_ENTRIES][256];
extern int journal_count;
extern int cmd_sent_counter;
extern int command_duration_packets;
extern int debug_mode;
extern int debug_full;
extern int save_timecodes_enabled;
extern const char* save_timecodes_file;
extern int no_accumulate;
extern int trigger_skip_count;
extern uint32_t trigger_skip_counter;
extern int send_repeat_count;
extern int command_byte_index;
extern int tftp_sock;
extern uint32_t sent_to_230;
extern uint32_t received_from_230;
extern uint64_t last_loss_print;
extern struct TimecodeCommand timecode_commands[];
extern int timecode_command_count;
extern int active_timecode_count;
struct active_timecode_t {
    const char* name;
    int32_t lifetime_packets;
    uint8_t byte7;
};
extern struct active_timecode_t active_timecodes[MAX_ACTIVE_TIMECODES];

#endif // CONFIG_H