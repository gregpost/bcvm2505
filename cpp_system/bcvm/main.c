// file: main.c
// Обработка UDP триггеров, ответы и приём пакетов

#include <arpa/inet.h>              // htonl, ntohl, ntohs, inet_ntop, inet_pton
#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t
#include <string.h>                 // memset, strcmp
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM
#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF
#include <unistd.h>                 // close
#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose, snprintf
#include <poll.h>                   // pollfd, poll, POLLIN

#define BUFFER_SIZE 65536
#define LOCAL_TRIGGER_PORT 100
#define LOCAL_SEND_PORT 200
#define REMOTE_TARGET_PORT 101
#define TARGET_IP "192.168.17.230"
#define TRIGGER_IP "192.168.17.240"

static volatile sig_atomic_t running = 1;
static int enable_log = 1;
static FILE* log_file = NULL;

void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

struct YVToYLSPacket {
    uint8_t  yls_index;
    uint8_t  command;
    uint32_t counter;
    uint8_t  yps_mask_BKHO_A;
    uint8_t  yps_mask[12];
    int16_t  ykp_angel[12][2];
    uint8_t  yaz_data[12];
    uint32_t trigger_number;
    uint8_t  reserv[69];
} __attribute__((packed));

void fill_response_packet(struct YVToYLSPacket* pkt, uint32_t trigger_tact, uint8_t byte7_value) {
    memset(pkt, 0, sizeof(*pkt));
    pkt->yls_index = 0;
    pkt->command = 8;
    pkt->counter = htonl(trigger_tact);
    pkt->yps_mask_BKHO_A = 0xFF;
    pkt->yps_mask[0] = byte7_value;
    pkt->trigger_number = htonl(trigger_tact);
}

static void log_bytes(FILE* out, const char* direction, const char* ip, uint16_t port,
                      ssize_t size, const uint8_t* data, int byte_count) {
    fprintf(out, "%s %zd-byte packet from %s:%u, bytes[0-%d]=",
            direction, size, ip, port, byte_count - 1);
    int i;
    for (i = 0; i < byte_count; i++) {
        fprintf(out, "%u%s", data[i], (i < byte_count - 1) ? " " : "\n");
    }
}

int main(int argc, char* argv[]) {
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--no-log") == 0) {
            enable_log = 0;
        } else if (strcmp(argv[i], "--log-file") == 0 && i + 1 < argc) {
            log_file = fopen(argv[i + 1], "w");
            if (!log_file) {
                fprintf(stderr, "Cannot open log file: %s\n", argv[i + 1]);
                return 1;
            }
            i++;
        }
    }
    
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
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
    
    int send_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (send_sock < 0) {
        fprintf(stderr, "send socket() failed\n");
        close(recv_sock);
        return 1;
    }
    
    setsockopt(send_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
    
    struct sockaddr_in send_addr;
    memset(&send_addr, 0, sizeof(send_addr));
    send_addr.sin_family = AF_INET;
    send_addr.sin_port = htons(LOCAL_SEND_PORT);
    send_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(send_sock, (struct sockaddr*)&send_addr, sizeof(send_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", LOCAL_SEND_PORT);
        close(recv_sock);
        close(send_sock);
        return 1;
    }
    
    struct sockaddr_in target_addr;
    memset(&target_addr, 0, sizeof(target_addr));
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(REMOTE_TARGET_PORT);
    inet_pton(AF_INET, TARGET_IP, &target_addr.sin_addr);
    
    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);
    
    struct pollfd fds[2];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;
    fds[1].events = POLLIN;
    
    if (enable_log) {
        FILE* out = log_file ? log_file : stdout;
        fprintf(out, "Listening for triggers on port %d, sending from port %d to %s:%d\n",
                LOCAL_TRIGGER_PORT, LOCAL_SEND_PORT, TARGET_IP, REMOTE_TARGET_PORT);
        fprintf(out, "Listening for 8192-byte responses on port %d\n", LOCAL_SEND_PORT);
        if (log_file) fflush(log_file);
    }
    
    uint32_t trigger_counter = 0;
    uint8_t byte7_value = 0;
    
    while (running) {
        int ret = poll(fds, 2, 10);
        
        if (ret < 0) continue;
        if (ret == 0) continue;
        
        if (fds[0].revents & POLLIN) {
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;
            
            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
            
            if (strcmp(from_ip, TRIGGER_IP) != 0) continue;
            
            if (recvd >= 100) {
                if (enable_log) {
                    FILE* out = log_file ? log_file : stdout;
                    log_bytes(out, "Received", from_ip, ntohs(from_addr.sin_port),
                              recvd, buffer, 6);
                    if (log_file) fflush(log_file);
                }
            }
            
            if (recvd < 4) continue;
            
            uint32_t trigger_tact = ntohl(*(uint32_t*)buffer);
            
            trigger_counter++;
            
            if (trigger_counter % 100 == 0) {
                byte7_value++;
                if (enable_log) {
                    FILE* out = log_file ? log_file : stdout;
                    fprintf(out, "*** 100th trigger! Setting byte7 to %u ***\n", byte7_value);
                    if (log_file) fflush(log_file);
                }
            }
            
            struct YVToYLSPacket response_pkt;
            fill_response_packet(&response_pkt, trigger_tact, byte7_value);
            
            sendto(send_sock, &response_pkt, sizeof(response_pkt), 0,
                   (struct sockaddr*)&target_addr, sizeof(target_addr));
            
            if (enable_log) {
                FILE* out = log_file ? log_file : stdout;
                log_bytes(out, "Sent", TARGET_IP, REMOTE_TARGET_PORT,
                          sizeof(response_pkt), (const uint8_t*)&response_pkt, 8);
                if (log_file) fflush(log_file);
            }
        }
        
        if (fds[1].revents & POLLIN) {
            ssize_t recvd = recvfrom(send_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;
            
            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
            
            if (strcmp(from_ip, TARGET_IP) != 0) continue;
            
            if (recvd >= 8192) {
                if (enable_log) {
                    FILE* out = log_file ? log_file : stdout;
                    log_bytes(out, "Received", from_ip, ntohs(from_addr.sin_port),
                              recvd, buffer, 6);
                    if (log_file) fflush(log_file);
                }
            }
            
            if (recvd == 152) {
                if (enable_log) {
                    FILE* out = log_file ? log_file : stdout;
                    log_bytes(out, "Received", from_ip, ntohs(from_addr.sin_port),
                              recvd, buffer, 8);
                    if (log_file) fflush(log_file);
                }
            }
        }
    }
    
    if (log_file) fclose(log_file);
    close(recv_sock);
    close(send_sock);
    return 0;
}