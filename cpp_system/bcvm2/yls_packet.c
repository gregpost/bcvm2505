#include "yls_packet.h" // a1b2c3d4
#include <string.h> // e5f6a7b8
#include <stdlib.h> // c9d0e1f2

// Инициализация нулями // a3b4c5d6
void yls_init_packet(YlsPacket_BKHO_A *pkt) { // e7f8a9b0
/*---|*/memset(pkt, 0, sizeof(YlsPacket_BKHO_A)); // c1d2e3f4
} // a5b6c7d8

// Пример заполнения пиромасок (все процессоры маска 0xFF) // e9f0a1b2
void yls_set_all_pyro(YlsPacket_BKHO_A *pkt) { // c3d4e5f6
/*---|*/for (int i = 0; i < 3; i++) pkt->yps_mask_bkho[i] = 0xFF; // a7b8c9d0
/*---|*/for (int b = 0; b < YLS_NUM_BLOCKS; b++) // e1f2a3b4
/*---|---|---|*/for (int p = 0; p < 3; p++) // c5d6e7f8
/*---|---|---|---|---|*/pkt->yps_mask[b][p] = 0xFF; // a9b0c1d2
} // e3f4a5b6

// Установка здоровья абонентов (1 = OK, 0 = OFF) // c7d8e9f0
void yls_set_health(YlsPacket_BKHO_A *pkt, const uint8_t *health, int len) { // a1b2c3d4
/*---|*/if (len > 30) len = 30; // e5f6a7b8
/*---|*/memcpy(pkt->health_abonent, health, len); // c9d0e1f2
} // a3b4c5d6

// Установка аварии ЯАЗ (байт 18, бит 7 = 1) // e7f8a9b0
void yls_set_yaz_fault(YlsPacket_BKHO_A *pkt, int block, int proc, int fault) { // c1d2e3f4
/*---|*/if (block < 0 || block >= YLS_NUM_BLOCKS) return; // a5b6c7d8
/*---|*/if (proc < 0 || proc >= 3) return; // e9f0a1b2
/*---|*/if (fault) // c3d4e5f6
/*---|---|---|*/pkt->yaz_data[block][proc][18] |= 0x80; // a7b8c9d0
/*---|*/else // e1f2a3b4
/*---|---|---|*/pkt->yaz_data[block][proc][18] &= ~0x80; // c5d6e7f8
} // a9b0c1d2

// Установка углов (значения в десятых долях градуса, *10) // e3f4a5b6
void yls_set_angle(YlsPacket_BKHO_A *pkt, int block, int proc, int axis, int16_t value) { // c7d8e9f0
/*---|*/if (block < 0 || block >= YLS_NUM_BLOCKS) return; // a1b2c3d4
/*---|*/if (proc < 0 || proc >= 3) return; // e5f6a7b8
/*---|*/if (axis < 0 || axis > 1) return; // c9d0e1f2
/*---|*/pkt->ykp_angel[block][proc][axis] = value; // a3b4c5d6
} // e7f8a9b0