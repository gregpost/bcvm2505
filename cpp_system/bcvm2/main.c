/*001 bcvm2/main.c|*/// file: main.c
/*002 bcvm2/main.c|*/// UDP trigger handler with dynamic source filtering, scheduled start, timecode file, and alternating byte7 pattern
/*003 bcvm2/main.c|*/
/*004 bcvm2/main.c|*/#include <arpa/inet.h>              // htonl, ntohl, inet_ntop, inet_pton
/*005 bcvm2/main.c|*/#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t
/*006 bcvm2/main.c|*/#include <string.h>                 // memset, strcmp, strncpy, strtok
/*007 bcvm2/main.c|*/#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM
/*008 bcvm2/main.c|*/#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF
/*009 bcvm2/main.c|*/#include <unistd.h>                 // close, usleep
/*010 bcvm2/main.c|*/#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose, sscanf
/*011 bcvm2/main.c|*/#include <poll.h>                   // pollfd, poll, POLLIN
/*012 bcvm2/main.c|*/#include <stdlib.h>                 // abs
/*013 bcvm2/main.c|*/#include <fcntl.h>                  // O_RDONLY
/*014 bcvm2/main.c|*/#include <errno.h>                  // errno, EAGAIN, EWOULDBLOCK
/*015 bcvm2/main.c|*/#include <libgen.h>                 // basename
/*016 bcvm2/main.c|*/#include "kasu_protocol.h"
/*017 bcvm2/main.c|*/
/*018 bcvm2/main.c|*/#define BCVM2_VERSION "1.11.6.03" //параллельная правка
/*019 bcvm2/main.c|*/#define BUFFER_SIZE 65536
/*020 bcvm2/main.c|*/#define TRIGGER_IP "192.168.17.240"
/*021 bcvm2/main.c|*/#define LOCAL_TRIGGER_PORT 100
/*022 bcvm2/main.c|*/#define REMOTE_TRIGGER_PORT 200
/*023 bcvm2/main.c|*/#define TARGET_IP "192.168.17.230"
/*024 bcvm2/main.c|*/#define LOCAL_TARGET_PORT 200
/*025 bcvm2/main.c|*/#define REMOTE_TARGET_PORT 101
/*026 bcvm2/main.c|*/#define LOCAL_CONTROL_PORT 4000
/*027 bcvm2/main.c|*/#define PAYLOAD_SIZE 152
/*028 bcvm2/main.c|*/#define COMMAND_BYTE_INDEX_DEFAULT 7
/*029 bcvm2/main.c|*/#define PATTERN_PHASE1_PACKETS_DEFAULT 50
/*030 bcvm2/main.c|*/#define COMMAND_DURATION_MS_DEFAULT 500
/*031 bcvm2/main.c|*/#define BYTE7_PHASE1 0x1F
/*032 bcvm2/main.c|*/#define BYTE7_PHASE2 0xE0
/*033 bcvm2/main.c|*/#define MAX_TIMECODES 64
/*034 bcvm2/main.c|*/#define MAX_TIMECODE_NAME 128
/*035 bcvm2/main.c|*/#define MAX_LINE 256
/*036 bcvm2/main.c|*/#define TFTP_PORT 69
/*037 bcvm2/main.c|*/#define TFTP_BUF_SIZE 516
/*038 bcvm2/main.c|*/#define TFTP_DATA_SIZE 512
/*039 bcvm2/main.c|*/#define OP_RRQ 1
/*040 bcvm2/main.c|*/#define OP_WRQ 2
/*041 bcvm2/main.c|*/#define OP_DATA 3
/*042 bcvm2/main.c|*/#define OP_ACK 4
/*043 bcvm2/main.c|*/#define OP_ERROR 5
/*044 bcvm2/main.c|*/
/*045 bcvm2/main.c|*/struct YVToYLSPacket {
/*046 bcvm2/main.c|---|*/uint8_t  yls_index;
/*047 bcvm2/main.c|---|*/uint8_t  command;
/*048 bcvm2/main.c|---|*/uint32_t counter;
/*049 bcvm2/main.c|---|*/uint8_t  yps_mask_BKHO_A;
/*050 bcvm2/main.c|---|*/uint8_t  yps_mask[12];
/*051 bcvm2/main.c|---|*/int16_t  ykp_angel[12][2];
/*052 bcvm2/main.c|---|*/uint8_t  yaz_data[12];
/*053 bcvm2/main.c|---|*/uint32_t trigger_number;
/*054 bcvm2/main.c|---|*/uint8_t  reserv[69];
/*055 bcvm2/main.c|*/} __attribute__((packed));
/*056 bcvm2/main.c|*/
/*057 bcvm2/main.c|*/struct Timecode {
/*058 bcvm2/main.c|---|*/char name[MAX_TIMECODE_NAME];
/*059 bcvm2/main.c|---|*/int32_t offset_ms;
/*060 bcvm2/main.c|*/};
/*061 bcvm2/main.c|*/
/*062 bcvm2/main.c|*/struct TimecodeCommand {
/*063 bcvm2/main.c|---|*/char name[MAX_TIMECODE_NAME];
/*064 bcvm2/main.c|---|*/uint8_t byte7;
/*065 bcvm2/main.c|*/};
/*066 bcvm2/main.c|*/
/*067 bcvm2/main.c|*/static struct TimecodeCommand timecode_commands[] = {
/*068 bcvm2/main.c|---|*/{"TIMECODE_1",  0x00}, {"TIMECODE_2",  0x01}, {"TIMECODE_3",  0x02},
/*069 bcvm2/main.c|---|*/{"TIMECODE_4",  0x04}, {"TIMECODE_5",  0x08}, {"TIMECODE_6",  0x10},
/*070 bcvm2/main.c|---|*/{"TIMECODE_7",  0x20}, {"TIMECODE_8",  0x40}, {"TIMECODE_9",  0x00},
/*071 bcvm2/main.c|---|*/{"TIMECODE_10", 0x01}, {"TIMECODE_11", 0x02}, {"TIMECODE_12", 0x04},
/*072 bcvm2/main.c|---|*/{"TIMECODE_13", 0x08}, {"TIMECODE_14", 0x10}, {"TIMECODE_15", 0x20},
/*073 bcvm2/main.c|---|*/{"TIMECODE_16", 0x40}, {"TIMECODE_17", 0x00}, {"TIMECODE_18", 0x01},
/*074 bcvm2/main.c|---|*/{"TIMECODE_19", 0x02}, {"TIMECODE_20", 0x04}, {"TIMECODE_21", 0x08},
/*075 bcvm2/main.c|---|*/{"TIMECODE_22", 0x10}, {"TIMECODE_23", 0x20}, {"TIMECODE_24", 0x40},
/*076 bcvm2/main.c|---|*/{"TIMECODE_25", 0x00}, {"TIMECODE_26", 0x01}, {"TIMECODE_27", 0x02},
/*077 bcvm2/main.c|---|*/{"TIMECODE_28", 0x04}, {"TIMECODE_29", 0x08}, {"TIMECODE_30", 0x10},
/*078 bcvm2/main.c|---|*/{"TIMECODE_31", 0x20}, {"TIMECODE_32", 0x40}, {"TIMECODE_33", 0x00}
/*079 bcvm2/main.c|*/};
/*080 bcvm2/main.c|*/
/*081 bcvm2/main.c|*/static int timecode_command_count = sizeof(timecode_commands) / sizeof(timecode_commands[0]);
/*082 bcvm2/main.c|*/
/*083 bcvm2/main.c|*/static volatile sig_atomic_t running = 1;
/*084 bcvm2/main.c|*/static volatile sig_atomic_t send_enabled = 0;
/*085 bcvm2/main.c|*/static volatile sig_atomic_t scheduled_start = 0;
/*086 bcvm2/main.c|*/static volatile sig_atomic_t timecode_triggered = 0;
/*087 bcvm2/main.c|*/static int log_to_console = 0;
/*088 bcvm2/main.c|*/static int no_log = 0;
/*089 bcvm2/main.c|*/static FILE* log_file = NULL;
/*090 bcvm2/main.c|*/static int freq_interval_us = 0;
/*091 bcvm2/main.c|*/static uint32_t allowed_control_ip = 0;
/*092 bcvm2/main.c|*/static int immediate_start = 0;
/*093 bcvm2/main.c|*/static int pattern_phase = 0;
/*094 bcvm2/main.c|*/static int pattern_packet_count = 0;
/*095 bcvm2/main.c|*/static int pattern_phase1_duration = PATTERN_PHASE1_PACKETS_DEFAULT;
/*096 bcvm2/main.c|*/static int countdown_mode = 0;
/*097 bcvm2/main.c|*/static int flight_countdown_mode = 0;
/*098 bcvm2/main.c|*/static int stop_activated = 0;
/*099 bcvm2/main.c|*/static uint64_t last_countdown_print = 0;
/*100 bcvm2/main.c|*/static uint64_t last_idle_print = 0;
/*101 bcvm2/main.c|*/static int send_sock = -1;
/*102 bcvm2/main.c|*/static struct sockaddr_in target_remote_addr;
/*103 bcvm2/main.c|*/static uint64_t schedule_packet = 0;
/*104 bcvm2/main.c|*/static uint64_t timecode_start_packet = 0;
/*105 bcvm2/main.c|*/static uint64_t program_start_packet = 0;
/*106 bcvm2/main.c|*/
/*107 bcvm2/main.c|*/static struct Timecode timecodes[MAX_TIMECODES];
/*108 bcvm2/main.c|*/static int timecode_count = 0;
/*109 bcvm2/main.c|*/static int timecode_active = 0;
/*110 bcvm2/main.c|*/static int32_t timecode_elapsed_packets = 0;
/*111 bcvm2/main.c|*/static int current_timecode_index = -1;
/*112 bcvm2/main.c|*/static const char* timecode_file = NULL;
/*113 bcvm2/main.c|*/static const char* commands_file = NULL;
/*114 bcvm2/main.c|*/static int64_t start_delay_packets = -1;
/*115 bcvm2/main.c|*/static int64_t schedule_delay_packets = 0;
/*116 bcvm2/main.c|*/static int start_time_h = -1, start_time_m = -1, start_time_s = -1;
/*117 bcvm2/main.c|*/static int timecode_sending = 0;
/*118 bcvm2/main.c|*/static int msb_set = 0;
/*119 bcvm2/main.c|*/static int64_t first_timecode_offset_packets = 0;
/*120 bcvm2/main.c|*/static uint64_t first_timecode_packet = 0;
/*121 bcvm2/main.c|*/static uint64_t journal_start_packet = 0;
/*122 bcvm2/main.c|*/static uint32_t packet_counter = 0;
/*123 bcvm2/main.c|*/static uint32_t current_trigger_tact = 0;
/*124 bcvm2/main.c|*/static uint32_t prev_trigger_tact = 0;
/*125 bcvm2/main.c|*/static int32_t time_offset_sec = 0;
/*126 bcvm2/main.c|*/static int32_t overflow_compensation = 0;
/*127 bcvm2/main.c|*/static int32_t pending_target_sec = -1;
/*128 bcvm2/main.c|*/static const char* time_offset_file = "time_offset.txt";
/*129 bcvm2/main.c|*/#define MAX_JOURNAL_ENTRIES 1000000
/*130 bcvm2/main.c|*/static char journal[MAX_JOURNAL_ENTRIES][256];
/*131 bcvm2/main.c|*/static int journal_count = 0;
/*132 bcvm2/main.c|*/static int cmd_sent_counter = 0;
/*133 bcvm2/main.c|*/static int command_duration_packets = COMMAND_DURATION_MS_DEFAULT / 10;
/*134 bcvm2/main.c|*/static int debug_mode = 0;
/*135 bcvm2/main.c|*/static int debug_full = 0;
/*136 bcvm2/main.c|*/static int save_timecodes_enabled = 0;
/*137 bcvm2/main.c|*/static const char* save_timecodes_file = NULL;
/*138 bcvm2/main.c|*/static int no_accumulate = 0;
/*139 bcvm2/main.c|*/#define MAX_ACTIVE_TIMECODES 64
/*140 bcvm2/main.c|*/static struct {
/*141 bcvm2/main.c|---|*/const char* name;
/*142 bcvm2/main.c|---|*/int32_t lifetime_packets;
/*143 bcvm2/main.c|---|*/uint8_t byte7;
/*144 bcvm2/main.c|*/} active_timecodes[MAX_ACTIVE_TIMECODES];
/*145 bcvm2/main.c|*/static int active_timecode_count = 0;
/*146 bcvm2/main.c|*/static uint64_t last_debug_print = 0;
/*147 bcvm2/main.c|*/static uint64_t last_active_debug_print = 0;
/*148 bcvm2/main.c|*/static int last_debug_byte7_tick = 0;
/*149 bcvm2/main.c|*/static int test_mode = 0;
/*150 bcvm2/main.c|*/static int test_byte7_toggle = 0;
/*151 bcvm2/main.c|*/static uint32_t test_packet_counter = 0;
/*152 bcvm2/main.c|*/static int trigger_skip_count = 1;
/*153 bcvm2/main.c|*/static uint32_t trigger_skip_counter = 0;
/*154 bcvm2/main.c|*/static int send_repeat_count = 1;
/*155 bcvm2/main.c|*/static int command_byte_index = COMMAND_BYTE_INDEX_DEFAULT;
/*156 bcvm2/main.c|*/static int tftp_sock = -1;
/*157 bcvm2/main.c|*/static uint32_t sent_to_230 = 0;
/*158 bcvm2/main.c|*/static uint32_t received_from_230 = 0;
/*159 bcvm2/main.c|*/static uint64_t last_loss_print = 0;
/*160 bcvm2/main.c|*/static struct sockaddr_in tftp_client;
/*161 bcvm2/main.c|*/static socklen_t tftp_client_len;
/*162 bcvm2/main.c|*/
/*163 bcvm2/main.c|*/// --- Буферы для данных от абонентов (новый протокол) ---
/*164 bcvm2/main.c|*/static uint8_t ynp_buffer[100];       // пакет ЯНП (БИНС) – 100 байт
/*165 bcvm2/main.c|*/static uint8_t yls_buffer[2112];      // пакет ЯЛС (БКХО-А) – максимум 2112, реально 1432
/*166 bcvm2/main.c|*/static size_t ynp_len = 0;            // актуальная длина полученного ЯНП (0 если нет)
/*167 bcvm2/main.c|*/static size_t yls_len = 0;            // актуальная длина полученного ЯЛС (0 если нет)
/*168 bcvm2/main.c|*/static uint32_t bcvm_tick = 0;              // счётчик тактов (10 мс)
/*169 bcvm2/main.c|*/static uint8_t last_cmd_seq_echo = 0;       // эхо последней принятой команды
/*170 bcvm2/main.c|*/static uint32_t last_op_seq = 0;            // для anti-replay
/*171 bcvm2/main.c|*/static uint8_t fuse_state = 1;              // 1 = взведён (по умолчанию)
/*172 bcvm2/main.c|*/static uint8_t flags = KASU_FLAG_FUSE_ARMED | KASU_FLAG_SELFTEST_OK; // начальное состояние
/*173 bcvm2/main.c|*/
/*174 bcvm2/main.c|*/void signal_handler(int sig) {
/*175 bcvm2/main.c|---|*/(void)sig;
/*176 bcvm2/main.c|---|*/if (send_sock >= 0) {
/*177 bcvm2/main.c|---|---|*/struct YVToYLSPacket stop_pkt;
/*178 bcvm2/main.c|---|---|*/memset(&stop_pkt, 0, sizeof(stop_pkt));
/*179 bcvm2/main.c|---|---|*/stop_pkt.yls_index = 1;
/*180 bcvm2/main.c|---|---|*/stop_pkt.command = 8;
/*181 bcvm2/main.c|---|---|*/stop_pkt.yps_mask_BKHO_A = 0xFF;
/*182 bcvm2/main.c|---|---|*/sendto(send_sock, &stop_pkt, sizeof(stop_pkt), 0,
/*183 bcvm2/main.c|---|---|*/       (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
/*184 bcvm2/main.c|---|---|*/usleep(100000);
/*185 bcvm2/main.c|---|*/}
/*186 bcvm2/main.c|---|*/if (save_timecodes_enabled && journal_count > 0 && save_timecodes_file) {
/*187 bcvm2/main.c|---|---|*/FILE* jf = fopen(save_timecodes_file, "w");
/*188 bcvm2/main.c|---|---|*/if (jf) {
/*189 bcvm2/main.c---|---|---|*/for (int i = 0; i < journal_count; ) {
/*190 bcvm2/main.c---|---|---|---|*/int j = i;
/*191 bcvm2/main.c---|---|---|---|*/while (j + 1 < journal_count && strcmp(journal[j+1], journal[i]) == 0) j++;
/*192 bcvm2/main.c---|---|---|---|*/fprintf(jf, "%s\n", journal[i]);
/*193 bcvm2/main.c---|---|---|---|*/if (j > i) { fprintf(jf, "...\n"); fprintf(jf, "%s\n", journal[j]); }
/*194 bcvm2/main.c---|---|---|---|*/i = j + 1;
/*195 bcvm2/main.c---|---|---|*/}
/*196 bcvm2/main.c---|---|---|*/fclose(jf);
/*197 bcvm2/main.c|---|*/}
/*198 bcvm2/main.c|---|*/}
/*199 bcvm2/main.c|---|*/running = 0;
/*200 bcvm2/main.c|*/}
/*201 bcvm2/main.c|*/
/*202 bcvm2/main.c|*/void fill_response_packet(struct YVToYLSPacket* pkt, uint32_t trigger_tact, uint8_t byte7_value) {
/*203 bcvm2/main.c|---|*/memset(pkt, 0, sizeof(*pkt));
/*204 bcvm2/main.c|---|*/pkt->yls_index = 1;
/*205 bcvm2/main.c|---|*/pkt->command = 8;
/*206 bcvm2/main.c|---|*/pkt->counter = htonl(trigger_tact);
/*207 bcvm2/main.c|---|*/pkt->yps_mask_BKHO_A = 0xFF;
/*208 bcvm2/main.c|---|*/((uint8_t*)pkt)[command_byte_index] = byte7_value;
/*209 bcvm2/main.c|---|*/pkt->trigger_number = htonl(trigger_tact);
/*210 bcvm2/main.c|*/}
/*211 bcvm2/main.c|*/
/*212 bcvm2/main.c|*/static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) {
/*213 bcvm2/main.c|---|*/if (no_log) return;
/*214 bcvm2/main.c|---|*/fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u (byte%d=%03u)\n",
/*215 bcvm2/main.c|---|*/        size, data[0], data[1], data[2], data[3], data[4],
/*216 bcvm2/main.c|---|*/        data[5], data[6], data[7], data[8], data[9], data[10],
/*217 bcvm2/main.c|---|*/        command_byte_index, size > command_byte_index ? data[command_byte_index] : 0);
/*218 bcvm2/main.c|---|*/fflush(out);
/*219 bcvm2/main.c|*/}
/*220 bcvm2/main.c|*/
/*221 bcvm2/main.c|*/static uint8_t calc_active_byte7(void) {
/*222 bcvm2/main.c|---|*/uint8_t result = 0;
/*223 bcvm2/main.c|---|*/for (int i = 0; i < active_timecode_count; i++) result |= active_timecodes[i].byte7;
/*224 bcvm2/main.c|---|*/return result;
/*225 bcvm2/main.c|*/}
/*226 bcvm2/main.c|*/
/*227 bcvm2/main.c|*/static void process_timecodes(int32_t elapsed_packets) {
/*228 bcvm2/main.c|---|*/while (current_timecode_index + 1 < timecode_count &&
/*229 bcvm2/main.c|---|*/       elapsed_packets >= timecodes[current_timecode_index + 1].offset_ms) {
/*230 bcvm2/main.c|---|---|*/current_timecode_index++;
/*231 bcvm2/main.c|---|---|*/uint8_t byte7 = get_timecode_byte7(timecodes[current_timecode_index].name);
/*232 bcvm2/main.c|---|---|*/if (timecode_commands_has_cmd(timecodes[current_timecode_index].name) && active_timecode_count < MAX_ACTIVE_TIMECODES) {
/*233 bcvm2/main.c---|---|---|*/active_timecodes[active_timecode_count].name = timecodes[current_timecode_index].name;
/*234 bcvm2/main.c---|---|---|*/active_timecodes[active_timecode_count].byte7 = byte7;
/*235 bcvm2/main.c---|---|---|*/active_timecodes[active_timecode_count].lifetime_packets = command_duration_packets;
/*236 bcvm2/main.c---|---|---|*/active_timecode_count++;
/*237 bcvm2/main.c|---|*/}
/*238 bcvm2/main.c|---|*/}
/*239 bcvm2/main.c|*/}
/*240 bcvm2/main.c|*/
/*241 bcvm2/main.c|*/static void update_active_timecodes(void) {
/*242 bcvm2/main.c|---|*/int new_count = 0;
/*243 bcvm2/main.c|---|*/for (int i = 0; i < active_timecode_count; i++) {
/*244 bcvm2/main.c|---|---|*/if (--active_timecodes[i].lifetime_packets > 0) {
/*245 bcvm2/main.c---|---|---|*/active_timecodes[new_count++] = active_timecodes[i];
/*246 bcvm2/main.c|---|*/}
/*247 bcvm2/main.c|---|*/}
/*248 bcvm2/main.c|---|*/active_timecode_count = new_count;
/*249 bcvm2/main.c|*/}
/*250 bcvm2/main.c|*/
/*251 bcvm2/main.c|*/static int timecode_commands_has_cmd(const char* name) {
/*252 bcvm2/main.c|---|*/for (int i = 0; i < timecode_command_count; i++)
/*253 bcvm2/main.c|---|---|*/if (strcmp(timecode_commands[i].name, name) == 0) return 1;
/*254 bcvm2/main.c|---|*/return 0;
/*255 bcvm2/main.c|*/}
/*256 bcvm2/main.c|*/
/*257 bcvm2/main.c|*/static uint8_t get_timecode_byte7(const char* name) {
/*258 bcvm2/main.c|---|*/for (int i = 0; i < timecode_command_count; i++)
/*259 bcvm2/main.c|---|---|*/if (strcmp(timecode_commands[i].name, name) == 0) return timecode_commands[i].byte7;
/*260 bcvm2/main.c|---|*/return 0;
/*261 bcvm2/main.c|*/}
/*262 bcvm2/main.c|*/
/*263 bcvm2/main.c|*/int main(int argc, char* argv[]) {
/*264 bcvm2/main.c|---|*/// --- Парсинг аргументов (оставлен без изменений) ---
/*265 bcvm2/main.c|---|*/// ...
/*266 bcvm2/main.c|---|*/
/*267 bcvm2/main.c|---|*/// --- Создание сокетов для общения с Землёй и ЯЛС ---
/*268 bcvm2/main.c|---|*/int recv_sock = socket(AF_INET, SOCK_DGRAM, 0);
/*269 bcvm2/main.c|---|*/int rcvbuf = 1024 * 1024;
/*270 bcvm2/main.c|---|*/setsockopt(recv_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
/*271 bcvm2/main.c|---|*/
/*272 bcvm2/main.c|---|*/struct sockaddr_in trigger_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_TRIGGER_PORT), .sin_addr.s_addr = INADDR_ANY };
/*273 bcvm2/main.c|---|*/bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr));
/*274 bcvm2/main.c|*/
/*275 bcvm2/main.c|---|*/send_sock = socket(AF_INET, SOCK_DGRAM, 0);
/*276 bcvm2/main.c|---|*/setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
/*277 bcvm2/main.c|---|*/
/*278 bcvm2/main.c|---|*/struct sockaddr_in target_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_TARGET_PORT), .sin_addr.s_addr = INADDR_ANY };
/*279 bcvm2/main.c|---|*/bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr));
/*280 bcvm2/main.c|*/
/*281 bcvm2/main.c|---|*/target_remote_addr = (struct sockaddr_in){
/*282 bcvm2/main.c|---|---|*/.sin_family = AF_INET, .sin_port = htons(REMOTE_TARGET_PORT)
/*283 bcvm2/main.c|---|*/};
/*284 bcvm2/main.c|---|*/inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr);
/*285 bcvm2/main.c|*/
/*286 bcvm2/main.c|---|*/int control_sock = socket(AF_INET, SOCK_DGRAM, 0);
/*287 bcvm2/main.c|---|*/struct sockaddr_in control_addr = { .sin_family = AF_INET, .sin_port = htons(LOCAL_CONTROL_PORT), .sin_addr.s_addr = INADDR_ANY };
/*288 bcvm2/main.c|---|*/bind(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr));
/*289 bcvm2/main.c|---|*/
/*290 bcvm2/main.c|---|*/tftp_sock = socket(AF_INET, SOCK_DGRAM, 0);
/*291 bcvm2/main.c|---|*/struct sockaddr_in tftp_addr = { .sin_family = AF_INET, .sin_port = htons(TFTP_PORT), .sin_addr.s_addr = INADDR_ANY };
/*292 bcvm2/main.c|---|*/bind(tftp_sock, (struct sockaddr*)&tftp_addr, sizeof(tftp_addr));
/*293 bcvm2/main.c|---|*/
/*294 bcvm2/main.c|---|*/int kasu_sock = socket(AF_INET, SOCK_DGRAM, 0);
/*295 bcvm2/main.c|---|*/struct sockaddr_in kasu_addr = {
/*296 bcvm2/main.c|---|---|*/.sin_family = AF_INET,
/*297 bcvm2/main.c|---|---|*/.sin_port = htons(15000),        // диагностический порт КАСУ
/*298 bcvm2/main.c|---|*/};
/*299 bcvm2/main.c|---|*/inet_pton(AF_INET, "192.168.17.25", &kasu_addr.sin_addr);
/*300 bcvm2/main.c|*/
/*301 bcvm2/main.c|*/// Сокет для приёма команд от КАСУ (порт 15001)
/*302 bcvm2/main.c|*/int cmd_sock = socket(AF_INET, SOCK_DGRAM, 0);
/*303 bcvm2/main.c|*/struct sockaddr_in cmd_addr = {
/*304 bcvm2/main.c|---|*/.sin_family = AF_INET,
/*305 bcvm2/main.c|---|*/.sin_port = htons(15001),
/*306 bcvm2/main.c|---|*/.sin_addr.s_addr = INADDR_ANY
/*307 bcvm2/main.c|*/};
/*308 bcvm2/main.c|*/bind(cmd_sock, (struct sockaddr*)&cmd_addr, sizeof(cmd_addr));
/*309 bcvm2/main.c|*/
/*310 bcvm2/main.c|---|*/static int slow_slot_counter = 0;
/*311 bcvm2/main.c|---|*/#define SLOW_ABONENT_INTERVAL 10   // каждые 10 тактов (100 мс) //ГРИША, Я НЕ ЗНАЮ КАК БУДЕТ РЕАЛИЗОВАН МЕДЛЕННЫЙ АБОНЕНТ, ПОКА ТАК. TODO!
/*312 bcvm2/main.c|*/
/*313 bcvm2/main.c|---|*/// --- Главный цикл обработки ---
/*314 bcvm2/main.c|*/while (running) {
/*315 bcvm2/main.c|---|*/struct pollfd fds[] = {
/*316 bcvm2/main.c|---|---|*/{ recv_sock, POLLIN, 0 },   // ЯНП (порт 100)
/*317 bcvm2/main.c|---|---|*/{ send_sock, POLLIN, 0 },   // ЯЛС (порт 200)
/*318 bcvm2/main.c|---|---|*/{ cmd_sock,  POLLIN, 0 },   // команды от КАСУ (порт 15001)
/*319 bcvm2/main.c|---|---|*/{ control_sock, POLLIN, 0 },
/*320 bcvm2/main.c|---|---|*/{ tftp_sock, POLLIN, 0 }
/*321 bcvm2/main.c|---|*/};
/*322 bcvm2/main.c|---|*/int ret_poll = poll(fds, 5, 10); // таймаут 10 мс
/*323 bcvm2/main.c|---|*/if (ret_poll < 0) {
/*324 bcvm2/main.c|---|---|*/perror("poll");
/*325 bcvm2/main.c|---|---|*/break;
/*326 bcvm2/main.c|---|*/}
/*327 bcvm2/main.c|*/
/*328 bcvm2/main.c|---|*/// --- 1. Приём от ЯНП (быстрый абонент, порт 100) ---
/*329 bcvm2/main.c|---|*/if (fds[0].revents & POLLIN) {
/*330 bcvm2/main.c|---|---|*/struct sockaddr_in from;
/*331 bcvm2/main.c|---|---|*/socklen_t from_len = sizeof(from);
/*332 bcvm2/main.c|---|---|*/uint8_t buf[100];   // ЯНП всегда 100 байт
/*333 bcvm2/main.c|---|---|*/ssize_t n = recvfrom(recv_sock, buf, sizeof(buf), 0,
/*334 bcvm2/main.c|---|---|*/                     (struct sockaddr*)&from, &from_len);
/*335 bcvm2/main.c|---|---|*/if (n > 0 && n == 100) {
/*336 bcvm2/main.c---|---|---|*/// Проверяем, что пришло от ЯНП (по IP)
/*337 bcvm2/main.c---|---|---|*/uint32_t src_ip = ntohl(from.sin_addr.s_addr);
/*338 bcvm2/main.c---|---|---|*/if (src_ip == YNP_IP_HOST) {
/*339 bcvm2/main.c---|---|---|---|*/ynp_len = 100;
/*340 bcvm2/main.c---|---|---|---|*/memcpy(ynp_buffer, buf, 100);
/*341 bcvm2/main.c---|---|---|*/} else {
/*342 bcvm2/main.c---|---|---|---|*/// Игнорируем пакеты от других (старый триггер от земли?)
/*343 bcvm2/main.c---|---|---|---|*/// TODO: если нужен старый триггер, обработать отдельно
/*344 bcvm2/main.c---|---|---|*/}
/*345 bcvm2/main.c|---|---|*/}
/*346 bcvm2/main.c|---|*/}
/*347 bcvm2/main.c|*/
/*348 bcvm2/main.c|---|*/// --- 2. Приём от ЯЛС (быстрый абонент, порт 200) ---
/*349 bcvm2/main.c|---|*/if (fds[1].revents & POLLIN) {
/*350 bcvm2/main.c|---|---|*/struct sockaddr_in from;
/*351 bcvm2/main.c|---|---|*/socklen_t from_len = sizeof(from);
/*352 bcvm2/main.c|---|---|*/uint8_t buf[2112];
/*353 bcvm2/main.c|---|---|*/ssize_t n = recvfrom(send_sock, buf, sizeof(buf), 0,
/*354 bcvm2/main.c|---|---|*/                     (struct sockaddr*)&from, &from_len);
/*355 bcvm2/main.c|---|---|*/if (n > 0 && n <= 2112) {
/*356 bcvm2/main.c---|---|---|*/uint32_t src_ip = ntohl(from.sin_addr.s_addr);
/*357 bcvm2/main.c---|---|---|*/if (src_ip == YLS_IP_HOST) {
/*358 bcvm2/main.c---|---|---|---|*/yls_len = n;          // сохраняем реальную длину (1432)
/*359 bcvm2/main.c---|---|---|---|*/memcpy(yls_buffer, buf, n);
/*360 bcvm2/main.c---|---|---|*/}
/*361 bcvm2/main.c|---|---|*/}
/*362 bcvm2/main.c|---|*/}
/*363 bcvm2/main.c|*/
/*364 bcvm2/main.c|---|*/// --- 3. Приём команд от КАСУ (медленный канал) ---
/*365 bcvm2/main.c|---|*/if (fds[2].revents & POLLIN) {
/*366 bcvm2/main.c|---|---|*/struct sockaddr_in from;
/*367 bcvm2/main.c|---|---|*/socklen_t from_len = sizeof(from);
/*368 bcvm2/main.c|---|---|*/uint8_t cmd_buf[64];
/*369 bcvm2/main.c|---|---|*/ssize_t n = recvfrom(cmd_sock, cmd_buf, sizeof(cmd_buf), 0,
/*370 bcvm2/main.c|---|---|*/                     (struct sockaddr*)&from, &from_len);
/*371 bcvm2/main.c|---|---|*/if (n > 0) {
/*372 bcvm2/main.c---|---|---|*/uint8_t cmd_seq, desired_fuse;
/*373 bcvm2/main.c---|---|---|*/int res = kasu_process_cmd_frame(cmd_buf, n, &last_op_seq,
/*374 bcvm2/main.c---|---|---|*/                                      &cmd_seq, &desired_fuse);
/*375 bcvm2/main.c---|---|---|*/if (res == 1) {
/*376 bcvm2/main.c---|---|---|---|*/// Принята новая команда
/*377 bcvm2/main.c---|---|---|---|*/if (desired_fuse == 0) {
/*378 bcvm2/main.c---|---|---|---|---|*/fuse_state = 1;   // взведён
/*379 bcvm2/main.c---|---|---|---|*/} else {
/*380 bcvm2/main.c---|---|---|---|---|*/// TODO: добавить проверку AUTO_ABORT и IRREVERSIBLE
/*381 bcvm2/main.c---|---|---|---|---|*/fuse_state = 0;   // снят
/*382 bcvm2/main.c---|---|---|---|*/}
/*383 bcvm2/main.c---|---|---|---|*/last_cmd_seq_echo = cmd_seq;
/*384 bcvm2/main.c---|---|---|---|*/if (fuse_state == 1)
/*385 bcvm2/main.c---|---|---|---|---|*/flags |= KASU_FLAG_FUSE_ARMED;
/*386 bcvm2/main.c---|---|---|---|*/else
/*387 bcvm2/main.c---|---|---|---|---|*/flags &= ~KASU_FLAG_FUSE_ARMED;
/*388 bcvm2/main.c---|---|---|*/} else if (res == -1) {
/*389 bcvm2/main.c---|---|---|---|*/fprintf(stderr, "Ошибка команды от КАСУ\n");
/*390 bcvm2/main.c---|---|---|*/}
/*391 bcvm2/main.c---|---|---|*/// res == 0 – игнорируем (реплей)
/*392 bcvm2/main.c|---|---|*/}
/*393 bcvm2/main.c|---|*/}
/*394 bcvm2/main.c|*/
/*395 bcvm2/main.c|---|*/// --- 4. Другие сокеты (control, tftp) – оставьте как есть ---
/*396 bcvm2/main.c|---|*/if (fds[3].revents & POLLIN) {
/*397 bcvm2/main.c|---|---|*/// Обработка управляющих команд (таймкоды и т.п.)
/*398 bcvm2/main.c|---|*/}
/*399 bcvm2/main.c|---|*/if (fds[4].revents & POLLIN) {
/*400 bcvm2/main.c|---|---|*/// Обработка TFTP
/*401 bcvm2/main.c|---|*/}
/*402 bcvm2/main.c|*/
/*403 bcvm2/main.c|---|*/// --- 5. Отправка диагностического кадра КАСУ (медленный абонент) ---
/*404 bcvm2/main.c|---|*/slow_slot_counter++;
/*405 bcvm2/main.c|---|*/if (slow_slot_counter >= SLOW_ABONENT_INTERVAL) {
/*406 bcvm2/main.c|---|---|*/slow_slot_counter = 0;
/*407 bcvm2/main.c|*/
/*408 bcvm2/main.c|---|---|*/// Если есть данные хотя бы от одного абонента
/*409 bcvm2/main.c|---|---|*/if (ynp_len > 0 || yls_len > 0) {
/*410 bcvm2/main.c---|---|---|*/uint8_t diag_buf[2048];
/*411 bcvm2/main.c---|---|---|*/size_t diag_len;
/*412 bcvm2/main.c---|---|---|*/int ret = kasu_build_diag_frame(
/*413 bcvm2/main.c---|---|---|*/    diag_buf, &diag_len,
/*414 bcvm2/main.c---|---|---|*/    bcvm_tick,               // текущий такт
/*415 bcvm2/main.c---|---|---|*/    0,                       // bcvm_step (TODO: заменить на реальный)
/*416 bcvm2/main.c---|---|---|*/    flags,                   // состояние
/*417 bcvm2/main.c---|---|---|*/    last_cmd_seq_echo,       // эхо
/*418 bcvm2/main.c---|---|---|*/    KASU_SCHEMA_VERSION,
/*419 bcvm2/main.c---|---|---|*/    (ynp_len > 0) ? ynp_buffer : NULL, ynp_len,
/*420 bcvm2/main.c---|---|---|*/    (yls_len > 0) ? yls_buffer : NULL, yls_len,
/*421 bcvm2/main.c---|---|---|*/    0xC0A811F6,              // IP БЦВМ
/*422 bcvm2/main.c---|---|---|*/    0xC0A811F0,              // IP ЯНП
/*423 bcvm2/main.c---|---|---|*/    0xC0A811E6               // IP ЯЛС
/*424 bcvm2/main.c---|---|---|*/);
/*425 bcvm2/main.c---|---|---|*/if (ret == 0) {
/*426 bcvm2/main.c---|---|---|---|*/sendto(kasu_sock, diag_buf, diag_len, 0,
/*427 bcvm2/main.c---|---|---|---|*/       (struct sockaddr*)&kasu_addr, sizeof(kasu_addr));
/*428 bcvm2/main.c---|---|---|---|*/bcvm_tick++;   // увеличиваем такт только при успешной отправке
/*429 bcvm2/main.c---|---|---|*/}
/*430 bcvm2/main.c|---|---|*/}
/*431 bcvm2/main.c|---|*/}
/*432 bcvm2/main.c|*/
/*433 bcvm2/main.c|---|*/// Небольшая пауза, чтобы не грузить CPU (уже есть poll с таймаутом)
/*434 bcvm2/main.c|*/}
/*435 bcvm2/main.c|*/
/*436 bcvm2/main.c|*/// --- Закрытие сокетов после выхода из цикла ---
/*437 bcvm2/main.c|*/close(recv_sock);
/*438 bcvm2/main.c|*/close(send_sock);
/*439 bcvm2/main.c|*/close(cmd_sock);
/*440 bcvm2/main.c|*/close(control_sock);
/*441 bcvm2/main.c|*/close(tftp_sock);
/*442 bcvm2/main.c|*/close(kasu_sock);
/*443 bcvm2/main.c|*/return 0;