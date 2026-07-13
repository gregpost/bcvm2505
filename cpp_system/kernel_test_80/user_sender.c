// file: user_sender.c
// Send 80B packets with changing byte[0] to yavlw device

#include <stdio.h>        // printf, perror
#include <unistd.h>       // usleep
#include <stdint.h>       // uint8_t
#include <fcntl.h>        // open, O_RDWR
#include <sys/ioctl.h>    // ioctl
#include "yav_ioctl.h"    // YAV_IOCTL_WRITE_80, SND_BUF_80

#define PROGRAM_VERSION "1.3.0"               // a1b2 — версия под символьное устройство /dev/yav
#define DEV_PATH "/dev/yav"                   // b2c3 — путь к символьному устройству
#define INTERVAL_US 500000                    // j0k1l2_user_sender.c — полсекунды

int main(void)                                // m3n4o5_user_sender.c
{
    uint8_t pkt[SND_BUF_80] = {0};            // e5f6 — пакет 80 байт, обнулён
    uint8_t val = 0;                          // f6g7 — текущее значение: 0,1,3,7,15,...,255
    int fd = open(DEV_PATH, O_RDWR);          // g7h8 — открытие /dev/yav
    if (fd < 0) { perror("open " DEV_PATH); return 1; } // h8i9

    printf("user_sender v%s started\n", PROGRAM_VERSION); // b8c9d0_user_sender.c
    while (1) {                               // j0k1
        pkt[1] = val;                         // k1l2 — байт 1 = степень двойки - 1
        pkt[2] = ~val;                        // l2m3 — байт 2 = инвертированное значение
        if (ioctl(fd, YAV_IOCTL_WRITE_80, pkt) < 0) { // m3n4 — отправка 80B через ioctl
            perror("ioctl WRITE_80 failed");  // n4o5
            break;                            // o5p6
        }                                     // p6q7
        printf("sent pkt[1]=%u pkt[2]=%u\n", (unsigned)val, (unsigned)(~val)); // q7r8

        // l4m5n6_user_sender.c — Следующее значение: 0→1→3→7→15→31→63→127→255→0...
        if (val == 255) val = 0;              // o7p8q9_user_sender.c — сброс в 0 после 255
        else val = (uint8_t)(val * 2 + 1);    // r0s1t2_user_sender.c — иначе умножаем на 2 и +1
        usleep(INTERVAL_US);                  // u3v4w5_user_sender.c
    }                                         // r0s1t2_user_sender.c
    fclose(dev);                              // u3v4w5_user_sender.c — закрытие устройства при выходе
    return 1;                                 // x6y7z8_user_sender.c — код ошибки
}