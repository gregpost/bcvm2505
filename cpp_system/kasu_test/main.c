/**
 * main.c — точка входа утилиты приёма пакетов КАСУ
 */
#include "protocol.h"         // FrameHeader, SegDescriptor, parse_frame
#include "network.h"          // udp_init, udp_recv
#include "cmd_tx.h"           // cmd_tx_init, cmd_tx_send
#include "log.h"              // log_info
#include <time.h>

#define KASU_TEST_VERSION "1.0.12"

int main(void) {
    log_info("kasu_test v%s started", KASU_TEST_VERSION);
    udp_init();
    cmd_tx_init("192.168.17.246", 15001);
    uint8_t buf[2048];
    time_t last = 0;
    uint8_t cmd_seq = 0;
    uint32_t op_seq = 0;
    uint8_t fuse_state = 0;
    while (1) {
        int len = udp_recv(buf, sizeof(buf));
        if (len > 0) {
            const FrameHeader *hdr = (const FrameHeader *)buf;
            log_info("recv %d bytes: tick=%u step=%u flags=0x%02X cmd_seq=%u",
                     len, hdr->bcvm_tick, hdr->bcvm_step, hdr->flags, hdr->last_cmd_seq);
            parse_frame(buf, len);
        }
        time_t now = time(NULL);
        if (now != last) {
            fuse_state = !fuse_state;
            cmd_tx_send(fuse_state, cmd_seq, op_seq);
            log_info("kasu_test alive, cmd sent seq=%u fuse=%u", cmd_seq, fuse_state);
            cmd_seq++;
            op_seq++;
            last = now;
        }
    }
    return 0;
}