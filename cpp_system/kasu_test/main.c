/**
 * main.c — точка входа утилиты приёма пакетов КАСУ
 */
#include "protocol.h"         // FrameHeader, SegDescriptor, parse_frame
#include "network.h"          // udp_init, udp_recv

#define KASU_TEST_VERSION "1.0.0"

int main(void) {
    udp_init();
    uint8_t buf[2048];
    while (1) {
        int len = udp_recv(buf, sizeof(buf));
        if (len > 0) {
            parse_frame(buf, len);
        }
    }
    return 0;
}