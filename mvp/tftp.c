// file: tftp.c
// Реализация TFTP-сервера

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include "config.h"
#include "tftp.h"

void init_tftp_sock(void) {
    extern int tftp_sock;
    extern FILE* log_file;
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
            close(tftp_sock); tftp_sock = -1;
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
}

void process_tftp_packet(void) {
    extern int tftp_sock;
    if (tftp_sock < 0) return;
    static unsigned char tftp_buf[TFTP_BUF_SIZE];
    static struct sockaddr_in tftp_client;
    static socklen_t tftp_client_len = sizeof(tftp_client);
    memset(tftp_buf, 0, sizeof(tftp_buf));
    int tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), MSG_DONTWAIT,
                         (struct sockaddr*)&tftp_client, &tftp_client_len);
    if (tftp_n < 4) return;
    int tftp_op = (tftp_buf[0] << 8) | tftp_buf[1];
    if (tftp_op != OP_WRQ) return;
    char* tftp_filename = (char*)(tftp_buf + 2);
    char tftp_local_name[256];
    memset(tftp_local_name, 0, sizeof(tftp_local_name));
    char* tftp_slash = strrchr(tftp_filename, '/');
    if (tftp_slash) strncpy(tftp_local_name, tftp_slash + 1, sizeof(tftp_local_name) - 1);
    else strncpy(tftp_local_name, tftp_filename, sizeof(tftp_local_name) - 1);
    FILE* tftp_file = fopen(tftp_local_name, "wb");
    if (!tftp_file) {
        memset(tftp_buf, 0, sizeof(tftp_buf));
        tftp_buf[1] = OP_ERROR; tftp_buf[3] = 2;
        strcpy((char*)(tftp_buf + 4), "Access violation");
        sendto(tftp_sock, tftp_buf, 21, 0, (struct sockaddr*)&tftp_client, tftp_client_len);
        return;
    }
    static unsigned char tftp_ack[4];
    memset(tftp_ack, 0, 4); tftp_ack[1] = OP_ACK;
    sendto(tftp_sock, tftp_ack, 4, 0, (struct sockaddr*)&tftp_client, tftp_client_len);
    int tftp_expected_block = 1;
    while (1) {
        memset(tftp_buf, 0, sizeof(tftp_buf));
        tftp_n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0,
                         (struct sockaddr*)&tftp_client, &tftp_client_len);
        if (tftp_n < 4) break;
        tftp_op = (tftp_buf[0] << 8) | tftp_buf[1];
        int tftp_block = (tftp_buf[2] << 8) | tftp_buf[3];
        if (tftp_op == OP_DATA && tftp_block == tftp_expected_block) {
            int data_len = tftp_n - 4;
            fwrite(tftp_buf + 4, 1, data_len, tftp_file);
            tftp_expected_block++;
            memset(tftp_ack, 0, 4); tftp_ack[1] = OP_ACK;
            tftp_ack[2] = (tftp_block >> 8) & 0xFF; tftp_ack[3] = tftp_block & 0xFF;
            sendto(tftp_sock, tftp_ack, 4, 0, (struct sockaddr*)&tftp_client, tftp_client_len);
            if (data_len < TFTP_DATA_SIZE) {
                fclose(tftp_file);
                printf("TFTP: '%s' принят\n", tftp_local_name);
                extern FILE* log_file;
                fprintf(log_file, "TFTP: '%s' принят\n", tftp_local_name);
                printf("\n=== Принятый файл таймкодов (TFTP) ===\n");
                FILE* tftp_rb = fopen(tftp_local_name, "rb");
                if (tftp_rb) {
                    fseek(tftp_rb, 0, SEEK_END);
                    long fsize = ftell(tftp_rb);
                    rewind(tftp_rb);
                    if (fsize > 0 && fsize < 65536) {
                        char* tftp_data = (char*)malloc(fsize + 1);
                        if (tftp_data) {
                            fread(tftp_data, 1, fsize, tftp_rb);
                            tftp_data[fsize] = '\0';
                            printf("%s", tftp_data);
                            printf("\n=== Конец файла ===\n\n");
                            extern void parse_timecode_data(const char* data, ssize_t len);
                            extern void init_timecodes_and_schedule(void);
                            extern int timecode_count;
                            extern uint32_t packet_counter;
                            extern uint64_t journal_start_packet;
                            parse_timecode_data(tftp_data, fsize);
                            if (timecode_count > 0) {
                                journal_start_packet = packet_counter;
                                printf("Принято таймкодов по TFTP: %d\n", timecode_count);
                                init_timecodes_and_schedule();
                            }
                            free(tftp_data);
                        }
                    }
                    fclose(tftp_rb);
                }
                extern void fflush(FILE*);
                fflush(log_file);
                break;
            }
        }
    }
}