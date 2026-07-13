// chardev_writer.c — Сохранение данных в символьное устройство с автосозданием
#include "chardev_writer.h"              // chardev_writer_save | u1v2w3x4

#include <stdio.h>                       // FILE, fopen, fwrite, fclose | y5z6a7b8
#include <fcntl.h>                       // open, O_WRONLY | a1b2c3d4
#include <unistd.h>                      // write, close, access, F_OK | e5f6g7h8
#include <sys/stat.h>                    // mknod, S_IFCHR | i9j0k1l2

// Старший и младший номера устройства для mknod | m3n4o5p6
#define CHARDEV_MAJOR 240                // Старший номер символьного устройства | q7r8s9t0
#define CHARDEV_MINOR 0                  // Младший номер символьного устройства | u1v2w3x4
s
int32_t chardev_writer_save(const char *dev_path, const uint8_t *data, uint32_t data_len) {
    // Проверка существования устройства | x5y6z7a8
    if (access(dev_path, F_OK) != 0) {
        // Создание символьного устройства, если оно не существует | b9c0d1e2
        if (mknod(dev_path, S_IFCHR | 0666, makedev(CHARDEV_MAJOR, CHARDEV_MINOR)) != 0) {
            return -1;                   // Ошибка создания устройства | f3g4h5i6
        }
    }

    int32_t fd = open(dev_path, O_WRONLY); // Открыть устройство только на запись | j7k8l9m0
    if (fd < 0) {
        return -1;                       // Ошибка открытия устройства | n1o2p3q4
    }

    ssize_t written = write(fd, data, data_len); // Запись данных в устройство | r5s6t7u8
    close(fd);                           // Закрыть устройство | v9w0x1y2

    if (written != (ssize_t)data_len) {
        return -1;                       // Записано не всё — ошибка | z3a4b5c6
    }

    return 0;                            // Успешная запись | d7e8f9g0
}