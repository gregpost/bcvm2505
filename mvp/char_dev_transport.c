// file: char_dev_transport.c
// Реализация транспорта через /dev/yav: ioctl-команды

#include "char_dev_transport.h"
#include "yav_ioctl.h"       // YAV_IOCTL_WRITE_80, YAV_IOCTL_READ_1432, YAV_IOCTL_READ_100, SND_BUF_80, RCV_BUF_1432, RCV_BUF_100
#include <sys/ioctl.h>       // ioctl
#include <fcntl.h>           // open, O_RDWR, O_NONBLOCK
#include <unistd.h>          // close
#include <stdio.h>           // perror, printf, fprintf, stderr
#include <errno.h>           // errno, EAGAIN
#include <string.h>          // strerror

#define CHAR_DEV_PATH "/dev/yav"

static int char_dev_fd = -1; // дескриптор символьного устройства

int char_dev_transport_init(void) {
    char_dev_fd = open(CHAR_DEV_PATH, O_RDWR | O_NONBLOCK);
    if (char_dev_fd < 0) {
        fprintf(stderr, "char_dev: Cannot open %s: %s\n", CHAR_DEV_PATH, strerror(errno));
        return -1;
    }
    printf("char_dev: %s opened (fd=%d)\n", CHAR_DEV_PATH, char_dev_fd);
    return 0;
}

void char_dev_transport_close(void) {
    if (char_dev_fd >= 0) {
        close(char_dev_fd);
        char_dev_fd = -1;
    }
}

int char_dev_send_to_230(const uint8_t* data, size_t len) {
    (void)len; // всегда 80 байт, контролируется ioctl
    if (ioctl(char_dev_fd, YAV_IOCTL_WRITE_80, data) < 0) {
        perror("char_dev: ioctl YAV_IOCTL_WRITE_80 failed");
        return -1;
    }
    return 0;
}

int char_dev_recv_from_230(uint8_t* buf, size_t buf_size) {
    (void)buf_size;
    if (ioctl(char_dev_fd, YAV_IOCTL_READ_1432, buf) < 0) {
        if (errno != EAGAIN) perror("char_dev: ioctl YAV_IOCTL_READ_1432 failed");
        return -1;
    }
    return RCV_BUF_1432; // всегда 1432 байт при успехе
}

int char_dev_recv_from_240(uint8_t* buf, size_t buf_size) {
    (void)buf_size;
    if (ioctl(char_dev_fd, YAV_IOCTL_READ_100, buf) < 0) {
        if (errno == EAGAIN) return -1; // нет данных — не ошибка
        perror("char_dev: ioctl YAV_IOCTL_READ_100 failed");
        return -1;
    }
    return RCV_BUF_100; // всегда 100 байт при успехе
}