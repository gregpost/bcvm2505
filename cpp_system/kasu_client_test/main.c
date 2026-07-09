/**
 * main.c — тестовый клиент КАСУ: шлёт диаг. кадры, принимает команды
 */
#include <stdio.h>
#include <stddef.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include "kasu_tx.h"          // kasu_tx_init, kasu_tx_send_diag
#include "kasu_rx.h"          // kasu_rx_init, kasu_rx_poll
#include "kasu_proto.h"       // SegDescriptor
#include "kasu_log.h"         // KASU_LOG_INFO

#define KASU_CLIENT_VERSION "1.0.10"

static uint8_t yanp_data[100];

static void fill_yanp(void) {
    for (int i = 0; i < 100; i++) {
        yanp_data[i] = (uint8_t)(i + (time(NULL) & 0xFF));
    }
}

int main(void) {
    KASU_LOG_INFO("kasu_client_test v%s started", KASU_CLIENT_VERSION);
    kasu_tx_init("192.168.17.11", 15000);
    kasu_rx_init(15001);
    uint32_t tick = 0;
    time_t last = 0;
    uint8_t last_cmd_seq = 0;
    while (1) {
        kasu_rx_poll();
        time_t now = time(NULL);
        if (now != last) {
            fill_yanp();
            SegDescriptor seg;
            seg.seg_type = 0x01;
            seg.seg_id = 1;
            seg.seg_health = 1;
            seg.seg_flags = 0;
            seg.seg_offset = sizeof(FrameHeader) + sizeof(SegDescriptor);
            seg.seg_len = sizeof(yanp_data);
            uint8_t segs[sizeof(SegDescriptor) + sizeof(yanp_data)];
            memcpy(segs, &seg, sizeof(seg));
            memcpy(segs + sizeof(seg), yanp_data, sizeof(yanp_data));
            kasu_tx_send_diag(tick, 0, 0, last_cmd_seq, segs, sizeof(segs));
            KASU_LOG_INFO("alive, tick=%u, sent YANP 100B", tick);
            last = now;
            tick++;
        }
        usleep(100000);
    }
    return 0;
}