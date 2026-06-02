// file: main.c
// Отправка UDP команды старт/стоп с временем запуска (Windows/Linux)

#ifdef _WIN32
#include <winsock2.h>               // socket, sendto, closesocket, bind, WSADATA, WSAStartup
#else
#include <sys/socket.h>             // socket, sendto, bind
#include <arpa/inet.h>              // inet_addr, htons
#include <unistd.h>                 // close
#endif
#include <stdint.h>                 // uint8_t
#include <string.h>                 // memset
#include <stdio.h>                  // printf, fprintf, stderr
#include <stdlib.h>                 // atoi

#define TARGET_IP "192.168.17.246"  // Куда отправляем (хост-получатель)
#define LOCAL_PORT 5000             // С какого порта отправляем
#define REMOTE_PORT 4000            // На какой порт отправляем

int main(int argc, char* argv[]) {
    if (argc != 5) {
        fprintf(stderr, "Usage: %s <0|3> <hour> <minute> <second>\n", argv[0]);
        return 1;
    }
    
    int cmd = atoi(argv[1]);
    if (cmd != 0 && cmd != 3) {
        fprintf(stderr, "Command must be 0 (stop) or 3 (start)\n");
        return 1;
    }
    
    int hour = atoi(argv[2]);
    int minute = atoi(argv[3]);
    int second = atoi(argv[4]);
    
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
        fprintf(stderr, "Invalid time\n");
        return 1;
    }
    
    #ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
    #endif
    
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        fprintf(stderr, "socket() failed\n");
        #ifdef _WIN32
        WSACleanup();
        #endif
        return 1;
    }
    
    // Привязываемся к нужному локальному порту, IP система выберет сама (INADDR_ANY)
    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(LOCAL_PORT);
    local_addr.sin_addr.s_addr = INADDR_ANY;
    bind(sock, (struct sockaddr*)&local_addr, sizeof(local_addr));
    
    // Адрес получателя
    struct sockaddr_in remote_addr;
    memset(&remote_addr, 0, sizeof(remote_addr));
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(REMOTE_PORT);
    remote_addr.sin_addr.s_addr = inet_addr(TARGET_IP);
    
    uint8_t packet[4];
    packet[0] = (uint8_t)cmd;
    packet[1] = (uint8_t)hour;
    packet[2] = (uint8_t)minute;
    packet[3] = (uint8_t)second;
    
    sendto(sock, (char*)packet, sizeof(packet), 0,
           (struct sockaddr*)&remote_addr, sizeof(remote_addr));
    
    printf("Command %s sent to %s:%d (start time: %02d:%02d:%02d)\n",
           cmd == 3 ? "START" : "STOP", TARGET_IP, REMOTE_PORT, hour, minute, second);
    
    #ifdef _WIN32
    closesocket(sock);
    WSACleanup();
    #else
    close(sock);
    #endif
    return 0;
}