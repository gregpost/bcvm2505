// file: timecode_processor.c
// Читает timecodes_udp/timecodes_tftp, парсит ФТ, выдаёт 152B пакеты в yav_to_yals

#include <stdint.h>         // uint8_t, uint32_t, int32_t
#include <string.h>         // memset, strcmp, strncpy, memcpy
#include <unistd.h>         // close, read, write
#include <stdio.h>          // printf, perror, sscanf
#include <poll.h>           // pollfd, poll, POLLIN
#include <fcntl.h>          // O_RDWR
#include <signal.h>         // signal, sig_atomic_t, SIGINT, SIGTERM
#include <sys/stat.h>       // mknod
#include <sys/sysmacros.h>  // makedev

#define PROGRAM_VERSION "1.3.2"
#define DEVICE_TIMECODES_UDP "/dev/timecodes_udp"
#define DEVICE_TIMECODES_TFTP "/dev/timecodes_tftp"
#define DEVICE_YAV_TO_YALS "/dev/yav_to_yals"
#define DEVICE_YANP_TO_YAV "/dev/yanp_to_yav"
#define MAX_TIMECODES 64
#define MAX_NAME 128
#define MAX_LINE 256
#define PAYLOAD_SIZE 152
#define COMMAND_DURATION_PACKETS 50

struct Timecode {
    char name[MAX_NAME];
    int32_t offset_packets;
};

struct TimecodeCommand {
    char name[MAX_NAME];
    uint8_t byte7;
};

static struct TimecodeCommand commands[] = {
    {"TIMECODE_1",  0x00}, {"TIMECODE_2",  0x01}, {"TIMECODE_3",  0x02},
    {"TIMECODE_4",  0x04}, {"TIMECODE_5",  0x08}, {"TIMECODE_6",  0x10},
    {"TIMECODE_7",  0x20}, {"TIMECODE_8",  0x40}, {"TIMECODE_9",  0x00},
    {"TIMECODE_10", 0x01}, {"TIMECODE_11", 0x02}, {"TIMECODE_12", 0x04},
    {"TIMECODE_13", 0x08}, {"TIMECODE_14", 0x10}, {"TIMECODE_15", 0x20},
    {"TIMECODE_16", 0x40}, {"TIMECODE_17", 0x00}, {"TIMECODE_18", 0x01},
    {"TIMECODE_19", 0x02}, {"TIMECODE_20", 0x04}, {"TIMECODE_21", 0x08},
    {"TIMECODE_22", 0x10}, {"TIMECODE_23", 0x20}, {"TIMECODE_24", 0x40},
    {"TIMECODE_25", 0x00}, {"TIMECODE_26", 0x01}, {"TIMECODE_27", 0x02},
    {"TIMECODE_28", 0x04}, {"TIMECODE_29", 0x08}, {"TIMECODE_30", 0x10},
    {"TIMECODE_31", 0x20}, {"TIMECODE_32", 0x40}, {"TIMECODE_33", 0x00}
};
static int cmd_count = sizeof(commands) / sizeof(commands[0]);

static volatile sig_atomic_t running = 1;
void sig_handler(int sig) { (void)sig; running = 0; }

static int32_t time_offset_sec = 0;

static void print_time(uint32_t pkt_id)
{
    int64_t abs_sec = (int64_t)(pkt_id / 100) + time_offset_sec;
    int32_t sec_of_day = (int32_t)((abs_sec % 86400 + 86400) % 86400);
    int h = sec_of_day / 3600;
    int m = (sec_of_day / 60) % 60;
    int s = sec_of_day % 60;
    printf("[%02d:%02d:%02d] ", h, m, s);
}

static uint8_t get_byte7(const char* name)
{
    for (int i = 0; i < cmd_count; i++)
        if (strcmp(commands[i].name, name) == 0) return commands[i].byte7;
    return 0;
}

static int has_cmd(const char* name)
{
    for (int i = 0; i < cmd_count; i++)
        if (strcmp(commands[i].name, name) == 0) return 1;
    return 0;
}

static int parse_timecodes(const char* data, ssize_t len, struct Timecode* tcs, uint32_t pkt_id)
{
    int count = 0;
    const char* p = data;
    const char* end = data + len;
    char line[MAX_LINE];
    while (p < end && count < MAX_TIMECODES) {
        const char* nl = p;
        while (nl < end && *nl != '\n' && *nl != '\r') nl++;
        size_t ll = nl - p;
        if (ll >= MAX_LINE) ll = MAX_LINE - 1;
        if (ll > 0) {
            memcpy(line, p, ll);
            line[ll] = '\0';
            if (strncmp(line, "SET_UTC_TIME", 12) == 0) {
                int h = 0, m = 0, s = 0;
                if (sscanf(line, " SET_UTC_TIME = %d : %d : %d", &h, &m, &s) == 3) {
                    int32_t target_sec = h * 3600 + m * 60 + s;
                    int64_t abs_sec = (int64_t)(pkt_id / 100);
                    time_offset_sec = (int32_t)(target_sec - (abs_sec % 86400));
                    printf("Время установлено: %02d:%02d:%02d по пакету #%u, смещение: %d сек\n",
                           h, m, s, pkt_id, time_offset_sec);
                }
            } else {
                char name[MAX_NAME];
                int32_t offset;
                if (sscanf(line, " %127[^=]= %d", name, &offset) == 2) {
                    size_t nlen = strlen(name);
                    while (nlen > 0 && name[nlen-1] == ' ') name[--nlen] = '\0';
                    size_t nl = strlen(name); if (nl >= MAX_NAME) nl = MAX_NAME - 1;
                    memcpy(tcs[count].name, name, nl); tcs[count].name[nl] = '\0';
                    tcs[count].offset_packets = offset / 10;
                    count++;
                }
            }
        }
        p = nl;
        while (p < end && (*p == '\n' || *p == '\r')) p++;
    }
    return count;
}

static void build_packet(uint8_t* pkt, uint8_t byte7)
{
    memset(pkt, 0, PAYLOAD_SIZE);
    pkt[0] = 1;
    pkt[1] = 8;
    pkt[7] = byte7;
}

static void process_and_send(const char* data, ssize_t len, int yals_fd, uint32_t pkt_id)
{
    struct Timecode tcs[MAX_TIMECODES];
    int tc_count = parse_timecodes(data, len, tcs, pkt_id);
    if (tc_count == 0) return;

    printf("Принято таймкодов: %d\n", tc_count);

    struct {
        const char* name;
        int32_t lifetime;
        uint8_t byte7;
    } active[MAX_TIMECODES];
    int active_count = 0;

    int32_t elapsed = tcs[0].offset_packets;
    int32_t start_offset = 0;
    for (int i = 0; i < tc_count; i++) {
        if (tcs[i].offset_packets == 0) { start_offset = tcs[i].offset_packets; break; }
    }
    int cur_idx = -1;
    int stop = 0;
    int started = 0;
    uint32_t base_pkt_id = pkt_id;

    while (running && !stop) {
        uint32_t cur_pkt_id = base_pkt_id + (uint32_t)(elapsed - tcs[0].offset_packets);
        print_time(cur_pkt_id);

        int found = -1;
        for (int i = 0; i < tc_count; i++) {
            if (elapsed >= tcs[i].offset_packets) {
                if (i + 1 >= tc_count || elapsed < tcs[i + 1].offset_packets)
                    { found = i; break; }
            } else break;
        }

        while (cur_idx < found) {
            cur_idx++;
            uint8_t b7 = get_byte7(tcs[cur_idx].name);
            int hc = has_cmd(tcs[cur_idx].name);
            if (hc) {
                active[active_count].name = tcs[cur_idx].name;
                active[active_count].lifetime = (b7 == 0) ? 0x7FFFFFFF : COMMAND_DURATION_PACKETS;
                active[active_count].byte7 = (b7 == 0) ? 0x00 : b7;
                active_count++;
                printf("Таймкод: %s (%d packets) | байт7: 0x%02X\n",
                       tcs[cur_idx].name, tcs[cur_idx].offset_packets, b7);
            }
            if (tcs[cur_idx].offset_packets == 0) {
                active[active_count].name = "START_BIT7";
                active[active_count].lifetime = 0x7FFFFFFF;
                active[active_count].byte7 = 0x80;
                active_count++;
                printf("СТАРТ\n");
                started = 1;
            }
            if (b7 == 0x00 && hc) stop = 1;
        }

        uint8_t result = 0;
        for (int i = 0; i < active_count; i++) result |= active[i].byte7;
        uint8_t stop_mask = 0;
        for (int i = 0; i < active_count; i++)
            if (active[i].byte7 == 0x00) stop_mask = 0x80;
        result &= ~stop_mask;

        int new_count = 0;
        for (int i = 0; i < active_count; i++) {
            active[i].lifetime--;
            if (active[i].lifetime > 0)
                active[new_count++] = active[i];
        }
        active_count = new_count;

        if (!started && elapsed < 0) {
            printf("Время до первой команды: %d сек. Время до старта: %d сек\n",
                   -elapsed / 10, (-elapsed + start_offset) / 10);
        } else if (!started && elapsed >= 0) {
            printf("Команда %s. Время до старта: %d сек\n",
                   active_count > 0 ? active[active_count-1].name : "—",
                   (-elapsed + start_offset) / 10);
        } else if (started && stop) {
            printf("Ожидание команды\n");
        } else if (started) {
            printf("Команда %s. Время полёта: %d сек\n",
                   active_count > 0 ? active[active_count-1].name : "START_BIT7",
                   elapsed / 10);
        }

        uint8_t pkt[PAYLOAD_SIZE];
        build_packet(pkt, result);
        if (write(yals_fd, pkt, PAYLOAD_SIZE) < 0) perror("write yav_to_yals");

        elapsed++;
    }
}

int main(void)
{
    printf("timecode_processor v%s\n", PROGRAM_VERSION);

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    int udp_fd = open(DEVICE_TIMECODES_UDP, O_RDWR);
    if (udp_fd < 0) {
        if (mknod(DEVICE_TIMECODES_UDP, S_IFCHR | 0666, makedev(241, 0)) == 0) {
            udp_fd = open(DEVICE_TIMECODES_UDP, O_RDWR);
        }
        if (udp_fd < 0) { perror("open timecodes_udp"); return 1; }
    }

    int tftp_fd = open(DEVICE_TIMECODES_TFTP, O_RDWR);
    if (tftp_fd < 0) {
        if (mknod(DEVICE_TIMECODES_TFTP, S_IFCHR | 0666, makedev(241, 1)) == 0) {
            tftp_fd = open(DEVICE_TIMECODES_TFTP, O_RDWR);
        }
        if (tftp_fd < 0) { perror("open timecodes_tftp"); close(udp_fd); return 1; }
    }

    int yals_fd = open(DEVICE_YAV_TO_YALS, O_RDWR);
    if (yals_fd < 0) {
        if (mknod(DEVICE_YAV_TO_YALS, S_IFCHR | 0666, makedev(241, 2)) == 0) {
            yals_fd = open(DEVICE_YAV_TO_YALS, O_RDWR);
        }
        if (yals_fd < 0) { perror("open yav_to_yals"); close(udp_fd); close(tftp_fd); return 1; }
    }

    int yanp_fd = open(DEVICE_YANP_TO_YAV, O_RDWR);
    if (yanp_fd < 0) {
        if (mknod(DEVICE_YANP_TO_YAV, S_IFCHR | 0666, makedev(241, 3)) == 0) {
            yanp_fd = open(DEVICE_YANP_TO_YAV, O_RDWR);
        }
        if (yanp_fd < 0) { perror("open yanp_to_yav"); close(udp_fd); close(tftp_fd); close(yals_fd); return 1; }
    }

    struct pollfd fds[3];
    fds[0].fd = udp_fd;
    fds[0].events = POLLIN;
    fds[1].fd = tftp_fd;
    fds[1].events = POLLIN;
    fds[2].fd = yanp_fd;
    fds[2].events = POLLIN;

    uint8_t buf[65536];
    uint8_t yanp_buf[100];
    uint32_t current_pkt_id = 0;

    while (running) {
        int ret = poll(fds, 3, 10);
        if (ret < 0) continue;

        if (fds[2].revents & POLLIN) {
            ssize_t n = read(yanp_fd, yanp_buf, sizeof(yanp_buf));
            if (n >= 4) {
                current_pkt_id = yanp_buf[0] | (yanp_buf[1] << 8) |
                                 (yanp_buf[2] << 16) | (yanp_buf[3] << 24);
            }
        }

        for (int i = 0; i < 2; i++) {
            if (fds[i].revents & POLLIN) {
                ssize_t n = read(fds[i].fd, buf, sizeof(buf));
                if (n > 0) {
                    printf("Получен ФТ (%zd байт) из %s, пакет 240: %u\n", n,
                           i == 0 ? "UDP" : "TFTP", current_pkt_id);
                    process_and_send((const char*)buf, n, yals_fd, current_pkt_id);
                    if (ftruncate(fds[i].fd, 0) < 0) perror("ftruncate");
                }
            }
        }
    }

    close(yanp_fd);
    close(yals_fd);
    close(tftp_fd);
    close(udp_fd);
    return 0;
}