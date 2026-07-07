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

#define BCVM_VERSION "1.12.0"
#define BUFFER_SIZE 65536
#define TRIGGER_IP "192.168.17.240"
#define LOCAL_TRIGGER_PORT 100
#define TARGET_IP "192.168.17.230"
#define LOCAL_TARGET_PORT 200
#define REMOTE_TARGET_PORT 101
#define PAYLOAD_SIZE 80

static volatile sig_atomic_t running = 1;
static int send_sock = -1;
static struct sockaddr_in target_remote_addr;
static uint32_t packet_counter = 0;
static uint32_t sent_to_230 = 0;
static uint32_t received_from_230 = 0;


void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

int main(int argc, char* argv[]) {
    int i;

    printf("yav_client v%s\n", BCVM_VERSION);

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
        } else if ((strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--time") == 0) && (i + 1) < argc) {
            int h = 0, m = 0, s = 0;
            if (sscanf(argv[++i], "%d:%d:%d", &h, &m, &s) == 3 && h >= 0 && h < 24 && m >= 0 && m < 60 && s >= 0 && s < 60) {
                pending_target_sec = h * 3600 + m * 60 + s;
                time_offset_sec = 0;
                printf("Целевое время %02d:%02d:%02d, ожидание первого пакета для привязки\n", h, m, s);
            }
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
    trigger_addr.sin_port = htons(LOCAL_TRIGGER_PORT);
    trigger_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(recv_sock, (struct sockaddr*)&trigger_addr, sizeof(trigger_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TRIGGER_PORT);
        close(recv_sock);
        return 1;
    }

    send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) {
        fprintf(stderr, "send socket() failed\n");
        close(recv_sock);
        return 1;
    }

    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_in target_addr;
    memset(&target_addr, 0, sizeof(target_addr));
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(LOCAL_TARGET_PORT);
    target_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(send_sock, (struct sockaddr*)&target_addr, sizeof(target_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_TARGET_PORT);
        close(recv_sock);
        close(send_sock);
        return 1;
    }

    memset(&target_remote_addr, 0, sizeof(target_remote_addr));
    target_remote_addr.sin_family = AF_INET;
    target_remote_addr.sin_port = htons(REMOTE_TARGET_PORT);
    inet_pton(AF_INET, TARGET_IP, &target_remote_addr.sin_addr);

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
        control_addr.sin_port = htons(LOCAL_CONTROL_PORT);
        control_addr.sin_addr.s_addr = INADDR_ANY;
        if (bind(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
            fprintf(stderr, "bind() failed on port %d\n", LOCAL_CONTROL_PORT);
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

    int nfds = 3 + (tftp_sock >= 0 ? 1 : 0);
    struct pollfd fds[4];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;
    fds[1].events = POLLIN;
    fds[2].fd = control_sock;
    fds[2].events = POLLIN;
    if (tftp_sock >= 0) {
        int tftp_idx = 3;
        fds[tftp_idx].fd = tftp_sock;
        fds[tftp_idx].events = POLLIN;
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

        int ret = poll(fds, nfds, 100);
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
            if (recvd <= 0) continue;

            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));

            if (strcmp(from_ip, TRIGGER_IP) != 0) continue;

            if (recvd >= 100) {
                trigger_skip_counter++;
                if (trigger_skip_counter < (uint32_t)trigger_skip_count) continue;
                trigger_skip_counter = 0;
                packet_counter++;
                log_packet_received();
            }

            update_active_timecodes();

            if (timecode_active) {
                int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
                process_timecodes(elapsed);
            }

            if (debug_mode && (packet_counter - last_active_debug_print) >= 100) {
                printf("[DEBUG] === Active timecodes (%d) ===\n", active_timecode_count);
                for (int ai = 0; ai < active_timecode_count; ai++) {
                    printf("[DEBUG]   %d: %s byte7=0x%02X lifetime=%d packets\n",
                           ai, active_timecodes[ai].name, active_timecodes[ai].byte7, active_timecodes[ai].lifetime_packets);
                }
                printf("[DEBUG] calc_active_byte7=0x%02X\n", calc_active_byte7());
                last_active_debug_print = packet_counter;
            }

            if (test_mode) {
                test_packet_counter++;
                if (test_packet_counter % 100 == 0) {
                    test_byte7_toggle = !test_byte7_toggle;
                }
            }

            if (recvd >= 100) {
                log_bytes(log_file, 100, buffer);
                if (log_to_console) log_bytes(stdout, 100, buffer);
            }

            if (recvd < 4) continue;

            uint32_t trigger_tact = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) | ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24);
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
                printf("Привязка времени установлена: пакет %u, смещение: %d сек\n",
                       trigger_tact, time_offset_sec);
            }

            trigger_counter++;

            if (send_enabled) {
                uint8_t byte7_value = 0;
                if (test_mode) {
                    byte7_value = test_byte7_toggle ? 1 : 0;
                } else {
                    byte7_value = calc_active_byte7();
                    if (timecode_active && timecode_elapsed_packets >= 0) {
                        msb_set = 1;
                    }
                }

                fill_response_packet(&last_response_pkt, trigger_tact, byte7_value);
                has_last_pkt = 1;
                if (debug_full) {
                    int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
                    printf("[DEBUG-FULL] SEND byte7=0x%02X at packet %u elapsed=%d packets\n",
                           byte7_value, packet_counter, elapsed);
                }

                if (freq_interval_us == 0) {
                    for (int r = 0; r < send_repeat_count; r++) {
                        sendto(send_sock, &last_response_pkt, sizeof(last_response_pkt), 0,
                               (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
                        sent_to_230++;

                        log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
                        if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
                    }
                }
            }
        }

        if (send_enabled && freq_interval_us > 0 && has_last_pkt) {
            for (int r = 0; r < send_repeat_count; r++) {
                sendto(send_sock, &last_response_pkt, sizeof(last_response_pkt), 0,
                       (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
                sent_to_230++;

                log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
                if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&last_response_pkt);
            }

            has_last_pkt = 0;
        }

        if (fds[1].revents & POLLIN) {
            ssize_t recvd = recvfrom(send_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            received_from_230++;
            printf("Принят пакет %zd байт\n", recvd);
            if (log_file) {
                fprintf(log_file, "Принят пакет %zd байт\n", recvd);
                fflush(log_file);
            }
        }

        if (fds[2].revents & POLLIN) {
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
            int tftp_idx = 3;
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
                printf("TFTP: recvfrom=%d errno=%d\n", tftp_n, errno);
                fprintf(log_file, "TFTP: recvfrom=%d errno=%d\n", tftp_n, errno);
                fflush(log_file);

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

    printf("Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n",
           TARGET_IP, sent_to_230, TARGET_IP, received_from_230,
           sent_to_230 - received_from_230);
    fprintf(log_file, "Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n",
            TARGET_IP, sent_to_230, TARGET_IP, received_from_230,
            sent_to_230 - received_from_230);
    fclose(log_file);
    close(recv_sock);
    close(send_sock);
    close(control_sock);
    if (tftp_sock >= 0) close(tftp_sock);
    return 0;
}