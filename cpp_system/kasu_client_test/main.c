/**
 * main.c — тестовый клиент КАСУ: шлёт диаг. кадры, принимает команды
 */
#include <stdio.h>
#include <stddef.h>
#include <unistd.h>
#include <time.h>
#include "kasu_tx.h"          // kasu_tx_init, kasu_tx_send_diag
#include "kasu_rx.h"          // kasu_rx_init, kasu_rx_poll
#include "kasu_log.h"         // KASU_LOG_INFO

#define KASU_CLIENT_VERSION "1.0.2"

int main(void) {
    KASU_LOG_INFO("kasu_client_test v%s started", KASU_CLIENT_VERSION);
    kasu_tx_init("127.0.0.1", 15000);
    kasu_rx_init(15001);
    uint32_t tick = 0;
    time_t last = 0;
    while (1) {
        kasu_tx_send_diag(tick, 0, 0, 0, NULL, 0);
        kasu_rx_poll();
        time_t now = time(NULL);
        if (now != last) {
            KASU_LOG_INFO("alive, tick=%u", tick);
            last = now;
        }
        tick++;
        usleep(100000);
    }
    return 0;
}