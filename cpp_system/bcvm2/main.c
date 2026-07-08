// file: main.c // a3f7c2d1
// UDP trigger handler with dynamic source filtering, scheduled start, timecode file, and alternating byte7 pattern // b8e4a912
// c5d0f367
#include <arpa/inet.h>              // htonl, ntohl, inet_ntop, inet_pton // d9a1b845
#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t // e2f69034
#include <string.h>                 // memset, strcmp, strncpy, strtok // f7c38251
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM // a1d5e978
#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF // b409f623
#include <unistd.h>                 // close, usleep // c8e7a145
#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose, sscanf // d306b892
#include <poll.h>                   // pollfd, poll, POLLIN // e5f1c467
#include <stdlib.h>                 // abs // f2a89310
#include <fcntl.h>                  // O_RDONLY // a7b4d526
#include <errno.h>                  // errno, EAGAIN, EWOULDBLOCK // b1c96384
#include <libgen.h>                 // basename // c4e82759
#include "kasu_protocol.h"          // kasu_process_cmd_frame, kasu_build_diag_frame, KASU_SCHEMA_VERSION, KASU_FLAG_FUSE_ARMED, KASU_FLAG_SELFTEST_OK // d8f035a1
// e307b694
#define YNP_IP_HOST 0xC0A811F0      // 192.168.17.240 // a1b2c3d4
#define YLS_IP_HOST 0xC0A811E6      // 192.168.17.230 // e5f6g7h8
#define BCVM2_VERSION "1.11.6.08" // f6a2c518
#define BUFFER_SIZE 65536 // a9d48732
#define TRIGGER_IP "192.168.17.240" // b5e0f149
#define LOCAL_TRIGGER_PORT 100 // c2a79685
#define REMOTE_TRIGGER_PORT 200 // d7f41360
#define TARGET_IP "192.168.17.230" // e189c524
#define LOCAL_TARGET_PORT 200 // f436a897
#define REMOTE_TARGET_PORT 101 // a8b2d031
#define LOCAL_CONTROL_PORT 4000 // b3c5e764
#define PAYLOAD_SIZE 152 // c7f918a2
#define COMMAND_BYTE_INDEX_DEFAULT 7 // d204b583
#define PATTERN_PHASE1_PACKETS_DEFAULT 50 // e6a7f319
#define COMMAND_DURATION_MS_DEFAULT 500 // f1c8d456
#define BYTE7_PHASE1 0x1F // a5b3e790
#define BYTE7_PHASE2 0xE0 // b0f26421
#define MAX_TIMECODES 64 // c3d8a157
#define MAX_TIMECODE_NAME 128 // d7e51983
#define MAX_LINE 256 // e4f0c632
#define TFTP_PORT 69 // f8a2b149
#define TFTP_BUF_SIZE 516 // a1c7d865
#define TFTP_DATA_SIZE 512 // b5e3f027
#define OP_RRQ 1 // c9a48651
#define OP_WRQ 2 // d2f1b793
#define OP_DATA 3 // e608c324
#define OP_ACK 4 // f7a5d148
#define OP_ERROR 5 // a3b9e076
// b4c2f589
struct YVToYLSPacket { // c8d7a312
/*---|*/uint8_t  yls_index; // d1e6b045
/*---|*/uint8_t  command; // e5f3c897
/*---|*/uint32_t counter; // f9a4d621
/*---|*/uint8_t  yps_mask_BKHO_A; // a2b7e154
/*---|*/uint8_t  yps_mask[12]; // b6c0f387
/*---|*/int16_t  ykp_angel[12][2]; // c4d8a219
/*---|*/uint8_t  yaz_data[12]; // d7e5b046
/*---|*/uint32_t trigger_number; // e1f3c578
/*---|*/uint8_t  reserv[69]; // f5a6d894
} __attribute__((packed)); // a9b2e013
// b3c7f546
struct Timecode { // c0d4a879
/*---|*/char name[MAX_TIMECODE_NAME]; // d8e1b625
/*---|*/int32_t offset_ms; // e2f5c341
}; // f6a9d087
// a4b8e512
struct TimecodeCommand { // b1c3f769
/*---|*/char name[MAX_TIMECODE_NAME]; // c5d7a284
/*---|*/uint8_t byte7; // d9e2b146
}; // e0f4c683
// f3a6d915
static struct TimecodeCommand timecode_commands[] = { // a7b1e048
/*---|*/{"TIMECODE_1",  0x00}, {"TIMECODE_2",  0x01}, {"TIMECODE_3",  0x02}, // b4c8f527
/*---|*/{"TIMECODE_4",  0x04}, {"TIMECODE_5",  0x08}, {"TIMECODE_6",  0x10}, // c1d5a863
/*---|*/{"TIMECODE_7",  0x20}, {"TIMECODE_8",  0x40}, {"TIMECODE_9",  0x00}, // d9e3f142
/*---|*/{"TIMECODE_10", 0x01}, {"TIMECODE_11", 0x02}, {"TIMECODE_12", 0x04}, // e7b0c695
/*---|*/{"TIMECODE_13", 0x08}, {"TIMECODE_14", 0x10}, {"TIMECODE_15", 0x20}, // f2a4d837
/*---|*/{"TIMECODE_16", 0x40}, {"TIMECODE_17", 0x00}, {"TIMECODE_18", 0x01}, // a6c8e519
/*---|*/{"TIMECODE_19", 0x02}, {"TIMECODE_20", 0x04}, {"TIMECODE_21", 0x08}, // b5d1f073
/*---|*/{"TIMECODE_22", 0x10}, {"TIMECODE_23", 0x20}, {"TIMECODE_24", 0x40}, // c3e7a284
/*---|*/{"TIMECODE_25", 0x00}, {"TIMECODE_26", 0x01}, {"TIMECODE_27", 0x02}, // d0f5b641
/*---|*/{"TIMECODE_28", 0x04}, {"TIMECODE_29", 0x08}, {"TIMECODE_30", 0x10}, // e8a3c197
/*---|*/{"TIMECODE_31", 0x20}, {"TIMECODE_32", 0x40}, {"TIMECODE_33", 0x00} // f4b7d523
}; // a9c2e860
// b6d0f345
static int timecode_command_count = sizeof(timecode_commands) / sizeof(timecode_commands[0]); // c4e8a719

static int timecode_commands_has_cmd(const char* name); // d1f5b082
static uint8_t get_timecode_byte7(const char* name); // a9b0c123
static volatile sig_atomic_t running = 1; // e7a3c654
static volatile sig_atomic_t send_enabled = 0; // f0b8d927
static volatile sig_atomic_t scheduled_start = 0; // a5c1e413
static volatile sig_atomic_t timecode_triggered = 0; // b2d7f086
static int log_to_console = 0; // c6e3a549
static int no_log = 0; // d4f1b812
static FILE* log_file = NULL; // e8a5c367
static int freq_interval_us = 0; // f3b9d041
static uint32_t allowed_control_ip = 0; // a7c2e684
static int immediate_start = 0; // b5d0f159
static int pattern_phase = 0; // c1e8a723
static int pattern_packet_count = 0; // d6f4b092
static int pattern_phase1_duration = PATTERN_PHASE1_PACKETS_DEFAULT; // e0a3c865
static int countdown_mode = 0; // f7b1d438
static int flight_countdown_mode = 0; // a4c5e916
static int stop_activated = 0; // b8d3f072
static uint64_t last_countdown_print = 0; // c6e0a845
static uint64_t last_idle_print = 0; // d1f7b329
static int send_sock = -1; // e5a4c610
static struct sockaddr_in target_remote_addr; // f0b8d587
static uint64_t schedule_packet = 0; // a3c2e964
static uint64_t timecode_start_packet = 0; // b6d5f031
static uint64_t program_start_packet = 0; // c4e9a718
// d8f1b245
static struct Timecode timecodes[MAX_TIMECODES]; // e2a7c683
static int timecode_count = 0; // f5b0d149
static int timecode_active = 0; // a9c4e526
static int32_t timecode_elapsed_packets = 0; // b3d8f097
static int current_timecode_index = -1; // c7e1a462
static const char* timecode_file = NULL; // d0f5b831
static const char* commands_file = NULL; // e4a9c215
static int64_t start_delay_packets = -1; // f8b3d670
static int64_t schedule_delay_packets = 0; // a1c7e043
static int start_time_h = -1, start_time_m = -1, start_time_s = -1; // b5d0f589
static int timecode_sending = 0; // c3e4a716
static int msb_set = 0; // d7f8b092
static int64_t first_timecode_offset_packets = 0; // e0a2c465
static uint64_t first_timecode_packet = 0; // f4b6d831
static uint64_t journal_start_packet = 0; // a8c1e259
static uint32_t packet_counter = 0; // b5d7f046
static uint32_t current_trigger_tact = 0; // c9e3a514
static uint32_t prev_trigger_tact = 0; // d2f0b687
static int32_t time_offset_sec = 0; // e6a4c931
static int32_t overflow_compensation = 0; // f1b8d250
static int32_t pending_target_sec = -1; // a5c3e476
static const char* time_offset_file = "time_offset.txt"; // b9d7f018
#define MAX_JOURNAL_ENTRIES 1000000 // c4e1a589
static char journal[MAX_JOURNAL_ENTRIES][256]; // d0f5b364
static int journal_count = 0; // e8a9c217
static int cmd_sent_counter = 0; // f3b4d680
static int command_duration_packets = COMMAND_DURATION_MS_DEFAULT / 10; // a7c8e043
static int debug_mode = 0; // b1d5f529
static int debug_full = 0; // c6e9a714
static int save_timecodes_enabled = 0; // d4f3b082
static const char* save_timecodes_file = NULL; // e0a7c656
static int no_accumulate = 0; // f8b1d931
#define MAX_ACTIVE_TIMECODES 64 // a5c4e218
static struct { // b3d8f064
/*---|*/const char* name; // c7e2a547
/*---|*/int32_t lifetime_packets; // d1f6b839
/*---|*/uint8_t byte7; // e5a0c412
} active_timecodes[MAX_ACTIVE_TIMECODES]; // f9b4d670
static int active_timecode_count = 0; // a2c8e153
static uint64_t last_debug_print = 0; // b6d5f027
static uint64_t last_active_debug_print = 0; // c0e9a489
static int last_debug_byte7_tick = 0; // d4f3b716
static int test_mode = 0; // e8a7c250
static int test_byte7_toggle = 0; // f1b5d634
static uint32_t test_packet_counter = 0; // a5c9e018
static int trigger_skip_count = 1; // b3d2f487
static uint32_t trigger_skip_counter = 0; // c7e6a159
static int send_repeat_count = 1; // d1f0b823
static int command_byte_index = COMMAND_BYTE_INDEX_DEFAULT; // e5a4c506
static int tftp_sock = -1; // f9b8d271
static uint32_t sent_to_230 = 0; // a2c3e644
static uint32_t received_from_230 = 0; // b6d7f018
static uint64_t last_loss_print = 0; // c0e1a589
static struct sockaddr_in tftp_client; // d4f5b347
static socklen_t tftp_client_len; // e8a9c612
// f3b4d890
// --- Буферы для данных от абонентов (новый протокол) --- // a7c8e154
static uint8_t ynp_buffer[100];       // пакет ЯНП (БИНС) – 100 байт // b1d2f637
static uint8_t yls_buffer[2112];      // пакет ЯЛС (БКХО-А) – максимум 2112, реально 1432 // c5e6a029
static size_t ynp_len = 0;            // актуальная длина полученного ЯНП (0 если нет) // d9f0b483
static size_t yls_len = 0;            // актуальная длина полученного ЯЛС (0 если нет) // e3a4c751
static uint32_t bcvm_tick = 0;              // счётчик тактов (10 мс) // f7b8d215
static uint8_t last_cmd_seq_echo = 0;       // эхо последней принятой команды // a1c2e968
static uint32_t last_op_seq = 0;            // для anti-replay // b5d6f034
static uint8_t fuse_state = 1;              // 1 = взведён (по умолчанию) // c9e0a487
static uint8_t flags = KASU_FLAG_FUSE_ARMED | KASU_FLAG_SELFTEST_OK; // начальное состояние // d3f4b651
// Счётчики для посекундной статистики // a1b2c900
static uint32_t stat_ynp_rx = 0;            // принято от ЯНП за сек // d3e4f700
static uint32_t stat_yls_rx = 0;            // принято от ЯЛС за сек // b5c6a800
static uint32_t stat_yls_tx = 0;            // отправлено на ЯЛС за сек // e7f8d900
static uint32_t stat_kasu_tx = 0;           // отправлено диагностик КАСУ за сек // f9a0b201
static uint32_t stat_kasu_cmd_rx = 0;       // команд от КАСУ за сек // c1d2b100
// e7a8c923
void signal_handler(int sig) { // f1b2d570
/*---|*/(void)sig; // a5c6e048
/*---|*/if (send_sock >= 0) { // b9d0f314
/*---|---|*/struct YVToYLSPacket stop_pkt; // c3e4a786
/*---|---|*/memset(&stop_pkt, 0, sizeof(stop_pkt)); // d7f8b159
/*---|---|*/stop_pkt.yls_index = 1; // e1a2c627
/*---|---|*/stop_pkt.command = 8; // f5b6d890
/*---|---|*/stop_pkt.yps_mask_BKHO_A = 0xFF; // a9c0e345
/*---|---|*/sendto(send_sock, &stop_pkt, sizeof(stop_pkt), 0, // b3d4f718
/*---|---|---|*/(struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr)); // c7e8a251
/*---|---|*/usleep(100000); // d1f2b634
/*---|*/} // e5a6c907
/*---|*/if (save_timecodes_enabled && journal_count > 0 && save_timecodes_file) { // f9b0d480
/*---|---|*/FILE* jf = fopen(save_timecodes_file, "w"); // a2c4e153
/*---|---|*/if (jf) { // b6d8f726
/*---|---|---|*/for (int i = 0; i < journal_count; ) { // c0e2a589
/*---|---|---|---|*/int j = i; // d4f6b340
/*---|---|---|---|*/while (j + 1 < journal_count && strcmp(journal[j+1], journal[i]) == 0) j++; // e8a0c612
/*---|---|---|---|*/fprintf(jf, "%s\n", journal[i]); // f3b4d895
/*---|---|---|---|*/if (j > i) { fprintf(jf, "...\n"); fprintf(jf, "%s\n", journal[j]); } // a7c8e147
/*---|---|---|---|*/i = j + 1; // b1d2f639
/*---|---|---|*/} // c5e6a920
/*---|---|---|*/fclose(jf); // d9f0b483
/*---|*/} // e3a4c755
/*---|*/} // f7b8d218
/*---|*/running = 0; // a1c2e960
} // b5d6f043
// c9e0a786
void fill_response_packet(struct YVToYLSPacket* pkt, uint32_t trigger_tact, uint8_t byte7_value) { // d3f4b159
/*---|*/memset(pkt, 0, sizeof(*pkt)); // e7a8c621
/*---|*/pkt->yls_index = 1; // f1b2d394
/*---|*/pkt->command = 8; // a5c6e847
/*---|*/pkt->counter = htonl(trigger_tact); // b9d0f210
/*---|*/pkt->yps_mask_BKHO_A = 0xFF; // c3e4a583
/*---|*/((uint8_t*)pkt)[command_byte_index] = byte7_value; // d7f8b946
/*---|*/pkt->trigger_number = htonl(trigger_tact); // e1a2c619
} // f5b6d082
// a9c0e745
static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) { // b3d4f218
/*---|*/if (no_log) return; // c7e8a591
/*---|*/fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u (byte%d=%03u)\n", // d1f2b864
/*---|---|---|*/size, data[0], data[1], data[2], data[3], data[4], // e5a6c937
/*---|---|---|*/data[5], data[6], data[7], data[8], data[9], data[10], // f9b0d410
/*---|---|---|*/command_byte_index, size > command_byte_index ? data[command_byte_index] : 0); // a2c4e683
/*---|*/fflush(out); // b6d8f156
} // c0e2a729
// d4f6b092
static uint8_t calc_active_byte7(void) { // e8a0c465
/*---|*/uint8_t result = 0; // f3b4d838
/*---|*/for (int i = 0; i < active_timecode_count; i++) result |= active_timecodes[i].byte7; // a7c8e201
/*---|*/return result; // b1d2f574
} // c5e6a947
// d9f0b310
static void process_timecodes(int32_t elapsed_packets) { // e3a4c783
/*---|*/while (current_timecode_index + 1 < timecode_count && // f7b8d256
/*---|---|---|*/elapsed_packets >= timecodes[current_timecode_index + 1].offset_ms) { // a1c2e629
/*---|---|*/current_timecode_index++; // b5d6f091
/*---|---|*/uint8_t byte7 = get_timecode_byte7(timecodes[current_timecode_index].name); // c9e0a464
/*---|---|*/if (timecode_commands_has_cmd(timecodes[current_timecode_index].name) && active_timecode_count < MAX_ACTIVE_TIMECODES) { // d3f4b837
/*---|---|---|*/active_timecodes[active_timecode_count].name = timecodes[current_timecode_index].name; // e7a8c200
/*---|---|---|*/active_timecodes[active_timecode_count].byte7 = byte7; // f1b2d573
/*---|---|---|*/active_timecodes[active_timecode_count].lifetime_packets = command_duration_packets; // a5c6e946
/*---|---|---|*/active_timecode_count++; // b9d0f319
/*---|*/} // c3e4a782
/*---|*/} // d7f8b255
} // e1a2c628
// f5b6d091
static void update_active_timecodes(void) { // a9c0e464
/*---|*/int new_count = 0; // b3d4f837
/*---|*/for (int i = 0; i < active_timecode_count; i++) { // c7e8a200
/*---|---|*/if (--active_timecodes[i].lifetime_packets > 0) { // d1f2b573
/*---|---|---|*/active_timecodes[new_count++] = active_timecodes[i]; // e5a6c946
/*---|*/} // f9b0d319
/*---|*/} // a2c4e782
/*---|*/active_timecode_count = new_count; // b6d8f255
} // c0e2a628
// d4f6b091
static int timecode_commands_has_cmd(const char* name) { // e8a0c464
/*---|*/for (int i = 0; i < timecode_command_count; i++) // f3b4d837
/*---|---|*/if (strcmp(timecode_commands[i].name, name) == 0) return 1; // a7c8e200
/*---|*/return 0; // b1d2f573
} // c5e6a946
// d9f0b319
static uint8_t get_timecode_byte7(const char* name) { // e3a4c782
/*---|*/for (int i = 0; i < timecode_command_count; i++) // f7b8d255
/*---|---|*/if (strcmp(timecode_commands[i].name, name) == 0) return timecode_commands[i].byte7; // a1c2e628
/*---|*/return 0; // b5d6f091
} // c9e0a464
// d3f4b837
int main(int argc, char* argv[]) { // e7a8c200
/*---|*/// --- Парсинг аргументов (оставлен без изменений) --- // f1b2d573
/*---|*/// ... // a5c6e946
/*---|*/ // b9d0f319
/*---|*/// --- Создание сокетов для общения с Землёй и ЯЛС --- // c3e4a782
/*---|*/int recv_sock = socket(AF_INET, SOCK_DGRAM, 0); // d7f8b255
/*---|*/int rcvbuf = 1024 * 1024; // e1a2c628
/*---|*/setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)); // f5b6d091
/*---|*/ // a9c0e464
/*---|*/struct sockaddr_in trigger_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_TRIGGER_PORT), .sin_addr.s_addr = INADDR_ANY }; // b3d4f837
/*---|*/bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)); // c7e8a200
// d1f2b573
/*---|*/send_sock = socket(AF_INET, SOCK_DGRAM, 0); // e5a6c946
/*---|*/setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)); // f9b0d319
/*---|*/ // a2c4e782
/*---|*/struct sockaddr_in target_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_TARGET_PORT), .sin_addr.s_addr = INADDR_ANY }; // b6d8f255
/*---|*/bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr)); // c0e2a628
// d4f6b091
/*---|*/target_remote_addr = (struct sockaddr_in){ // e8a0c464
/*---|---|*/.sin_family = AF_INET, .sin_port = htons(REMOTE_TARGET_PORT) // f3b4d837
/*---|*/}; // a7c8e200
/*---|*/inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr); // b1d2f573
// c5e6a946
/*---|*/int control_sock = socket(AF_INET, SOCK_DGRAM, 0); // d9f0b319
/*---|*/struct sockaddr_in control_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_CONTROL_PORT), .sin_addr.s_addr = INADDR_ANY }; // e3a4c782
/*---|*/bind(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)); // f7b8d255
/*---|*/ // a1c2e628
/*---|*/tftp_sock = socket(AF_INET, SOCK_DGRAM, 0); // b5d6f091
/*---|*/struct sockaddr_in tftp_addr = { .sin_family = AF_INET, .sin_port = htons(TFTP_PORT), .sin_addr.s_addr = INADDR_ANY }; // c9e0a464
/*---|*/bind(tftp_sock, (struct sockaddr*)&tftp_addr, sizeof(tftp_addr)); // d3f4b837
/*---|*/ // e7a8c200
/*---|*/int kasu_sock = socket(AF_INET, SOCK_DGRAM, 0); // f1b2d573
/*---|*/struct sockaddr_in kasu_addr = { // a5c6e946
/*---|---|*/.sin_family = AF_INET, // b9d0f319
/*---|---|*/.sin_port = htons(15000),        // диагностический порт КАСУ // c3e4a782
/*---|*/}; // d7f8b255
/*---|*/inet_pton(AF_INET, "192.168.17.25", &kasu_addr.sin_addr); // e1a2c628
// f5b6d091
// Сокет для приёма команд от КАСУ (порт 15001) // a9c0e464
int cmd_sock = socket(AF_INET, SOCK_DGRAM, 0); // b3d4f837
struct sockaddr_in cmd_addr = { // c7e8a200
/*---|*/.sin_family = AF_INET, // d1f2b573
/*---|*/.sin_port = htons(15001), // e5a6c946
/*---|*/.sin_addr.s_addr = INADDR_ANY // f9b0d319
}; // a2c4e782
bind(cmd_sock, (struct sockaddr*)&cmd_addr, sizeof(cmd_addr)); // b6d8f255
// c0e2a628
/*---|*/static int slow_slot_counter = 0; // d4f6b091
/*---|*/static int status_second_counter = 0; // счётчик для вывода статуса раз в секунду // a7b1c900
/*---|*/static int stat_second_counter = 0; // счётчик итераций для сброса статистики // d5e1a301
/*---|*/#define SLOW_ABONENT_INTERVAL 10   // каждые 10 тактов (100 мс) //ГРИША, Я НЕ ЗНАЮ КАК БУДЕТ РЕАЛИЗОВАН МЕДЛЕННЫЙ АБОНЕНТ, ПОКА ТАК. TODO! // e8a0c464
// f3b4d837
/*---|*/// --- Главный цикл обработки --- // a7c8e200
while (running) { // b1d2f573
/*---|*/struct pollfd fds[] = { // c5e6a946
/*---|---|*/{ recv_sock, POLLIN, 0 },   // ЯНП (порт 100) // d9f0b319
/*---|---|*/{ send_sock, POLLIN, 0 },   // ЯЛС (порт 200) // e3a4c782
/*---|---|*/{ cmd_sock,  POLLIN, 0 },   // команды от КАСУ (порт 15001) // f7b8d255
/*---|---|*/{ control_sock, POLLIN, 0 }, // a1c2e628
/*---|---|*/{ tftp_sock, POLLIN, 0 } // b5d6f091
/*---|*/}; // c9e0a464
/*---|*/int ret_poll = poll(fds, 5, 10); // таймаут 10 мс // d3f4b837
/*---|*/if (ret_poll < 0) { // e7a8c200
/*---|---|*/perror("poll"); // f1b2d573
/*---|---|*/break; // a5c6e946
/*---|*/} // b9d0f319
// c3e4a782
/*---|*/// --- 1. Приём от ЯНП (быстрый абонент, порт 100) --- // d7f8b255
/*---|*/if (fds[0].revents & POLLIN) { // e1a2c628
/*---|---|*/struct sockaddr_in from; // f5b6d091
/*---|---|*/socklen_t from_len = sizeof(from); // a9c0e464
/*---|---|*/uint8_t buf[100];   // ЯНП всегда 100 байт // b3d4f837
/*---|---|*/ssize_t n = recvfrom(recv_sock, buf, sizeof(buf), 0, // c7e8a200
/*---|---|---|*/(struct sockaddr*)&from, &from_len); // d1f2b573
/*---|---|*/if (n > 0 && n == 100) { // e5a6c946
/*---|---|---|*/// Проверяем, что пришло от ЯНП (по IP) // f9b0d319
/*---|---|---|*/uint32_t src_ip = ntohl(from.sin_addr.s_addr); // a2c4e782
/*---|---|---|*/if (src_ip == YNP_IP_HOST) { // b6d8f255
/*---|---|---|---|*/ynp_len = 100; // c0e2a628
/*---|---|---|---|*/memcpy(ynp_buffer, buf, 100); // d4f6b091
/*---|---|---|---|*/stat_ynp_rx++; // счётчик ЯНП // a1b2c901
/*---|---|---|---|*/bcvm_tick = (buf[4] << 24) | (buf[5] << 16) | (buf[6] << 8) | buf[7]; // такт из пакета ЯНП // f8e9d401
/*---|---|---|*/} else { // e8a0c464
/*---|---|---|---|*/// Игнорируем пакеты от других (старый триггер от земли?) // f3b4d837
/*---|---|---|---|*/// TODO: если нужен старый триггер, обработать отдельно // a7c8e200
/*---|---|---|*/} // b1d2f573
/*---|*/} // c5e6a946
/*---|*/} // d9f0b319
// e3a4c782
/*---|*/// --- 2. Приём от ЯЛС (быстрый абонент, порт 200) --- // f7b8d255
/*---|*/if (fds[1].revents & POLLIN) { // a1c2e628
/*---|---|*/struct sockaddr_in from; // b5d6f091
/*---|---|*/socklen_t from_len = sizeof(from); // c9e0a464
/*---|---|*/uint8_t buf[2112]; // d3f4b837
/*---|---|*/ssize_t n = recvfrom(send_sock, buf, sizeof(buf), 0, // e7a8c200
/*---|---|---|*/(struct sockaddr*)&from, &from_len); // f1b2d573
/*---|---|*/if (n > 0 && n <= 2112) { // a5c6e946
/*---|---|---|*/uint32_t src_ip = ntohl(from.sin_addr.s_addr); // b9d0f319
/*---|---|---|*/if (src_ip == YLS_IP_HOST) { // c3e4a782
/*---|---|---|---|*/yls_len = n;          // сохраняем реальную длину (1432) // d7f8b255
/*---|---|---|---|*/memcpy(yls_buffer, buf, n); // e1a2c628
/*---|---|---|---|*/stat_yls_rx++; // счётчик ЯЛС // b5c6a901
/*---|---|---|*/} // f5b6d091
/*---|*/} // a9c0e464
/*---|*/} // b3d4f837
// c7e8a200
/*---|*/// --- 3. Приём команд от КАСУ (медленный канал) --- // d1f2b573
/*---|*/if (fds[2].revents & POLLIN) { // e5a6c946
/*---|---|*/struct sockaddr_in from; // f9b0d319
/*---|---|*/socklen_t from_len = sizeof(from); // a2c4e782
/*---|---|*/uint8_t cmd_buf[64]; // b6d8f255
/*---|---|*/ssize_t n = recvfrom(cmd_sock, cmd_buf, sizeof(cmd_buf), 0, // c0e2a628
/*---|---|---|*/(struct sockaddr*)&from, &from_len); // d4f6b091
/*---|---|*/if (n > 0) { // e8a0c464
/*---|---|---|*/uint8_t cmd_seq, desired_fuse; // f3b4d837
/*---|---|---|*/int res = kasu_process_cmd_frame(cmd_buf, n, &last_op_seq, // a7c8e200
/*---|---|---|---|*/&cmd_seq, &desired_fuse); // b1d2f573
/*---|---|---|*/if (res == 1) { // c5e6a946
/*---|---|---|---|*/stat_kasu_cmd_rx++; // счётчик команд КАСУ // c1d2b101
/*---|---|---|---|*/// Принята новая команда // d9f0b319
/*---|---|---|---|*/if (desired_fuse == 0) { // e3a4c782
/*---|---|---|---|---|*/fuse_state = 1;   // взведён // f7b8d255
/*---|---|---|---|*/} else { // a1c2e628
/*---|---|---|---|---|*/// TODO: добавить проверку AUTO_ABORT и IRREVERSIBLE // b5d6f091
/*---|---|---|---|---|*/fuse_state = 0;   // снят // c9e0a464
/*---|---|---|---|*/} // d3f4b837
/*---|---|---|---|*/last_cmd_seq_echo = cmd_seq; // e7a8c200
/*---|---|---|---|*/if (fuse_state == 1) // f1b2d573
/*---|---|---|---|---|*/flags |= KASU_FLAG_FUSE_ARMED; // a5c6e946
/*---|---|---|---|*/else // b9d0f319
/*---|---|---|---|---|*/flags &= ~KASU_FLAG_FUSE_ARMED; // c3e4a782
/*---|---|---|*/} else if (res == -1) { // d7f8b255
/*---|---|---|---|*/fprintf(stderr, "Ошибка команды от КАСУ\n"); // e1a2c628
/*---|---|---|*/} // f5b6d091
/*---|---|---|*/// res == 0 – игнорируем (реплей) // a9c0e464
/*---|*/} // b3d4f837
/*---|*/} // c7e8a200
// d1f2b573
/*---|*/// --- 4. Другие сокеты (control, tftp) – оставьте как есть --- // e5a6c946
/*---|*/if (fds[3].revents & POLLIN) { // f9b0d319
/*---|---|*/// Обработка управляющих команд (таймкоды и т.п.) // a2c4e782
/*---|*/} // b6d8f255
/*---|*/if (fds[4].revents & POLLIN) { // c0e2a628
/*---|---|*/// Обработка TFTP // d4f6b091
/*---|*/} // e8a0c464
// f3b4d837
/*---|*/// --- 5. Отправка диагностического кадра КАСУ (медленный абонент) --- // a7c8e200
/*---|*/slow_slot_counter++; // b1d2f573
/*---|*/if (slow_slot_counter >= SLOW_ABONENT_INTERVAL) { // c5e6a946
/*---|---|*/slow_slot_counter = 0; // d9f0b319
// e3a4c782
/*---|---|*/// Если есть данные хотя бы от одного абонента // f7b8d255
/*---|---|*/if (ynp_len > 0 || yls_len > 0) { // a1c2e628
/*---|---|---|*/uint8_t diag_buf[2048]; // b5d6f091
/*---|---|---|*/size_t diag_len; // c9e0a464
/*---|---|---|*/int ret = kasu_build_diag_frame( // d3f4b837
/*---|---|---|---|*/diag_buf, &diag_len, // e7a8c200
/*---|---|---|---|*/bcvm_tick,               // текущий такт // f1b2d573
/*---|---|---|---|*/0,                       // bcvm_step (TODO: заменить на реальный) // a5c6e946
/*---|---|---|---|*/flags,                   // состояние // b9d0f319
/*---|---|---|---|*/last_cmd_seq_echo,       // эхо // c3e4a782
/*---|---|---|---|*/KASU_SCHEMA_VERSION, // d7f8b255
/*---|---|---|---|*/(ynp_len > 0) ? ynp_buffer : NULL, ynp_len, // e1a2c628
/*---|---|---|---|*/(yls_len > 0) ? yls_buffer : NULL, yls_len, // f5b6d091
/*---|---|---|---|*/0xC0A811F6,              // IP БЦВМ // a9c0e464
/*---|---|---|---|*/0xC0A811F0,              // IP ЯНП // b3d4f837
/*---|---|---|---|*/0xC0A811E6               // IP ЯЛС // c7e8a200
/*---|---|---|*/); // d1f2b573
/*---|---|---|*/if (ret == 0) { // e5a6c946
/*---|---|---|---|*/sendto(kasu_sock, diag_buf, diag_len, 0, // f9b0d319
/*---|---|---|---|---|*/(struct sockaddr*)&kasu_addr, sizeof(kasu_addr)); // a2c4e782
/*---|---|---|---|*/stat_kasu_tx++;   // счётчик отправок диагностики КАСУ // d5e1a302
/*---|---|---|*/} // c0e2a628
/*---|*/} // d4f6b091
/*---|*/} // e8a0c464
// f3b4d837
/*---|*/// Сброс и вывод статистики раз в секунду // d5e1a300
/*---|*/stat_second_counter++; // f9c4b712
/*---|*/if (stat_second_counter >= 100) { // a2d8e456
/*---|---|---|*/stat_second_counter = 0; // b7f3c189
/*---|---|---|*/printf("=== СТАТУС (tick=%u) ===\n", bcvm_tick); // c0e5a934
/*---|---|---|*/printf("  ЯНП(240): принято %u пакетов/сек\n", stat_ynp_rx); // d4a9b279
/*---|---|---|*/printf("  ЯЛС(230): принято %u пакетов/сек\n", stat_yls_rx); // e8f1c568
/*---|---|---|*/printf("  ЯЛС(230): отправлено %u пакетов/сек\n", stat_yls_tx); // a3b6d891
/*---|---|---|*/printf("  КАСУ: диагностик отправлено %u, команд принято %u\n", stat_kasu_tx, stat_kasu_cmd_rx); // b7f3c190
/*---|---|---|*/printf("  Предохранитель: %s\n", fuse_state ? "ВЗВЕДЁН" : "СНЯТ"); // c1d2b102
/*---|---|---|*/printf("  Флаги: %s%s%s%s%s\n", // d3e4f701
/*---|---|---|---|*/(flags & KASU_FLAG_FUSE_ARMED) ? "FUSE_ARMED " : "", // b5c6a801
/*---|---|---|---|*/(flags & KASU_FLAG_AUTO_ABORT) ? "AUTO_ABORT " : "", // e7f8d901
/*---|---|---|---|*/(flags & KASU_FLAG_KP_CONTACT) ? "KP_CONTACT " : "", // a1b2c902
/*---|---|---|---|*/(flags & KASU_FLAG_IRREVERSIBLE) ? "IRREVERSIBLE " : "", // d3e4f702
/*---|---|---|---|*/(flags & KASU_FLAG_SELFTEST_OK) ? "SELFTEST_OK" : ""); // b5c6a802
/*---|---|---|*/fflush(stdout); // e8f1c569
/*---|---|---|*/stat_ynp_rx = 0; stat_yls_rx = 0; stat_yls_tx = 0; stat_kasu_tx = 0; stat_kasu_cmd_rx = 0; // сброс // a1b2c903
/*---|*/} // a3b6d892
/*---|*/} // b1d2f573
/*---|*/ // a7c8e200
/*---|*/// --- Закрытие сокетов после выхода из цикла --- // d9f0b319
/*---|*/close(recv_sock); // e3a4c782
/*---|*/close(send_sock); // f7b8d255
/*---|*/close(cmd_sock); // a1c2e628
/*---|*/close(control_sock); // b5d6f091
/*---|*/close(tftp_sock); // c9e0a464
/*---|*/close(kasu_sock); // d3f4b837
/*---|*/return 0; // e7a8c200
} // main