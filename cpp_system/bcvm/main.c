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
    (void)argc;
    (void)argv;
    printf("yav_client v%s\n", BCVM_VERSION);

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

    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    struct pollfd fds[2];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;
    fds[1].events = POLLIN;

    while (running) {
        int ret = poll(fds, 2, 100);
        if (ret < 0) continue;

        if (fds[0].revents & POLLIN) {
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;

            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));

            if (strcmp(from_ip, TRIGGER_IP) != 0) continue;

            packet_counter++;

            uint8_t send_buf[PAYLOAD_SIZE];
            memset(send_buf, 0xA5, PAYLOAD_SIZE);
            sendto(send_sock, send_buf, PAYLOAD_SIZE, 0,
                   (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
            sent_to_230++;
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