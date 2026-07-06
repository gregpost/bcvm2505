/**
 * main.c — точка входа утилиты приёма пакетов КАСУ
 */
#include "protocol.h"         // FrameHeader, SegDescriptor, parse_frame
#include "network.h"          // udp_init, udp_recv
#include "log.h"              // log_info
#include <time.h>

#define KASU_TEST_VERSION "1.0.2"

int main(void) {
    log_info("kasu_test v%s started", KASU_TEST_VERSION);
    udp_init();
    uint8_t buf[2048];
    time_t last = 0;
    while (1) {
        int len = udp_recv(buf, sizeof(buf));
        if (len > 0) {
            parse_frame(buf, len);
        }
        time_t now = time(NULL);
        if (now != last) {
            log_info("kasu_test alive, waiting for packets...");
            last = now;
        }
    }
    return 0;
}