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
#include <sys/mman.h>       // shm_open, shm_unlink, mmap, PROT_READ, PROT_WRITE, MAP_SHARED
#include <sys/stat.h>       // S_IRUSR, S_IWUSR
#include <signal.h>         // signal, sig_atomic_t, SIGINT, SIGTERM
#include <stdlib.h>         // malloc, free

#define PROGRAM_VERSION "1.0.0"
#define TFTP_PORT 69
#define TFTP_BUF_SIZE 516
#define TFTP_DATA_SIZE 512
#define OP_RRQ 1
#define OP_WRQ 2
#define OP_DATA 3
#define OP_ACK 4
#define OP_ERROR 5
#define DEVICE_YANP_TO_YAV "/dev/yanp_to_yav"
#define DEVICE_TIMECODES_TFTP "/dev/timecodes_tftp"
#define SHM_TFTP_NAME "/tftp_received_pkt_id"

static volatile sig_atomic_t running = 1;

void sig_handler(int sig) { (void)sig; running = 0; }

int main(void)
{
    printf("timecode_tftp_receiver v%s\n", PROGRAM_VERSION);

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    int yanp_fd = open(DEVICE_YANP_TO_YAV, O_RDWR);
    if (yanp_fd < 0) { perror("open yanp_to_yav"); return 1; }

    int tc_fd = open(DEVICE_TIMECODES_TFTP, O_RDWR);
    if (tc_fd < 0) { perror("open timecodes_tftp"); close(yanp_fd); return 1; }

    int shm_fd = shm_open(SHM_TFTP_NAME, O_CREAT | O_RDWR, S_IRUSR | S_IWUSR);
    if (shm_fd < 0) { perror("shm_open tftp"); close(yanp_fd); close(tc_fd); return 1; }
    ftruncate(shm_fd, sizeof(uint32_t));
    volatile uint32_t *tftp_pkt_id = mmap(NULL, sizeof(uint32_t),
        PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    if (tftp_pkt_id == MAP_FAILED) { perror("mmap tftp"); close(shm_fd); close(yanp_fd); close(tc_fd); return 1; }
    *tftp_pkt_id = 0xFFFFFFFF;

    int tftp_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (tftp_sock < 0) { perror("tftp socket"); munmap((void*)tftp_pkt_id, sizeof(uint32_t)); close(shm_fd); close(yanp_fd); close(tc_fd); return 1; }

    int opt = 1;
    setsockopt(tftp_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in tftp_addr;
    memset(&tftp_addr, 0, sizeof(tftp_addr));
    tftp_addr.sin_family = AF_INET;
    tftp_addr.sin_port = htons(TFTP_PORT);
    tftp_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(tftp_sock, (struct sockaddr*)&tftp_addr, sizeof(tftp_addr)) < 0) {
        perror("bind tftp"); close(tftp_sock); munmap((void*)tftp_pkt_id, sizeof(uint32_t)); close(shm_fd); close(yanp_fd); close(tc_fd); return 1;
    }

    uint8_t yanp_buf[100];
    struct pollfd fds[2];
    fds[0].fd = yanp_fd;
    fds[0].events = POLLIN;
    fds[1].fd = tftp_sock;
    fds[1].events = POLLIN;

    printf("TFTP-приёмник таймкодов запущен на порту %d\n", TFTP_PORT);

    while (running) {
        int ret = poll(fds, 2, 10);
        if (ret < 0) continue;

        if (fds[0].revents & POLLIN) {
            ssize_t n = read(yanp_fd, yanp_buf, sizeof(yanp_buf));
            if (n >= 4) {
                int32_t id = yanp_buf[0] | (yanp_buf[1] << 8) |
                             (yanp_buf[2] << 16) | (yanp_buf[3] << 24);
            }
        }

        if (fds[1].revents & POLLIN) {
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
            if (slash) strncpy(local_name, slash + 1, sizeof(local_name) - 1);
            else strncpy(local_name, filename, sizeof(local_name) - 1);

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
                                        fread(data, 1, fsize, f);
                                        write(tc_fd, data, fsize);

                                        int32_t id = yanp_buf[0] | (yanp_buf[1] << 8) |
                                                     (yanp_buf[2] << 16) | (yanp_buf[3] << 24);
                                        *tftp_pkt_id = (uint32_t)id;
                                        printf("Файл таймкодов записан в /dev/timecodes_tftp, пакет #%d\n", id);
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
    munmap((void*)tftp_pkt_id, sizeof(uint32_t));
    close(shm_fd);
    shm_unlink(SHM_TFTP_NAME);
    close(tc_fd);
    close(yanp_fd);
    return 0;
}