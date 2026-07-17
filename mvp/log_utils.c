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
#include "io_interface.h"  // send_to_230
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

void print_help(void) {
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

void print_loss_stats(void) {
    extern uint32_t sent_to_230;
    extern uint32_t received_from_230;
    extern uint64_t last_loss_print;
    extern uint32_t packet_counter;
    if (sent_to_230 > 0 && (packet_counter - last_loss_print) >= 100) {
        uint32_t lost = sent_to_230 - received_from_230;
        printf("[Потери] отправлено: %u, принято: %u, потеряно: %u (%.1f%%)\n",
               sent_to_230, received_from_230, lost,
               sent_to_230 > 0 ? (float)lost / sent_to_230 * 100.0f : 0.0f);
        last_loss_print = packet_counter;
    }
}

void check_start_conditions(void) {
    extern int scheduled_start;
    extern uint32_t packet_counter;
    extern uint64_t first_timecode_packet;
    extern int send_enabled;
    extern int countdown_mode;
    extern int flight_countdown_mode;
    extern uint64_t last_countdown_print;
    extern int pattern_phase;
    extern int pattern_packet_count;
    extern int timecode_active;
    extern uint64_t timecode_start_packet;
    extern int32_t timecode_elapsed_packets;
    extern int64_t first_timecode_offset_packets;
    extern int current_timecode_index;
    extern int msb_set;
    extern int active_timecode_count;
    extern int stop_activated;
    extern uint64_t last_idle_print;
    extern uint32_t current_trigger_tact;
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

void update_flight_countdown(void) {
    extern int flight_countdown_mode;
    extern uint32_t packet_counter;
    extern uint64_t last_countdown_print;
    extern int timecode_active;
    extern int active_timecode_count;
    extern int current_timecode_index;
    extern int timecode_count;
    if (flight_countdown_mode && (packet_counter - last_countdown_print) >= 100) {
        if (timecode_active && active_timecode_count == 0 && current_timecode_index + 1 >= timecode_count) {
            flight_countdown_mode = 0;
        } else {
            print_flight_countdown();
        }
        last_countdown_print = packet_counter;
    }
}

void process_control_packet(int control_sock, uint8_t* buffer,
                            struct sockaddr_in* from_addr, socklen_t* from_len) {
    extern uint32_t allowed_control_ip;
    extern uint32_t packet_counter;
    extern uint64_t journal_start_packet;
    ssize_t recvd = recvfrom(control_sock, buffer, BUFFER_SIZE, 0,
                              (struct sockaddr*)from_addr, from_len);
    if (recvd <= 0) return;
    if (allowed_control_ip != 0 && from_addr->sin_addr.s_addr != allowed_control_ip) return;
    printf("\n=== Принятый файл таймкодов (UDP) ===\n");
    fwrite(buffer, 1, recvd, stdout);
    printf("\n=== Конец файла ===\n\n");
    extern void parse_timecode_data(const char* data, ssize_t len);
    extern void init_timecodes_and_schedule(void);
    extern int timecode_count;
    parse_timecode_data((const char*)buffer, recvd);
    if (timecode_count > 0) {
        journal_start_packet = packet_counter;
        printf("Принято таймкодов по UDP: %d\n", timecode_count);
        init_timecodes_and_schedule();
    }
}