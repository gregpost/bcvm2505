// file: log_utils.c
// Реализация функций логирования

#include <stdio.h>       // printf, fprintf, fflush, fopen, fclose, snprintf
#include <stdint.h>      // uint16_t, uint8_t, uint64_t
#include <string.h>      // strstr, strcmp, strncpy
#include <unistd.h>      // usleep
#include <signal.h>      // sig_atomic_t
#include "config.h"      // log_file, no_log, command_byte_index, timecode_count, timecode_active, ...
#include "log_utils.h"   // собственные декларации
#include "time_utils.h"  // format_time
#include "udp_io.h"      // send_to_230
#include "timecode_data.h" // get_current_command_name, timecodes
#include "yls_packet.h"  // YlsRequestPacket, yls_init_request

void log_bytes(FILE* out, uint16_t size, const uint8_t* data) {
    extern int no_log;
    extern int command_byte_index;
    if (no_log) return;
    int bi = command_byte_index;
    fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u (byte%d=%03u)\n",
            size, data[0], data[1], data[2], data[3], data[4],
            data[5], data[6], data[7], data[8], data[9], data[10],
            bi, bi < size ? data[bi] : 0);
    fflush(out);
}

const char* get_system_state(void) {
    extern int timecode_count;
    extern int timecode_active;
    extern int current_timecode_index;
    extern struct Timecode timecodes[];
    if (timecode_count == 0) return "ОЖИДАНИЕ_ФАЙЛА";
    if (!timecode_active) return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА";
    if (current_timecode_index >= 0 && current_timecode_index < timecode_count) {
        static char state_buf[64];
        snprintf(state_buf, sizeof(state_buf), "ТАЙМКОД_%s", timecodes[current_timecode_index].name);
        return state_buf;
    }
    return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА";
}

void log_event(const char* msg) {
    extern uint32_t current_trigger_tact;
    extern FILE* log_file;
    char tbuf[16];
    format_time(current_trigger_tact, tbuf, sizeof(tbuf));
    fprintf(log_file, "[%s] %s\n", tbuf, msg);
    fflush(log_file);
    printf("[%s] %s\n", tbuf, msg);
}

void print_countdown(void) {
    extern uint32_t current_trigger_tact;
    extern uint64_t first_timecode_packet;
    extern uint64_t schedule_packet;
    extern uint32_t packet_counter;
    char tbuf[16];
    format_time(current_trigger_tact, tbuf, sizeof(tbuf));
    int64_t to_first = first_timecode_packet - packet_counter;
    int64_t to_start = schedule_packet - packet_counter;
    printf("[%s] Время до первой команды: %lld сек. Время до старта: %lld сек\n",
           tbuf, (to_first + 99) / 100, (to_start + 99) / 100);
}

void print_flight_countdown(void) {
    extern uint32_t current_trigger_tact;
    extern uint64_t schedule_packet;
    extern uint32_t packet_counter;
    extern int stop_activated;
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

void log_packet_received(void) {
    extern uint32_t packet_counter;
    extern uint64_t journal_start_packet;
    extern uint32_t current_trigger_tact;
    extern int save_timecodes_enabled;
    extern int journal_count;
    extern char journal[][256];
    extern int log_to_console;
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

void signal_handler(int sig) {
    (void)sig;
    extern int send_sock;
    extern int save_timecodes_enabled;
    extern int journal_count;
    extern const char* save_timecodes_file;
    extern char journal[][256];
    extern volatile sig_atomic_t running;
    if (send_sock >= 0) {
        YlsRequestPacket stop_req;
        yls_init_request(&stop_req);
        stop_req.data.yps_mask_BKHO_A = 0xFF;
        stop_req.data.yps_mask[0] = 0;
        send_to_230(&stop_req);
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