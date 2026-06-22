// file: main.c
// Отправка UDP посылки с содержимым файла timecodes.ini с ведением журнала (Windows/Linux)

#ifdef _WIN32
#include <winsock2.h>               // socket, sendto, closesocket, bind, WSADATA, WSAStartup
#else
#include <sys/socket.h>             // socket, sendto, bind
#include <arpa/inet.h>              // inet_addr, htons
#include <unistd.h>                 // close
#endif
#include <stdint.h>                 // uint8_t
#include <sys/stat.h>               // stat
#include <string.h>                 // memset, memcpy, strncpy, strstr, sscanf
#include <stdio.h>                  // printf, fprintf, stderr, FILE, fopen, fread, fclose, snprintf
#include <stdlib.h>                 // malloc, free
#include <time.h>                   // time, gmtime, gmtime_r, mktime
#include <signal.h>                 // signal, sig_atomic_t, SIGINT, SIGTERM

#ifdef _WIN32
#include <windows.h>                // Sleep, SetConsoleOutputCP, CP_UTF8
#define sleep_ms(x) Sleep(x)
#else
#include <time.h>                   // clock_gettime, timespec, CLOCK_MONOTONIC
#include <unistd.h>                 // usleep
#define sleep_ms(x) usleep((x) * 1000)
#endif

#define PROGRAM_VERSION "1.4.4"
#define TARGET_IP "192.168.17.246"
#define LOCAL_PORT 5000
#define REMOTE_PORT 4000
#define DEFAULT_FILE "timecodes.ini"
#define TFTP_PORT 69
#define TFTP_WRQ 2
#define TFTP_DATA 3
#define TFTP_ACK 4
#define TFTP_BLOCK_SIZE 512
#define MAX_LINE 1024
#define MAX_JOURNAL_ENTRIES 100000

static char journal[MAX_JOURNAL_ENTRIES][MAX_LINE];
static int journal_count = 0;
static int save_journal = 0;
static const char* journal_file = NULL;
static long long start_ms = 0;
static volatile sig_atomic_t running = 1;
static time_t schedule_time = 0;
static int start_hour = -1, start_min = -1, start_sec = -1;
static int start_delay_ms = -1;
static char timecodes_names[256][64];
static int32_t timecodes_offsets[256];
static int timecode_count = 0;
static int32_t first_offset_ms = 0;
static int use_tftp = 0;
static const char* tftp_file = NULL;
static const char* tftp_remote_path = "/home/cyclogram.ini";

#ifdef _WIN32
static BOOL WINAPI ctrl_handler(DWORD ctrl_type) {
    (void)ctrl_type;
    running = 0;
    return TRUE;
}
#else
static void ctrl_handler(int sig) {
    (void)sig;
    running = 0;
}
#endif

#ifndef _WIN32
static long long get_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}
#endif

static const char* get_state_for_elapsed(int32_t elapsed_ms) {
    if (timecode_count == 0) return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА";
    for (int i = timecode_count - 1; i >= 0; i--) {
        if (elapsed_ms >= timecodes_offsets[i]) {
            return timecodes_names[i];
        }
    }
    return "ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА";
}

static void parse_timecodes(const char* content, size_t len) {
    const char* p = content;
    const char* end = content + len;
    timecode_count = 0;
    first_offset_ms = 0;
    start_hour = -1; start_min = -1; start_sec = -1;
    start_delay_ms = -1;
    while (p < end && timecode_count < 256) {
        const char* nl = p;
        while (nl < end && *nl != '\n' && *nl != '\r') nl++;
        size_t line_len = nl - p;
        if (line_len > 0 && line_len < MAX_LINE) {
            char line[MAX_LINE];
            memcpy(line, p, line_len);
            line[line_len] = '\0';
            if (strncmp(line, "START_UTC_TIME", 14) == 0) {
                sscanf(line, " START_UTC_TIME = %d : %d : %d", &start_hour, &start_min, &start_sec);
            } else if (strncmp(line, "START_DELAY_MS", 14) == 0) {
                sscanf(line, " START_DELAY_MS = %d", &start_delay_ms);
            } else if (strstr(line, "=")) {
                char name[64];
                int32_t offset;
                if (sscanf(line, " %63[^=]= %d", name, &offset) == 2) {
                    size_t name_len = strlen(name);
                    while (name_len > 0 && name[name_len-1] == ' ') name[--name_len] = '\0';
                    if (timecode_count == 0) first_offset_ms = offset;
                    strncpy(timecodes_names[timecode_count], name, 63);
                    timecodes_names[timecode_count][63] = '\0';
                    timecodes_offsets[timecode_count] = offset;
                    timecode_count++;
                }
            }
        }
        p = nl;
        while (p < end && (*p == '\n' || *p == '\r')) p++;
    }
}

static void add_journal_entry(const char* state) {
    if (!save_journal || journal_count >= MAX_JOURNAL_ENTRIES) return;
    time_t now = time(NULL);
    struct tm utc_tm;
#ifdef _WIN32
    gmtime_s(&utc_tm, &now);
#else
    gmtime_r(&now, &utc_tm);
#endif
#ifdef _WIN32
    long long elapsed_ms = GetTickCount64() - start_ms;
#else
    long long elapsed_ms = get_mono_ms() - start_ms;
#endif
    snprintf(journal[journal_count], MAX_LINE,
             "Elapsed: %lld ms UTC: [%04d-%02d-%02d %02d:%02d:%02d] State: %s",
             elapsed_ms,
             utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
             utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, state);
    journal_count++;
}

static void add_journal_entry_ms(const char* state, long long elapsed_ms) {
    if (!save_journal || journal_count >= MAX_JOURNAL_ENTRIES) return;
    time_t now = time(NULL);
    struct tm utc_tm;
#ifdef _WIN32
    gmtime_s(&utc_tm, &now);
#else
    gmtime_r(&now, &utc_tm);
#endif
    snprintf(journal[journal_count], MAX_LINE,
             "Elapsed: %lld ms UTC: [%04d-%02d-%02d %02d:%02d:%02d] State: %s",
             elapsed_ms,
             utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
             utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, state);
    journal_count++;
}

static int tftp_send_file(const char* server_ip, const char* filepath) {
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return -1;
#endif
    FILE* f = fopen(filepath, "rb");
    if (!f) {
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in server;
    server.sin_family = AF_INET;
    server.sin_port = htons(TFTP_PORT);
    server.sin_addr.s_addr = inet_addr(server_ip);
    int timeout = 5000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (char*)&timeout, sizeof(timeout));
    uint8_t buf[4 + TFTP_BLOCK_SIZE];
    const char* fname = tftp_remote_path;
    if (!fname) {
        fname = strrchr(filepath, '/');
        if (!fname) fname = strrchr(filepath, '\\');
        if (!fname) fname = filepath;
        else fname++;
    }
    int fnlen = strlen(fname);
    buf[0] = 0; buf[1] = TFTP_WRQ;
    memcpy(buf + 2, fname, fnlen + 1);
    memcpy(buf + 2 + fnlen + 1, "octet", 6);
    sendto(sock, (char*)buf, 2 + fnlen + 1 + 6, 0, (struct sockaddr*)&server, sizeof(server));
    struct sockaddr_in from;
    int from_len = sizeof(from);
    int rr = recvfrom(sock, (char*)buf, sizeof(buf), 0, (struct sockaddr*)&from, &from_len);
    if (rr < 4 || buf[1] != TFTP_ACK || buf[2] != 0 || buf[3] != 0) {
        fclose(f);
        closesocket(sock);
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }
    uint16_t block = 1;
    long total = 0;
    while (1) {
        buf[0] = 0; buf[1] = TFTP_DATA;
        buf[2] = (block >> 8) & 0xFF;
        buf[3] = block & 0xFF;
        int n = fread(buf + 4, 1, TFTP_BLOCK_SIZE, f);
        sendto(sock, (char*)buf, 4 + n, 0, (struct sockaddr*)&server, sizeof(server));
        rr = recvfrom(sock, (char*)buf, sizeof(buf), 0, (struct sockaddr*)&from, &from_len);
        if (rr < 4 || buf[1] != TFTP_ACK) break;
        uint16_t ack_block = (buf[2] << 8) | buf[3];
        if (ack_block != block) break;
        total += n;
        if (n < TFTP_BLOCK_SIZE) break;
        block++;
    }
    fclose(f);
    closesocket(sock);
#ifdef _WIN32
    WSACleanup();
#endif
    return total;
}

static void save_journal_to_file(void) {
    if (!save_journal || journal_count == 0 || !journal_file) return;
    FILE* jf = fopen(journal_file, "w");
    if (!jf) return;
    int i = 0;
    while (i < journal_count) {
        int first_of_group = i;
        const char* first_line = journal[i];
        const char* state_start = strstr(first_line, "State: ");
        int j = i;
        while (j + 1 < journal_count) {
            const char* next_state_start = strstr(journal[j + 1], "State: ");
            if (!state_start || !next_state_start) break;
            if (strcmp(state_start, next_state_start) != 0) break;
            j++;
        }
        if (j > first_of_group) {
            fprintf(jf, "%s\n", journal[first_of_group]);
            fprintf(jf, "...\n");
            fprintf(jf, "%s\n", journal[j]);
        } else {
            fprintf(jf, "%s\n", journal[i]);
        }
        i = j + 1;
    }
    fclose(jf);
    printf("Журнал сохранён в %s (%d записей)\n", journal_file, journal_count);
}

int main(int argc, char* argv[]) {
    const char* filepath = DEFAULT_FILE;
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("cyclogram_sender v%s\n\n", PROGRAM_VERSION);
            printf("Usage: %s [options] [file]\n\n", argv[0]);
            printf("Options:\n");
            printf("  -h, --help              Show this help\n");
            printf("  -t, --tftp [file]       Send via TFTP (default file: %s)\n", DEFAULT_FILE);
            printf("  -o, --output <path>     Remote path for TFTP (default: /home/cyclogram.ini)\n");
            printf("  -st, --save-timecodes [file]  Save journal (default: log.txt)\n");
            printf("  file                    File to send (default: %s)\n", DEFAULT_FILE);
            return 0;
        } else if (strcmp(argv[i], "-st") == 0 || strcmp(argv[i], "--save-timecodes") == 0) {
            save_journal = 1;
            if ((i + 1) < argc && argv[i + 1][0] != '-') {
                journal_file = argv[++i];
            } else {
                journal_file = "log.txt";
            }
        } else if (strcmp(argv[i], "-t") == 0 || strcmp(argv[i], "--tftp") == 0) {
            use_tftp = 1;
            if ((i + 1) < argc && argv[i + 1][0] != '-') {
                tftp_file = argv[++i];
                filepath = tftp_file;
            } else {
                tftp_file = DEFAULT_FILE;
                filepath = DEFAULT_FILE;
            }
        } else if (strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--output") == 0) {
            if ((i + 1) < argc) {
                tftp_remote_path = argv[++i];
            }
        } else {
            filepath = argv[i];
        }
    }
    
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
    
    char* content = (char*)malloc(file_size + 1);
    if (!content) {
        fprintf(stderr, "Memory allocation failed\n");
        fclose(f);
        return 1;
    }
    fread(content, 1, file_size, f);
    content[file_size] = '\0';
    fclose(f);
    
#ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
    start_ms = GetTickCount64();
    SetConsoleOutputCP(CP_UTF8);
#else
    start_ms = get_mono_ms();
#endif
    
    parse_timecodes(content, file_size);
    
    time_t now = time(NULL);
    if (start_delay_ms >= 0) {
        schedule_time = now + start_delay_ms / 1000;
        if (start_delay_ms % 1000) schedule_time++;
        printf("Запланирован старт через %d мс (в %02d:%02d:%02d UTC)\n",
               start_delay_ms,
               gmtime(&schedule_time)->tm_hour, gmtime(&schedule_time)->tm_min, gmtime(&schedule_time)->tm_sec);
    } else {
        struct tm tm_now;
#ifdef _WIN32
        gmtime_s(&tm_now, &now);
#else
        gmtime_r(&now, &tm_now);
#endif
        if (start_hour != -1) {
            tm_now.tm_hour = start_hour;
            tm_now.tm_min = start_min;
            tm_now.tm_sec = start_sec;
        } else {
            tm_now.tm_sec += 3;
        }
        schedule_time = mktime(&tm_now);
        if (schedule_time <= now) schedule_time = now + 3;
        printf("Запланирован старт на %02d:%02d:%02d UTC (через %lld сек)\n",
               start_hour != -1 ? start_hour : tm_now.tm_hour,
               start_min != -1 ? start_min : tm_now.tm_min,
               start_sec != -1 ? start_sec : tm_now.tm_sec,
               (long long)(schedule_time - now));
    }
    
    add_journal_entry("ОЖИДАНИЕ_ПЕРВОГО_ТАЙМКОДА");
    
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        fprintf(stderr, "socket() failed\n");
        free(content);
        save_journal_to_file();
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
    
    if (use_tftp) {
        const char* tf = tftp_file ? tftp_file : filepath;
        int sent = tftp_send_file(TARGET_IP, tf);
        if (sent >= 0) {
            printf("Sent %s to %s via TFTP (%d bytes)\n", tf, TARGET_IP, sent);
        } else {
            fprintf(stderr, "TFTP send failed, falling back to UDP\n");
            sendto(sock, content, (int)file_size, 0,
                   (struct sockaddr*)&remote_addr, sizeof(remote_addr));
            printf("Sent %s to %s:%d via UDP (%ld bytes)\n", filepath, TARGET_IP, REMOTE_PORT, file_size);
        }
    } else {
        sendto(sock, content, (int)file_size, 0,
               (struct sockaddr*)&remote_addr, sizeof(remote_addr));
        printf("Sent %s to %s:%d (%ld bytes)\n", filepath, TARGET_IP, REMOTE_PORT, file_size);
    }
    
#ifdef _WIN32
    SetConsoleCtrlHandler(ctrl_handler, TRUE);
#else
    signal(SIGINT, ctrl_handler);
    signal(SIGTERM, ctrl_handler);
#endif
    
    const char* last_state = NULL;
    time_t last_console_print = 0;
    long long last_journal_ms = -1;
    while (running) {
        time_t now_t = time(NULL);
        if (now_t < schedule_time) {
            if (now_t != last_console_print) {
                long long remaining = schedule_time - now_t;
                struct tm utc_tm;
#ifdef _WIN32
                gmtime_s(&utc_tm, &now_t);
#else
                gmtime_r(&now_t, &utc_tm);
#endif
                printf("[%04d-%02d-%02d %02d:%02d:%02d UTC] До первого таймкода: %lld сек\n",
                       utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
                       utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, remaining);
                last_console_print = now_t;
            }
            sleep_ms(10);
            continue;
        }
        int32_t elapsed_ms = (int32_t)(now_t - schedule_time) * 1000 + first_offset_ms;
        const char* state = get_state_for_elapsed(elapsed_ms);
        if (!last_state || strcmp(last_state, state) != 0) {
            add_journal_entry(state);
            struct tm utc_tm;
#ifdef _WIN32
            gmtime_s(&utc_tm, &now_t);
#else
            gmtime_r(&now_t, &utc_tm);
#endif
            printf("[%04d-%02d-%02d %02d:%02d:%02d UTC] СМЕНА: %s (elapsed: %d ms)\n",
                   utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
                   utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, state, elapsed_ms);
            last_state = state;
            last_console_print = now_t;
            last_journal_ms = -1;
        } else if (save_journal) {
            long long current_ms = (now_t - schedule_time) * 1000LL;
            if (last_journal_ms == -1 || current_ms > last_journal_ms) {
                long long elapsed_abs = current_ms + first_offset_ms;
                const char* current_state = get_state_for_elapsed((int32_t)elapsed_abs);
                add_journal_entry_ms(current_state, elapsed_abs);
                last_journal_ms = current_ms;
            }
            if (now_t != last_console_print) {
                struct tm utc_tm;
#ifdef _WIN32
                gmtime_s(&utc_tm, &now_t);
#else
                gmtime_r(&now_t, &utc_tm);
#endif
                printf("[%04d-%02d-%02d %02d:%02d:%02d UTC] %s (elapsed: %d ms)\n",
                       utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
                       utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, state, elapsed_ms);
                last_console_print = now_t;
            }
        } else if (now_t != last_console_print) {
            struct tm utc_tm;
#ifdef _WIN32
            gmtime_s(&utc_tm, &now_t);
#else
            gmtime_r(&now_t, &utc_tm);
#endif
            printf("[%04d-%02d-%02d %02d:%02d:%02d UTC] %s (elapsed: %d ms)\n",
                   utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
                   utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, state, elapsed_ms);
            last_console_print = now_t;
        }
        sleep_ms(10);
    }
    
    add_journal_entry("ОСТАНОВЛЕНО");
    save_journal_to_file();
    
    free(content);
    
#ifdef _WIN32
    closesocket(sock);
    WSACleanup();
#else
    close(sock);
#endif
    return 0;
}