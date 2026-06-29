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
#include <sys/mman.h>       // shm_open, shm_unlink, mmap, PROT_READ, PROT_WRITE, MAP_SHARED
#include <sys/stat.h>       // S_IRUSR, S_IWUSR
#include <signal.h>         // signal, sig_atomic_t, SIGINT, SIGTERM

#define PROGRAM_VERSION "2.1.0"
#define CONTROL_PORT 4000
#define BUFFER_SIZE 65536
#define DEVICE_YANP_TO_YAV "/dev/yanp_to_yav"
#define DEVICE_TIMECODES "/dev/timecodes_udp"
#define SHM_UDP_NAME "/udp_received_pkt_id"

static volatile sig_atomic_t running = 1;

void sig_handler(int sig) { (void)sig; running = 0; }

int main(void)
{
    printf("timecode_receiver v%s\n", PROGRAM_VERSION);

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    int yanp_fd = open(DEVICE_YANP_TO_YAV, O_RDWR);
    if (yanp_fd < 0) { perror("open yanp_to_yav"); return 1; }

    int tc_fd = open(DEVICE_TIMECODES, O_RDWR);
    if (tc_fd < 0) { perror("open timecodes_udp"); close(yanp_fd); return 1; }

    int shm_fd = shm_open(SHM_UDP_NAME, O_CREAT | O_RDWR, S_IRUSR | S_IWUSR);
    if (shm_fd < 0) { perror("shm_open udp"); close(yanp_fd); close(tc_fd); return 1; }
    ftruncate(shm_fd, sizeof(uint32_t));
    volatile uint32_t *udp_pkt_id = mmap(NULL, sizeof(uint32_t),
        PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    if (udp_pkt_id == MAP_FAILED) { perror("mmap udp"); close(shm_fd); close(yanp_fd); close(tc_fd); return 1; }
    *udp_pkt_id = 0xFFFFFFFF;

    int ctrl_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (ctrl_sock < 0) { perror("socket"); close(yanp_fd); close(tc_fd); return 1; }

    int rcvbuf = 1024 * 1024;
    setsockopt(ctrl_sock, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));

    struct sockaddr_in ctrl_addr;
    memset(&ctrl_addr, 0, sizeof(ctrl_addr));
    ctrl_addr.sin_family = AF_INET;
    ctrl_addr.sin_port = htons(CONTROL_PORT);
    ctrl_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(ctrl_sock, (struct sockaddr*)&ctrl_addr, sizeof(ctrl_addr)) < 0) {
        perror("bind 4000"); close(ctrl_sock); close(yanp_fd); close(tc_fd); return 1;
    }

    uint8_t buf[BUFFER_SIZE];
    uint8_t yanp_buf[100];
    struct sockaddr_in from_addr;
    socklen_t from_len = sizeof(from_addr);
    int32_t last_pkt_id = -1;

    struct pollfd fds[2];
    fds[0].fd = yanp_fd;
    fds[0].events = POLLIN;
    fds[1].fd = ctrl_sock;
    fds[1].events = POLLIN;

    printf("Ожидание файла таймкодов на порту %d...\n", CONTROL_PORT);

    while (running) {
        int ret = poll(fds, 2, 10);
        if (ret < 0) continue;

        if (fds[0].revents & POLLIN) {
            ssize_t n = read(yanp_fd, yanp_buf, sizeof(yanp_buf));
            if (n >= 4) {
                int32_t id = yanp_buf[0] | (yanp_buf[1] << 8) |
                             (yanp_buf[2] << 16) | (yanp_buf[3] << 24);
                if (id != last_pkt_id) {
                    ssize_t m = recvfrom(ctrl_sock, buf, sizeof(buf), MSG_DONTWAIT,
                                         (struct sockaddr*)&from_addr, &from_len);
                    if (m > 0) {
                        printf("Принят файл таймкодов (%zd байт) на пакете #%d\n", m, id);
                        write(tc_fd, buf, m);
                        *udp_pkt_id = (uint32_t)id;
                    }
                    last_pkt_id = id;
                }
            }
        }
    }

    close(ctrl_sock);
    munmap((void*)udp_pkt_id, sizeof(uint32_t));
    close(shm_fd);
    shm_unlink(SHM_UDP_NAME);
    close(tc_fd);
    close(yanp_fd);
    return 0;
}