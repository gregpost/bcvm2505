// udp_windows.c
// Компиляция: cl /O2 /MT udp_windows.c ws2_32.lib

#define _WIN32_WINNT 0x0601
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#pragma comment(lib, "ws2_32.lib")

#define PORT_SEND 8888
#define PORT_RECV 8889
#define SMALL_PKT_SIZE 152
#define LARGE_PKT_SIZE 8192
#define INTERVAL_MS 10

static LARGE_INTEGER perf_freq;

void sleep_until_ns(LARGE_INTEGER *next_time) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    while (now.QuadPart < next_time->QuadPart) {
        if (next_time->QuadPart - now.QuadPart > 1000) {
            Sleep(0);
        }
        QueryPerformanceCounter(&now);
    }
}

void set_realtime_priority() {
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
}

void configure_socket(SOCKET sock) {
    int buf_size = 8192;
    setsockopt(sock, SOL_SOCKET, SO_RCVBUF, (char*)&buf_size, sizeof(buf_size));
    setsockopt(sock, SOL_SOCKET, SO_SNDBUF, (char*)&buf_size, sizeof(buf_size));
    
    BOOL reuse = TRUE;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (char*)&reuse, sizeof(reuse));
    
    // Отключаем алгоритм Нейгла (только для TCP, но UDP игнорирует)
    // Для UDP важнее маленькие буферы и приоритет
    
    // Приоритет трафика через TOS (только если определено)
    #ifdef IP_TOS
    DWORD dscp = 0xB8; // EF (46)
    setsockopt(sock, IPPROTO_IP, IP_TOS, (char*)&dscp, sizeof(dscp));
    #endif
}

void server_mode() {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2,2), &wsa) != 0) {
        printf("WSAStartup failed\n");
        return;
    }
    
    SOCKET sock_send = socket(AF_INET, SOCK_DGRAM, 0);
    SOCKET sock_recv = socket(AF_INET, SOCK_DGRAM, 0);
    
    if (sock_send == INVALID_SOCKET || sock_recv == INVALID_SOCKET) {
        printf("Socket creation failed\n");
        WSACleanup();
        return;
    }
    
    configure_socket(sock_send);
    configure_socket(sock_recv);
    
    struct sockaddr_in addr_recv = {0};
    addr_recv.sin_family = AF_INET;
    addr_recv.sin_port = htons(PORT_RECV);
    addr_recv.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(sock_recv, (struct sockaddr*)&addr_recv, sizeof(addr_recv)) != 0) {
        printf("Bind failed: %d\n", WSAGetLastError());
        closesocket(sock_send);
        closesocket(sock_recv);
        WSACleanup();
        return;
    }
    
    printf("Server listening on port %d, will reply with %d bytes\n", 
           PORT_RECV, LARGE_PKT_SIZE);
    
    set_realtime_priority();
    
    char small_buf[SMALL_PKT_SIZE];
    char large_buf[LARGE_PKT_SIZE];
    memset(large_buf, 0xAB, LARGE_PKT_SIZE);
    
    struct sockaddr_in client_addr;
    int client_len = sizeof(client_addr);
    
    LARGE_INTEGER now, last_recv;
    QueryPerformanceCounter(&last_recv);
    
    printf("Press Ctrl+C to stop\n");
    
    while (1) {
        int ret = recvfrom(sock_recv, small_buf, SMALL_PKT_SIZE, 0,
                          (struct sockaddr*)&client_addr, &client_len);
        if (ret > 0) {
            QueryPerformanceCounter(&now);
            double latency_ms = (now.QuadPart - last_recv.QuadPart) * 1000.0 / perf_freq.QuadPart;
            
            if (latency_ms > 0.9) {
                printf("Warning: inter-arrival latency %.3f ms\n", latency_ms);
            }
            
            // Немедленный ответ
            int sent = sendto(sock_send, large_buf, LARGE_PKT_SIZE, 0,
                             (struct sockaddr*)&client_addr, client_len);
            if (sent != LARGE_PKT_SIZE) {
                printf("Send failed: %d\n", WSAGetLastError());
            }
            
            last_recv = now;
        } else if (ret == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err != WSAEWOULDBLOCK) {
                printf("Recv error: %d\n", err);
                break;
            }
        }
        
        // Небольшая пауза, чтобы не грузить CPU
        Sleep(0);
    }
    
    closesocket(sock_send);
    closesocket(sock_recv);
    WSACleanup();
}

void client_mode(const char *server_ip) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2,2), &wsa) != 0) {
        printf("WSAStartup failed\n");
        return;
    }
    
    SOCKET sock_send = socket(AF_INET, SOCK_DGRAM, 0);
    SOCKET sock_recv = socket(AF_INET, SOCK_DGRAM, 0);
    
    if (sock_send == INVALID_SOCKET || sock_recv == INVALID_SOCKET) {
        printf("Socket creation failed\n");
        WSACleanup();
        return;
    }
    
    configure_socket(sock_send);
    configure_socket(sock_recv);
    
    struct sockaddr_in addr_send = {0};
    addr_send.sin_family = AF_INET;
    addr_send.sin_port = htons(PORT_RECV);
    inet_pton(AF_INET, server_ip, &addr_send.sin_addr);
    
    struct sockaddr_in addr_recv = {0};
    addr_recv.sin_family = AF_INET;
    addr_recv.sin_port = htons(PORT_SEND);
    addr_recv.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(sock_recv, (struct sockaddr*)&addr_recv, sizeof(addr_recv)) != 0) {
        printf("Bind failed for recv: %d\n", WSAGetLastError());
        closesocket(sock_send);
        closesocket(sock_recv);
        WSACleanup();
        return;
    }
    
    // Устанавливаем неблокирующий режим для recvfrom
    u_long mode = 1;
    ioctlsocket(sock_recv, FIONBIO, &mode);
    
    set_realtime_priority();
    
    char small_buf[SMALL_PKT_SIZE];
    char large_buf[LARGE_PKT_SIZE];
    memset(small_buf, 0xCD, SMALL_PKT_SIZE);
    
    LARGE_INTEGER start_time, send_time, recv_time, next_send;
    QueryPerformanceFrequency(&perf_freq);
    QueryPerformanceCounter(&start_time);
    next_send = start_time;
    
    int packets_sent = 0;
    int packets_received = 0;
    int timeouts = 0;
    
    printf("Starting test...\n");
    printf("Press Ctrl+C to stop\n\n");
    
    while (packets_sent < 1000) { // Send 1000 packets for test
        sleep_until_ns(&next_send);
        
        QueryPerformanceCounter(&send_time);
        
        // Отправляем 152 байта
        int sent = sendto(sock_send, small_buf, SMALL_PKT_SIZE, 0,
                         (struct sockaddr*)&addr_send, sizeof(addr_send));
        if (sent != SMALL_PKT_SIZE) {
            printf("Send failed: %d\n", WSAGetLastError());
            break;
        }
        packets_sent++;
        
        // Ждём ответ с таймаутом 1 мс
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(sock_recv, &fds);
        struct timeval tv = {0, 1}; // 1 мс таймаут
        
        int select_result = select(0, &fds, NULL, NULL, &tv);
        
        if (select_result > 0) {
            struct sockaddr_in from;
            int from_len = sizeof(from);
            int ret = recvfrom(sock_recv, large_buf, LARGE_PKT_SIZE, 0,
                              (struct sockaddr*)&from, &from_len);
            if (ret == LARGE_PKT_SIZE) {
                QueryPerformanceCounter(&recv_time);
                double rtt_ms = (recv_time.QuadPart - send_time.QuadPart) * 1000.0 / perf_freq.QuadPart;
                packets_received++;
                
                printf("Packet %d: RTT = %.3f ms", packets_sent, rtt_ms);
                if (rtt_ms >= 1.0) {
                    printf(" *** EXCEEDED 1ms ***");
                }
                printf("\n");
            } else {
                printf("Packet %d: Wrong size received (%d)\n", packets_sent, ret);
            }
        } else if (select_result == 0) {
            timeouts++;
            printf("Packet %d: TIMEOUT (no response within 1ms)\n", packets_sent);
        } else {
            printf("Select error: %d\n", WSAGetLastError());
            break;
        }
        
        // Планируем следующую отправку через 10 мс
        next_send.QuadPart += (INTERVAL_MS * perf_freq.QuadPart) / 1000;
        
        // Предотвращаем дрейф
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (next_send.QuadPart <= now.QuadPart) {
            next_send = now;
            next_send.QuadPart += (INTERVAL_MS * perf_freq.QuadPart) / 1000;
        }
    }
    
    printf("\n=== RESULTS ===\n");
    printf("Packets sent: %d\n", packets_sent);
    printf("Packets received: %d\n", packets_received);
    printf("Timeouts: %d\n", timeouts);
    printf("Loss rate: %.1f%%\n", (packets_sent - packets_received) * 100.0 / packets_sent);
    
    closesocket(sock_send);
    closesocket(sock_recv);
    WSACleanup();
}

int main(int argc, char *argv[]) {
    QueryPerformanceFrequency(&perf_freq);
    
    if (argc < 2) {
        printf("Usage:\n");
        printf("  %s server\n", argv[0]);
        printf("  %s client <server_ip>\n", argv[0]);
        printf("\nExample:\n");
        printf("  %s server\n", argv[0]);
        printf("  %s client 192.168.1.100\n", argv[0]);
        return 1;
    }
    
    if (strcmp(argv[1], "server") == 0) {
        server_mode();
    } else if (strcmp(argv[1], "client") == 0 && argc == 3) {
        client_mode(argv[2]);
    } else {
        printf("Invalid arguments\n");
        return 1;
    }
    
    return 0;
}