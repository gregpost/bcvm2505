// file: control_sender.c
// Отправка UDP команды старт/стоп (Windows)

#include <winsock2.h>               // socket, sendto, closesocket, bind
#include <stdint.h>                 // uint8_t
#include <string.h>                 // memset
#include <stdio.h>                  // printf, fprintf, stderr
#include <stdlib.h>                 // atoi

#define CONTROL_IP "192.168.17.246"
#define LOCAL_PORT 33
#define REMOTE_PORT 22
#define FIXED_BYTE 0xA5

int main(int argc, char* argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <0|3>\n", argv[0]);
        return 1;
    }
    
    int cmd = atoi(argv[1]);
    if (cmd != 0 && cmd != 3) {
        fprintf(stderr, "Argument must be 0 (stop) or 3 (start)\n");
        return 1;
    }
    
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
    
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        fprintf(stderr, "socket() failed\n");
        WSACleanup();
        return 1;
    }
    
    struct sockaddr_in remote_addr;
    memset(&remote_addr, 0, sizeof(remote_addr));
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(REMOTE_PORT);
    remote_addr.sin_addr.s_addr = inet_addr(CONTROL_IP);
    
    uint8_t packet[8];
    memset(packet, 0, sizeof(packet));
    packet[0] = FIXED_BYTE;
    packet[1] = (uint8_t)cmd;
    
    uint8_t cnt = 0;
    for (int i = 0; i < 7; i++) {
        cnt ^= packet[i];
    }
    packet[7] = cnt;
    
    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(LOCAL_PORT);
    local_addr.sin_addr.s_addr = INADDR_ANY;
    bind(sock, (struct sockaddr*)&local_addr, sizeof(local_addr));
    
    sendto(sock, (char*)packet, sizeof(packet), 0,
           (struct sockaddr*)&remote_addr, sizeof(remote_addr));
    
    printf("Command %s sent to %s:%d\n",
           cmd == 3 ? "START" : "STOP", CONTROL_IP, REMOTE_PORT);
    
    closesocket(sock);
    WSACleanup();
    return 0;
}