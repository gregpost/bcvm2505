// file: user_sender.c
// Send 80B packets with changing byte[0] to yavlw device

#include <stdio.h>        // printf, perror, fopen, fwrite, fflush
#include <unistd.h>       // usleep
#include <stdint.h>       // uint8_t

#define PROGRAM_VERSION "1.0.0"
#define DEVICE_PATH "/dev/yavlw"
#define PACKET_SIZE 80
#define INTERVAL_US 500000  // полсекунды

int main(void)
{
    uint8_t pkt[PACKET_SIZE] = {0}; // пакет 80 байт, обнулён
    uint8_t val = 0;                // текущее значение: 0,1,3,7,15,...,255
    FILE *dev = fopen(DEVICE_PATH, "wb");
    if (!dev) { perror("fopen yavlw"); return 1; }

    printf("user_sender v%s started\n", PROGRAM_VERSION);
    while (1) {
        pkt[0] = val;                          // 1-й байт (индекс 0) = степень двойки - 1
        fwrite(pkt, 1, PACKET_SIZE, dev);      // отправка 80 байт
        fflush(dev);                           // сброс в устройство
        printf("sent pkt[0]=%u\n", (unsigned)val);

        // Следующее значение: (val+1)*2-1 = val*2+1, с обёрткой 0..255
        val = (uint8_t)(val * 2 + 1);          // 0→1, 1→3, 3→7, ... 255→0 (за счёт uint8_t)
        usleep(INTERVAL_US);
    }
    // fclose(dev); // недостижимо, но компилятор требует return
    return 0;
}