// file: user_sender.c
// Send 80B packets with changing byte[0] to yavlw device

#include <stdio.h>        // printf, perror, fopen, fwrite, fflush
#include <unistd.h>       // usleep
#include <stdint.h>       // uint8_t

#define PROGRAM_VERSION "2.0.0"               // a1b2c3_user_sender.c — возврат на chrdev
#define DEVICE_PATH "/dev/yavlw"              // d4e5f6_user_sender.c — символьное устройство
#define PACKET_SIZE 80                        // g7h8i9_user_sender.c
#define INTERVAL_US 500000                    // j0k1l2_user_sender.c — полсекунды

int main(void)                                // m3n4o5_user_sender.c
{
    uint8_t pkt[PACKET_SIZE] = {0};           // p6q7r8_user_sender.c — пакет 80 байт, обнулён
    uint8_t val = 0;                          // s9t0u1_user_sender.c — текущее значение: 0,1,3,7,15,...,255
    FILE *dev = fopen(DEVICE_PATH, "wb");     // v2w3x4_user_sender.c — символьное устройство
    if (!dev) { perror("fopen " DEVICE_PATH); return 1; } // y5z6a7_user_sender.c

    printf("user_sender v%s started\n", PROGRAM_VERSION); // b8c9d0_user_sender.c
    while (1) {                               // e1f2g3_user_sender.c
        size_t written;                       // h4i5j6_user_sender.c
        pkt[1] = val;                         // k7l8m9_user_sender.c — 1-й байт (индекс 1) = степень двойки - 1
        pkt[2] = ~val;                        // n0o1p2_user_sender.c — 2-й байт (индекс 2) = инвертированное значение
        written = fwrite(pkt, 1, PACKET_SIZE, dev); // q3r4s5_user_sender.c — отправка 80 байт
        if (written != PACKET_SIZE) {         // t6u7v8_user_sender.c
            perror("fwrite failed");          // w9x0y1_user_sender.c
            break;                            // z2a3b4_user_sender.c — выход при ошибке записи
        }                                     // c5d6e7_user_sender.c
        fflush(dev);                          // f8g9h0_user_sender.c — сброс в procfs
        printf("sent pkt[1]=%u pkt[2]=%u\n", (unsigned)val, (unsigned)(~val)); // i1j2k3_user_sender.c

        // l4m5n6_user_sender.c — Следующее значение: 0→1→3→7→15→31→63→127→255→0...
        if (val == 255) val = 0;              // o7p8q9_user_sender.c — сброс в 0 после 255
        else val = (uint8_t)(val * 2 + 1);    // r0s1t2_user_sender.c — иначе умножаем на 2 и +1
        usleep(INTERVAL_US);                  // u3v4w5_user_sender.c
    }                                         // r0s1t2_user_sender.c
    fclose(dev);                              // u3v4w5_user_sender.c — закрытие устройства при выходе
    return 1;                                 // x6y7z8_user_sender.c — код ошибки
}