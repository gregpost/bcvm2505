// file: main.c
// Отправка UDP посылки с содержимым файла timecodes.ini (Windows/Linux)

#ifdef _WIN32
#include <winsock2.h>               // socket, sendto, closesocket, bind, WSADATA, WSAStartup
#else
#include <sys/socket.h>             // socket, sendto, bind
#include <arpa/inet.h>              // inet_addr, htons
#include <unistd.h>                 // close
#endif
#include <stdint.h>                 // uint8_t
#include <sys/stat.h>               // stat
#include <string.h>                 // memset, memcpy
#include <stdio.h>                  // printf, fprintf, stderr, FILE, fopen, fread, fclose
#include <stdlib.h>                 // malloc, free

#define TARGET_IP "192.168.17.246"  // Куда отправляем (хост-получатель)
#define LOCAL_PORT 5000             // С какого порта отправляем
#define REMOTE_PORT 4000            // На какой порт отправляем
#define DEFAULT_FILE "timecodes.ini"

int main(int argc, char* argv[]) {
    const char* filepath = (argc > 1) ? argv[1] : DEFAULT_FILE;
    
    struct stat st;
    if (stat(filepath, &st) != 0) {
        fprintf(stderr, "File not found: %s\n", filepath);
        return 1;
    }
    long file_size = st.st_size;
    
    FILE* f = fopen(filepath, "rb");
    if (!f) {
        fprintf(stderr, "Cannot open file: %s\n", filepath);
        return 1;
    }
    
    uint8_t* packet = (uint8_t*)malloc(file_size);
    if (!packet) {
        fprintf(stderr, "Memory allocation failed\n");
        fclose(f);
        return 1;
    }
    fread(packet, 1, file_size, f);
    fclose(f);
    
    #ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
    #endif
    
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        fprintf(stderr, "socket() failed\n");
        free(packet);
        #ifdef _WIN32
        WSACleanup();
        #endif
        return 1;
    }
    
    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(LOCAL_PORT);
    local_addr.sin_addr.s_addr = INADDR_ANY;
    bind(sock, (struct sockaddr*)&local_addr, sizeof(local_addr));
    
    struct sockaddr_in remote_addr;
    memset(&remote_addr, 0, sizeof(remote_addr));
    remote_addr.sin_family = AF_INET;
    remote_addr.sin_port = htons(REMOTE_PORT);
    remote_addr.sin_addr.s_addr = inet_addr(TARGET_IP);
    
    sendto(sock, (char*)packet, (int)file_size, 0,
           (struct sockaddr*)&remote_addr, sizeof(remote_addr));
    
    printf("Sent %s to %s:%d (%ld bytes)\n",
           filepath, TARGET_IP, REMOTE_PORT, file_size);
    
    free(packet);
    
    #ifdef _WIN32
    closesocket(sock);
    WSACleanup();
    #else
    close(sock);
    #endif
    return 0;
}