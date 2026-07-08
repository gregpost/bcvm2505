#include "yls_packet.h"
#include <string.h>
#include <stdlib.h>

// Инициализация нулями
void yls_init_packet(YlsPacket_BKHO_A *pkt) {
    memset(pkt, 0, sizeof(YlsPacket_BKHO_A));
}

// Пример заполнения пиромасок (все процессоры маска 0xFF)
void yls_set_all_pyro(YlsPacket_BKHO_A *pkt) {
    for (int i = 0; i < 3; i++) pkt->yps_mask_bkho[i] = 0xFF;
    for (int b = 0; b < YLS_NUM_BLOCKS; b++)
        for (int p = 0; p < 3; p++)
            pkt->yps_mask[b][p] = 0xFF;
}

// Установка здоровья абонентов (1 = OK, 0 = OFF)
void yls_set_health(YlsPacket_BKHO_A *pkt, const uint8_t *health, int len) {
    if (len > 30) len = 30;
    memcpy(pkt->health_abonent, health, len);
}

// Установка аварии ЯАЗ (байт 18, бит 7 = 1)
void yls_set_yaz_fault(YlsPacket_BKHO_A *pkt, int block, int proc, int fault) {
    if (block < 0 || block >= YLS_NUM_BLOCKS) return;
    if (proc < 0 || proc >= 3) return;
    if (fault)
        pkt->yaz_data[block][proc][18] |= 0x80;
    else
        pkt->yaz_data[block][proc][18] &= ~0x80;
}

// Установка углов (значения в десятых долях градуса, *10)
void yls_set_angle(YlsPacket_BKHO_A *pkt, int block, int proc, int axis, int16_t value) {
    if (block < 0 || block >= YLS_NUM_BLOCKS) return;
    if (proc < 0 || proc >= 3) return;
    if (axis < 0 || axis > 1) return;
    pkt->ykp_angel[block][proc][axis] = value;
}