// file: main.c
// Обработка UDP триггеров, ответы и приём пакетов

#include <arpa/inet.h>              // htonl, ntohl, ntohs, inet_ntop, inet_pton
#include <stdint.h>                 // uint8_t, uint16_t, uint32_t, int32_t, int16_t
#include <string.h>                 // memset, strcmp
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM
#include <sys/socket.h>             // socket, bind, sendto, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF
#include <unistd.h>                 // close
#include <stdio.h>                  // printf, fprintf, stdout, stderr, fopen, fclose
#include <poll.h>                   // pollfd, poll, POLLIN
#include <time.h>                   // time, localtime, tm

#define BUFFER_SIZE 65536
#define LOCAL_TRIGGER_PORT 100
#define LOCAL_SEND_PORT 200
#define REMOTE_TARGET_PORT 101
#define TARGET_IP "192.168.17.230"
#define TRIGGER_IP "192.168.17.240"
#define CONTROL_IP "192.168.17.123"
#define LOCAL_CONTROL_PORT 22
#define REMOTE_CONTROL_PORT 33
#define PAYLOAD_SIZE 152

static volatile sig_atomic_t running = 1;
static volatile sig_atomic_t send_enabled = 0;
static volatile sig_atomic_t scheduled_start = 0;
static time_t schedule_time = 0;
static int log_to_console = 0;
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

static inline void log_bytes(FILE* out, uint16_t size, const uint8_t* data) {
    fprintf(out, "%04u: %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u %03u\n",
            size, data[0], data[1], data[2], data[3], data[4],
            data[5], data[6], data[7], data[8], data[9], data[10]);
    fflush(out);
}

int main(int argc, char* argv[]) {
    int i;
    log_file = fopen("log.txt", "w");
    if (!log_file) {
        fprintf(stderr, "Cannot open log.txt for writing\n");
        return 1;
    }
    setvbuf(log_file, NULL, _IONBF, 0);
    
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--log-console") == 0) {
            log_to_console = 1;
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
    
    int control_sock = socket(AF_INET, SOCK_DGRAM, 0);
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
    
    struct sockaddr_in control_remote_addr;
    memset(&control_remote_addr, 0, sizeof(control_remote_addr));
    control_remote_addr.sin_family = AF_INET;
    control_remote_addr.sin_port = htons(REMOTE_CONTROL_PORT);
    inet_pton(AF_INET, CONTROL_IP, &control_remote_addr.sin_addr);
    
    uint8_t buffer[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);
    
    struct pollfd fds[3];
    fds[0].fd = recv_sock;
    fds[0].events = POLLIN;
    fds[1].fd = send_sock;
    fds[1].events = POLLIN;
    fds[2].fd = control_sock;
    fds[2].events = POLLIN;
    
    fprintf(log_file, "Listening for triggers on port %d, sending from port %d to %s:%d\n",
            LOCAL_TRIGGER_PORT, LOCAL_SEND_PORT, TARGET_IP, REMOTE_TARGET_PORT);
    if (log_to_console) {
        printf("Listening for triggers on port %d, sending from port %d to %s:%d\n",
               LOCAL_TRIGGER_PORT, LOCAL_SEND_PORT, TARGET_IP, REMOTE_TARGET_PORT);
    }
    
    uint32_t trigger_counter = 0;
    uint8_t byte7_value = 0;
    int stop_sent = 0;
    
    while (running) {
        time_t now = time(NULL);
        if (scheduled_start && now >= schedule_time) {
            send_enabled = 1;
            scheduled_start = 0;
            if (log_to_console) printf("Scheduled start activated\n");
        }
        
        int ret = poll(fds, 3, 0);
        
        if (ret < 0) continue;
        
        if (fds[0].revents & POLLIN) {
            ssize_t recvd = recvfrom(recv_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;
            
            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
            
            if (strcmp(from_ip, TRIGGER_IP) != 0) continue;
            
            if (recvd >= 100) {
                log_bytes(log_file, 100, buffer);
                if (log_to_console) log_bytes(stdout, 100, buffer);
            }
            
            if (recvd < 4) continue;
            
            uint32_t trigger_tact = ntohl(*(uint32_t*)buffer);
            
            trigger_counter++;
            
            if (trigger_counter % 100 == 0) {
                byte7_value++;
            }
            
            if (send_enabled) {
                struct YVToYLSPacket response_pkt;
                fill_response_packet(&response_pkt, trigger_tact, byte7_value);
                
                sendto(send_sock, &response_pkt, sizeof(response_pkt), 0,
                       (struct sockaddr*)&target_addr, sizeof(target_addr));
                
                log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&response_pkt);
                if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&response_pkt);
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
                log_bytes(log_file, 8192, buffer);
                fputc('\n', log_file);
                if (log_to_console) {
                    log_bytes(stdout, 8192, buffer);
                    fputc('\n', stdout);
                }
            }
        }
        
        if (fds[2].revents & POLLIN) {
            ssize_t recvd = recvfrom(control_sock, buffer, sizeof(buffer), 0,
                                      (struct sockaddr*)&from_addr, &from_len);
            if (recvd <= 0) continue;
            
            char from_ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
            
            if (strcmp(from_ip, CONTROL_IP) != 0) continue;
            
            if (recvd >= 4) {
                uint8_t cmd = buffer[0];
                uint8_t hour = buffer[1];
                uint8_t minute = buffer[2];
                uint8_t second = buffer[3];
                
                if (cmd == 0) {
                    if (!stop_sent) {
                        struct YVToYLSPacket stop_pkt;
                        fill_response_packet(&stop_pkt, 0, 0);
                        sendto(send_sock, &stop_pkt, sizeof(stop_pkt), 0,
                               (struct sockaddr*)&target_addr, sizeof(target_addr));
                        stop_sent = 1;
                    }
                    send_enabled = 0;
                    scheduled_start = 0;
                } else if (cmd == 3) {
                    time_t now = time(NULL);
                    struct tm* tm_now = localtime(&now);
                    tm_now->tm_hour = hour;
                    tm_now->tm_min = minute;
                    tm_now->tm_sec = second;
                    schedule_time = mktime(tm_now);
                    
                    if (schedule_time > now) {
                        scheduled_start = 1;
                        send_enabled = 0;
                        if (log_to_console) printf("Scheduled start at %02d:%02d:%02d\n", hour, minute, second);
                    } else {
                        send_enabled = 1;
                        scheduled_start = 0;
                    }
                    stop_sent = 0;
                }
            }
        }
    }
    
    fclose(log_file);
    close(recv_sock);
    close(send_sock);
    close(control_sock);
    return 0;
}