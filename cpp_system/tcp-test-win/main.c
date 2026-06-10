// file: tcp_ping_client.c
// TCP ping client: отправляет пакеты с заданным интервалом, замеряет RTT для каждого
// Совместим с Windows и Linux

#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <stdlib.h>
#include <stdint.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define usleep(us) Sleep((us) / 1000)
#define close(s) closesocket(s)
typedef int ssize_t;
#define send(s,b,l,f) send(s, (const char*)(b), (int)(l), (int)(f))
#define recv(s,b,l,f) recv(s, (char*)(b), (int)(l), (int)(f))
#pragma comment(lib, "ws2_32.lib")
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/time.h>
#endif

#define DEFAULT_PORT 5201
#define DEFAULT_INTERVAL_MS 10
#define DEFAULT_COUNT 0
#define PAYLOAD_SIZE 152

static volatile sig_atomic_t running = 1;

void sig_handler(int sig) { (void)sig; running = 0; }

static int64_t time_us(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq = {0};
    LARGE_INTEGER counter;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return (int64_t)(counter.QuadPart * 1000000 / freq.QuadPart);
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
#endif
}

int main(int argc, char* argv[]) {
    const char* server_ip = NULL;
    int port = DEFAULT_PORT;
    int interval_ms = DEFAULT_INTERVAL_MS;
    int max_count = DEFAULT_COUNT;
    int sock;
    struct sockaddr_in addr;
    uint8_t send_buf[PAYLOAD_SIZE];
    uint8_t recv_buf[PAYLOAD_SIZE];
    int64_t total_rtt_us = 0;
    int64_t min_rtt_us = INT64_MAX;
    int64_t max_rtt_us = 0;
    int count = 0;
    int lost = 0;

#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && (i + 1) < argc) {
            port = atoi(argv[++i]);
            if (port < 1 || port > 65535) port = DEFAULT_PORT;
        } else if (strcmp(argv[i], "-i") == 0 && (i + 1) < argc) {
            interval_ms = atoi(argv[++i]);
            if (interval_ms < 1) interval_ms = DEFAULT_INTERVAL_MS;
        } else if (strcmp(argv[i], "-c") == 0 && (i + 1) < argc) {
            max_count = atoi(argv[++i]);
        } else if (argv[i][0] != '-') {
            server_ip = argv[i];
        }
    }

    if (!server_ip) {
        printf("Usage: %s <IP> [-p port] [-i interval_ms] [-c count]\n", argv[0]);
        return 1;
    }

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    memset(send_buf, 0xAA, sizeof(send_buf));
    *(uint32_t*)send_buf = 0;

    sock = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) { perror("socket"); return 1; }

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, server_ip, &addr.sin_addr) != 1) {
        perror("inet_pton"); close(sock); return 1;
    }

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("connect"); close(sock); return 1;
    }

    printf("TCP ping to %s:%d, interval=%d ms, payload=%d bytes\n",
           server_ip, port, interval_ms, PAYLOAD_SIZE);
    printf("%-8s %-12s %-12s\n", "Seq", "RTT(ms)", "Status");

    while (running && (max_count == 0 || count < max_count)) {
        *(uint32_t*)send_buf = htonl(count);
        int64_t t0 = time_us();

        ssize_t sent = send(sock, send_buf, sizeof(send_buf), 0);
        if (sent != sizeof(send_buf)) { lost++; printf("%-8d %-12s %-12s\n", count, "-", "SEND_ERR"); count++; continue; }

        ssize_t recvd = recv(sock, recv_buf, sizeof(recv_buf), 0);
        int64_t t1 = time_us();

        if (recvd == sizeof(recv_buf) && memcmp(send_buf, recv_buf, sizeof(send_buf)) == 0) {
            int64_t rtt_us = t1 - t0;
            double rtt_ms = rtt_us / 1000.0;
            total_rtt_us += rtt_us;
            if (rtt_us < min_rtt_us) min_rtt_us = rtt_us;
            if (rtt_us > max_rtt_us) max_rtt_us = rtt_us;
            printf("%-8d %-12.3f %-12s\n", count, rtt_ms, "OK");
        } else {
            lost++;
            printf("%-8d %-12s %-12s\n", count, "-", "CORRUPT");
        }

        count++;
        usleep(interval_ms * 1000);
    }

    close(sock);

#ifdef _WIN32
    WSACleanup();
#endif

    printf("\n=== Statistics ===\n");
    printf("Sent: %d, Lost: %d (%.1f%%)\n", count, lost, count > 0 ? (lost * 100.0 / count) : 0);
    if (count - lost > 0) {
        printf("RTT min/avg/max: %.3f / %.3f / %.3f ms\n",
               min_rtt_us / 1000.0,
               (total_rtt_us / (count - lost)) / 1000.0,
               max_rtt_us / 1000.0);
    }

    return 0;
}