// file: timecode_tftp_receiver.c
// Приём файла таймкодов по TFTP:69, запись в /dev/timecodes_tftp, id пакета 240 в shm

#include <arpa/inet.h>      // htons, inet_ntoa, ntohs
#include <stdint.h>         // uint32_t
#include <string.h>         // memset, strrchr, strncpy
#include <sys/socket.h>     // socket, bind, recvfrom, sendto, setsockopt, SOL_SOCKET, SO_RCVBUF, SO_REUSEADDR
#include <unistd.h>         // close, read, write, ftruncate
#include <stdio.h>          // printf, perror, fopen, fclose, fread, fseek, ftell
#include <poll.h>           // pollfd, poll, POLLIN
#include <fcntl.h>          // O_RDWR
#include <signal.h>         // signal, sig_atomic_t, SIGINT, SIGTERM
#include <stdlib.h>         // malloc, free
#include <sys/stat.h>       // mknod
#include <sys/sysmacros.h>  // makedev

#define PROGRAM_VERSION "2.0.2"
#define TFTP_PORT 69
#define TFTP_BUF_SIZE 516
#define TFTP_DATA_SIZE 512
#define OP_RRQ 1
#define OP_WRQ 2
#define OP_DATA 3
#define OP_ACK 4
#define OP_ERROR 5
#define DEVICE_TIMECODES_TFTP "/dev/timecodes_tftp"

static volatile sig_atomic_t running = 1;

void sig_handler(int sig) { (void)sig; running = 0; }

int main(void)
{
    printf("timecode_tftp_receiver v%s\n", PROGRAM_VERSION);

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    int tc_fd = open(DEVICE_TIMECODES_TFTP, O_RDWR);
    if (tc_fd < 0) {
        if (mknod(DEVICE_TIMECODES_TFTP, S_IFCHR | 0666, makedev(241, 1)) == 0) {
            tc_fd = open(DEVICE_TIMECODES_TFTP, O_RDWR);
        }
        if (tc_fd < 0) { perror("open timecodes_tftp"); return 1; }
    }

    int tftp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (tftp_sock < 0) { perror("tftp socket"); close(tc_fd); return 1; }

    int opt = 1;
    setsockopt(tftp_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in tftp_addr;
    memset(&tftp_addr, 0, sizeof(tftp_addr));
    tftp_addr.sin_family = AF_INET;
    tftp_addr.sin_port = htons(TFTP_PORT);
    tftp_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(tftp_sock, (struct sockaddr*)&tftp_addr, sizeof(tftp_addr)) < 0) {
        perror("bind tftp"); close(tftp_sock); close(tc_fd); return 1;
    }

    struct pollfd fds[1];
    fds[0].fd = tftp_sock;
    fds[0].events = POLLIN;

    printf("TFTP-приёмник таймкодов запущен на порту %d\n", TFTP_PORT);

    while (running) {
        int ret = poll(fds, 1, 10);
        if (ret < 0) continue;

        if (fds[0].revents & POLLIN) {
            uint8_t tftp_buf[TFTP_BUF_SIZE];
            struct sockaddr_in client_addr;
            socklen_t client_len = sizeof(client_addr);

            int n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0,
                             (struct sockaddr*)&client_addr, &client_len);
            if (n < 4) continue;

            int op = (tftp_buf[0] << 8) | tftp_buf[1];
            char* filename = (char*)(tftp_buf + 2);
            char local_name[256];
            char* slash = strrchr(filename, '/');
            if (slash) { size_t sl = strlen(slash + 1); if (sl >= sizeof(local_name)) sl = sizeof(local_name) - 1; memcpy(local_name, slash + 1, sl); local_name[sl] = '\0'; }
            else { size_t fl = strlen(filename); if (fl >= sizeof(local_name)) fl = sizeof(local_name) - 1; memcpy(local_name, filename, fl); local_name[fl] = '\0'; }

            if (op == OP_WRQ) {
                FILE* f = fopen(local_name, "wb");
                if (!f) {
                    tftp_buf[1] = OP_ERROR;
                    tftp_buf[3] = 2;
                    strcpy((char*)(tftp_buf + 4), "Access violation");
                    sendto(tftp_sock, tftp_buf, 21, 0, (struct sockaddr*)&client_addr, client_len);
                    continue;
                }

                uint8_t ack[4];
                memset(ack, 0, 4);
                ack[1] = OP_ACK;
                sendto(tftp_sock, ack, 4, 0, (struct sockaddr*)&client_addr, client_len);

                int expected_block = 1;
                while (1) {
                    n = recvfrom(tftp_sock, tftp_buf, sizeof(tftp_buf), 0,
                                 (struct sockaddr*)&client_addr, &client_len);
                    if (n < 4) break;

                    op = (tftp_buf[0] << 8) | tftp_buf[1];
                    int block = (tftp_buf[2] << 8) | tftp_buf[3];

                    if (op == OP_DATA && block == expected_block) {
                        int data_len = n - 4;
                        fwrite(tftp_buf + 4, 1, data_len, f);
                        expected_block++;

                        memset(ack, 0, 4);
                        ack[1] = OP_ACK;
                        ack[2] = (block >> 8) & 0xFF;
                        ack[3] = block & 0xFF;
                        sendto(tftp_sock, ack, 4, 0, (struct sockaddr*)&client_addr, client_len);

                        if (data_len < TFTP_DATA_SIZE) {
                            fclose(f);
                            printf("TFTP: '%s' принят\n", local_name);

                            f = fopen(local_name, "rb");
                            if (f) {
                                fseek(f, 0, SEEK_END);
                                long fsize = ftell(f);
                                rewind(f);
                                if (fsize > 0 && fsize < 65536) {
                                    char* data = (char*)malloc(fsize);
                                    if (data) {
                                        if (fread(data, 1, fsize, f) != (size_t)fsize) perror("fread tftp");
                                        if (write(tc_fd, data, fsize) < 0) perror("write timecodes_tftp");
                                        printf("Файл таймкодов записан в /dev/timecodes_tftp\n");
                                        free(data);
                                    }
                                }
                                fclose(f);
                            }
                            break;
                        }
                    }
                }
            }
        }
    }

    close(tftp_sock);
    close(tc_fd);
    return 0;
}