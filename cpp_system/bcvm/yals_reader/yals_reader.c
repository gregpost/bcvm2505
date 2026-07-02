// file: yals_reader.c
// Читает yals_to_yav и выводит номер пакета

#include <stdint.h>         // uint8_t, uint32_t
#include <string.h>         // memset
#include <unistd.h>         // close, read
#include <stdio.h>          // printf, perror
#include <poll.h>           // pollfd, poll, POLLIN
#include <fcntl.h>          // O_RDWR
#include <arpa/inet.h>      // ntohl
#include <signal.h>         // signal, sig_atomic_t, SIGINT, SIGTERM
#include <sys/stat.h>       // mknod
#include <sys/sysmacros.h>  // makedev

#define YALS_READER_VERSION "1.1.1"
#define DEVICE_YALS_TO_YAV "/dev/yavlr"
#define EXPECTED_SIZE 1432

static volatile sig_atomic_t running = 1;
void sig_handler(int sig) { (void)sig; running = 0; }

int main(void)
{
    printf("yals_reader v%s\n", YALS_READER_VERSION);

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    int fd = open(DEVICE_YALS_TO_YAV, O_RDWR);
    if (fd < 0) {
        if (mknod(DEVICE_YALS_TO_YAV, S_IFCHR | 0666, makedev(242, 0)) == 0) {
            fd = open(DEVICE_YALS_TO_YAV, O_RDWR);
        }
        if (fd < 0) { perror("open yals_to_yav"); return 1; }
    }

    struct pollfd fds[1];
    fds[0].fd = fd;
    fds[0].events = POLLIN;

    uint8_t buf[8192];
    uint32_t pkt_count = 0;

    while (running) {
        int ret = poll(fds, 1, 10);
        if (ret < 0) continue;

        if (fds[0].revents & POLLIN) {
            ssize_t n = read(fd, buf, sizeof(buf));
            if (n == EXPECTED_SIZE) {
                uint32_t id = ntohl(*(uint32_t*)(buf + 2));
                pkt_count++;
                printf("Пакет #%u (counter=%u)\n", pkt_count, id);
            } else {
                printf("Ошибка: ожидался пакет %d байт, получено %zd байт\n", EXPECTED_SIZE, n);
            }
        }
    }

    close(fd);
    return 0;
}