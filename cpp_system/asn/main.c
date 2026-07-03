// file: main.c
// Отправка UDP-пакетов с тактовым счетчиком (Windows/Linux)
// Version: 1.2

#ifdef _WIN32
    #include <winsock2.h>       // socket, bind, sendto, closesocket, WSAStartup, WSACleanup
    #include <windows.h>        // Sleep, SetConsoleCtrlHandler
    #pragma comment(lib, "ws2_32.lib")
#elif defined(__linux__) && (defined(__arm__) || defined(__aarch64__))
    #include <arpa/inet.h>      // inet_pton, htons, htonl
    #include <sys/socket.h>     // socket, bind, sendto, AF_INET, SOCK_DGRAM
    #include <unistd.h>         // close, usleep
    #include <signal.h>         // signal, sig_atomic_t
#endif

#include <stdint.h>
#include <string.h>
#include <stdio.h>

#define ASN_VERSION "1.4"
#define BUFFER_SIZE 100
#define LOCAL_PORT 200
#define TARGET_PORT 100
#define TARGET_IP "192.168.17.246"
#define SEND_INTERVAL_MS 10

static int verbose = 0;
static int local_port = LOCAL_PORT;
static int target_port = TARGET_PORT;
static char target_ip[32] = TARGET_IP;
static int local_ip_octet = 240;

#ifdef _WIN32
    static volatile int running = 1;

    BOOL WINAPI console_handler(DWORD signal) {
        if (signal == CTRL_C_EVENT || signal == CTRL_BREAK_EVENT) {
            running = 0;
            return TRUE;
        }
        return FALSE;
    }
#elif defined(__linux__) && (defined(__arm__) || defined(__aarch64__))
    #include <signal.h>
    static volatile sig_atomic_t running = 1;

    void signal_handler(int sig) {
        (void)sig;
        running = 0;
    }
#endif

static void print_help(const char *prog) {
    printf("Usage: %s [-h] [-v] [-lp <port>] [-tp <port>] [-tip <ip>]\n", prog);
    printf("  -h    Show this help\n");
    printf("  -v    Enable verbose log (packet send details)\n");
    printf("  -lp   Local port (default %d)\n", LOCAL_PORT);
    printf("  -tp   Target port (default %d)\n", TARGET_PORT);
    printf("  -tip  Target IP (default %s)\n", TARGET_IP);
    printf("  -lip  Local IP last octet (default %d)\n", 240);
}

static uint32_t tact_counter = 0;

int main(int argc, char *argv[]) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "-v") == 0) {
            verbose = 1;
        } else if ((strcmp(argv[i], "-lp") == 0) && (i + 1) < argc) {
            int val = LOCAL_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) local_port = val;
        } else if ((strcmp(argv[i], "-tp") == 0) && (i + 1) < argc) {
            int val = TARGET_PORT;
            sscanf(argv[++i], "%d", &val);
            if (val > 0 && val <= 65535) target_port = val;
        } else if ((strcmp(argv[i], "-tip") == 0) && (i + 1) < argc) {
            strncpy(target_ip, argv[++i], sizeof(target_ip) - 1);
            target_ip[sizeof(target_ip) - 1] = '\0';
        } else if ((strcmp(argv[i], "-lip") == 0) && (i + 1) < argc) {
            int val = 240;
            sscanf(argv[++i], "%d", &val);
            if (val >= 0 && val <= 255) local_ip_octet = val;
        }
    }
#ifdef _WIN32
    SetConsoleCtrlHandler(console_handler, TRUE);
    
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        fprintf(stderr, "WSAStartup() failed\n");
        return 1;
    }
#elif defined(__linux__) && (defined(__arm__) || defined(__aarch64__))
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
#endif

    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        fprintf(stderr, "socket() failed\n");
#ifdef _WIN32
        WSACleanup();
#endif
        return 1;
    }
    
    struct sockaddr_in local_addr;
    memset(&local_addr, 0, sizeof(local_addr));
    local_addr.sin_family = AF_INET;
    local_addr.sin_port = htons(local_port);
    local_addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(sock, (struct sockaddr*)&local_addr, sizeof(local_addr)) < 0) {
        fprintf(stderr, "bind() failed on port %d\n", local_port);
#ifdef _WIN32
        closesocket(sock);
        WSACleanup();
#elif defined(__linux__) && (defined(__arm__) || defined(__aarch64__))
        close(sock);
#endif
        return 1;
    }
    
    struct sockaddr_in target_addr;
    memset(&target_addr, 0, sizeof(target_addr));
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons(target_port);
    inet_pton(AF_INET, target_ip, &target_addr.sin_addr);
    
    uint8_t buffer[BUFFER_SIZE];
    
    printf("192.168.17.%d: %d -> %s: %d\n", local_ip_octet, local_port, target_ip, target_port);
    
    while (running) {
        memset(buffer, 0, BUFFER_SIZE);
        
        uint32_t tact_network = htonl(tact_counter);
        memcpy(buffer, &tact_network, 4);
        
        int sent = sendto(sock, (const char*)buffer, BUFFER_SIZE, 0,
                          (struct sockaddr*)&target_addr, sizeof(target_addr));
        
        if (sent == BUFFER_SIZE) {
            if (verbose || (tact_counter % 1000 == 0)) {
                printf("Sent packet %u (0x%x)\n", tact_counter, tact_counter);
            }
        } else {
            fprintf(stderr, "Send failed, sent=%d\n", sent);
        }
        
        if (tact_counter == UINT32_MAX) {
            tact_counter = 0;
        } else {
            tact_counter++;
        }
        
#ifdef _WIN32
        Sleep(SEND_INTERVAL_MS);
#elif defined(__linux__) && (defined(__arm__) || defined(__aarch64__))
        usleep(SEND_INTERVAL_MS * 1000UL);
#endif
    }
    
#ifdef _WIN32
    closesocket(sock);
    WSACleanup();
#elif defined(__linux__) && (defined(__arm__) || defined(__aarch64__))
    close(sock);
#endif

    printf("Stopped. Total packets sent: %u\n", tact_counter);
    return 0;
}