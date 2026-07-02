// file: timecode_udp_receiver.c
// Приём ФТ по UDP:4000, запись в /dev/timecodes, id пакета из /dev/yanp_to_yav

#include <arpa/inet.h>      // htons
#include <stdint.h>         // uint32_t
#include <string.h>         // memset
#include <sys/socket.h>     // socket, bind, recvfrom, setsockopt, SOL_SOCKET, SO_RCVBUF
#include <unistd.h>         // close, read, write
#include <stdio.h>          // printf, perror
#include <poll.h>           // pollfd, poll, POLLIN
#include <fcntl.h>          // O_RDWR
#include <signal.h>         // signal, sig_atomic_t, SIGINT, SIGTERM
#include <sys/stat.h>       // mknod
#include <sys/sysmacros.h>  // makedev

#define TIMECODES_UDP_RECEIVER_VERSION "3.0.4"
#define CONTROL_PORT 4000
#define BUFFER_SIZE 65536
#define DEVICE_TIMECODES "/dev/yavtu"

static volatile sig_atomic_t running = 1;

void sig_handler(int sig) { (void)sig; running = 0; }

int main(void)
{
    printf("timecode_receiver v%s\n", TIMECODES_UDP_RECEIVER_VERSION);

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    int tc_fd = open(DEVICE_TIMECODES, O_RDWR);
    if (tc_fd < 0) {
        if (mknod(DEVICE_TIMECODES, S_IFCHR | 0666, makedev(241, 0)) == 0) {
            tc_fd = open(DEVICE_TIMECODES, O_RDWR);
        }
        if (tc_fd < 0) { perror("open yavtu"); return 1; }
    }

    int ctrl_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (ctrl_sock < 0) { perror("socket"); close(tc_fd); return 1; }

    int rcvbuf = 1024 * 1024;
    setsockopt(ctrl_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_in ctrl_addr;
    memset(&ctrl_addr, 0, sizeof(ctrl_addr));
    ctrl_addr.sin_family = AF_INET;
    ctrl_addr.sin_port = htons(CONTROL_PORT);
    ctrl_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(ctrl_sock, (struct sockaddr*)&ctrl_addr, sizeof(ctrl_addr)) < 0) {
        perror("bind 4000"); close(ctrl_sock); close(tc_fd); return 1;
    }

    uint8_t buf[BUFFER_SIZE];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);

    struct pollfd fds[1];
    fds[0].fd = ctrl_sock;
    fds[0].events = POLLIN;

    printf("Ожидание файла таймкодов на порту %d...\n", CONTROL_PORT);

    while (running) {
        int ret = poll(fds, 1, 10);
        if (ret < 0) continue;

        if (fds[0].revents & POLLIN) {
            ssize_t n = recvfrom(ctrl_sock, buf, sizeof(buf), 0,
                                 (struct sockaddr*)&from_addr, &from_len);
            if (n > 0) {
                printf("Принят файл таймкодов (%zd байт)\n", n);
                if (write(tc_fd, buf, n) < 0) perror("write yavtu");
            }
        }
    }

    close(ctrl_sock);
    close(tc_fd);
    return 0;
}