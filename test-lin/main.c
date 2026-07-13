// udp_linux.c
// Компиляция для ARM: arm-linux-gnueabihf-gcc -O2 -static -pthread udp_linux.c -o udp_linux
// Запуск на Linux: ./udp_linux [server|client server_ip]

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <sched.h>
#include <time.h>
#include <pthread.h>
#include <signal.h>

#define PORT_SEND 8888
#define PORT_RECV 8889
#define SMALL_PKT_SIZE 152
#define LARGE_PKT_SIZE 8192
#define INTERVAL_NS (10 * 1000000LL) // 10 ms

static clockid_t clk = CLOCK_MONOTONIC;

void set_realtime_priority() {
    struct sched_param param = { .sched_priority = 99 };
    if (sched_setscheduler(0, SCHED_FIFO, &param) == -1) {
        perror("sched_setscheduler (need root)");
    }
    
    pthread_t th = pthread_self();
    pthread_setschedparam(th, SCHED_FIFO, &param);
}

void configure_socket(int fd) {
    int buf = 8192;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &buf, sizeof(buf));
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &buf, sizeof(buf));
    
    int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    
    // Отключаем Coalescing и задержки
    int tos = 0xB8; // EF PHB
    setsockopt(fd, IPPROTO_IP, IP_TOS, &tos, sizeof(tos));
    
    // Неблокирующий режим для таймаутов
    int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

void precise_nanosleep(long long ns) {
    struct timespec req = { .tv_sec = ns / 1000000000LL,
                            .tv_nsec = ns % 1000000000LL };
    struct timespec rem;
    while (clock_nanosleep(clk, 0, &req, &rem) == EINTR) {
        req = rem;
    }
}

void server_mode() {
    int sock_send = socket(AF_INET, SOCK_DGRAM, 0);
    int sock_recv = socket(AF_INET, SOCK_DGRAM, 0);
    
    configure_socket(sock_send);
    configure_socket(sock_recv);
    
    struct sockaddr_in addr_recv = {
        .sin_family = AF_INET,
        .sin_port = htons(PORT_RECV),
        .sin_addr.s_addr = INADDR_ANY
    };
    
    if (bind(sock_recv, (struct sockaddr*)&addr_recv, sizeof(addr_recv)) == -1) {
        perror("bind");
        exit(1);
    }
    
    printf("Linux server on port %d, replying with %d bytes\n", PORT_RECV, LARGE_PKT_SIZE);
    set_realtime_priority();
    
    char small_buf[SMALL_PKT_SIZE];
    char large_buf[LARGE_PKT_SIZE];
    memset(large_buf, 0xAB, LARGE_PKT_SIZE);
    
    struct sockaddr_in client_addr;
    socklen_t client_len = sizeof(client_addr);
    
    struct timespec now, next;
    clock_gettime(clk, &next);
    
    while (1) {
        int ret = recvfrom(sock_recv, small_buf, SMALL_PKT_SIZE, 0,
                          (struct sockaddr*)&client_addr, &client_len);
        if (ret > 0) {
            clock_gettime(clk, &now);
            long latency_ns = (now.tv_sec - next.tv_sec) * 1000000000L +
                              (now.tv_nsec - next.tv_nsec);
            if (latency_ns > 900000) { // >0.9ms
                printf("Warning: latency %.3f ms\n", latency_ns / 1000000.0);
            }
            
            sendto(sock_send, large_buf, LARGE_PKT_SIZE, 0,
                   (struct sockaddr*)&client_addr, client_len);
            next = now;
        }
    }
}

void client_mode(const char *server_ip) {
    int sock_send = socket(AF_INET, SOCK_DGRAM, 0);
    int sock_recv = socket(AF_INET, SOCK_DGRAM, 0);
    
    configure_socket(sock_send);
    configure_socket(sock_recv);
    
    struct sockaddr_in addr_send = {
        .sin_family = AF_INET,
        .sin_port = htons(PORT_RECV)
    };
    inet_pton(AF_INET, server_ip, &addr_send.sin_addr);
    
    struct sockaddr_in addr_recv = {
        .sin_family = AF_INET,
        .sin_port = htons(PORT_SEND),
        .sin_addr.s_addr = INADDR_ANY
    };
    bind(sock_recv, (struct sockaddr*)&addr_recv, sizeof(addr_recv));
    
    set_realtime_priority();
    
    char small_buf[SMALL_PKT_SIZE];
    char large_buf[LARGE_PKT_SIZE];
    memset(small_buf, 0xCD, SMALL_PKT_SIZE);
    
    struct timespec start, now, next_send;
    clock_gettime(clk, &start);
    next_send = start;
    
    for (int seq = 0; seq < 100000; seq++) {
        precise_nanosleep(INTERVAL_NS);
        
        clock_gettime(clk, &now);
        sendto(sock_send, small_buf, SMALL_PKT_SIZE, 0,
               (struct sockaddr*)&addr_send, sizeof(addr_send));
        
        // Неблокирующее чтение с таймаутом 1 мс
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(sock_recv, &fds);
        struct timeval tv = {0, 1000};
        if (select(sock_recv+1, &fds, NULL, NULL, &tv) > 0) {
            struct sockaddr_in from;
            socklen_t from_len = sizeof(from);
            int ret = recvfrom(sock_recv, large_buf, LARGE_PKT_SIZE, 0,
                              (struct sockaddr*)&from, &from_len);
            if (ret == LARGE_PKT_SIZE) {
                struct timespec end;
                clock_gettime(clk, &end);
                long rtt_ns = (end.tv_sec - now.tv_sec) * 1000000000L +
                              (end.tv_nsec - now.tv_nsec);
                printf("RTT: %.3f ms\n", rtt_ns / 1000000.0);
                if (rtt_ns >= 1000000) printf(" *** EXCEEDED 1ms ***\n");
            }
        } else {
            printf("Timeout, packet lost seq=%d\n", seq);
        }
        
        // Дрейф не накапливаем
        next_send.tv_nsec += INTERVAL_NS;
        while (next_send.tv_nsec >= 1000000000) {
            next_send.tv_nsec -= 1000000000;
            next_send.tv_sec++;
        }
    }
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s server\n       %s client <server_ip>\n", 
                argv[0], argv[0]);
        return 1;
    }
    
    // Отключаем сигналы, которые могут вызвать задержки
    signal(SIGPIPE, SIG_IGN);
    
    if (strcmp(argv[1], "server") == 0) {
        server_mode();
    } else if (strcmp(argv[1], "client") == 0 && argc == 3) {
        client_mode(argv[2]);
    } else {
        fprintf(stderr, "Invalid arguments\n");
        return 1;
    }
    
    return 0;
}