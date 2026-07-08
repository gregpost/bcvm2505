// yls_packet.h
#ifndef YLS_PACKET_H
#define YLS_PACKET_H

#include <stdint.h>

#define YLS_NUM_BLOCKS  12
#define YLS_NUM_PROC    3

// Структура пакета ЯЛС БКХО-А (отправляется в БЦВМ)
// Начинается сразу с health_abonent (без служебных полей).
#pragma pack(push, 1)
typedef struct {
    uint8_t  health_abonent[30];          // 0-29   здоровье абонентов (30 байт)
    uint8_t  yps_mask_bkho[3];            // 30-32  пиро БКХО-А (3 процессора)
    uint8_t  yps_mask[YLS_NUM_BLOCKS][3]; // 33-68  пиро 12 БКД (каждый по 3 байта)
    int16_t  ykp_angel[YLS_NUM_BLOCKS][3][2]; // 69-212 углы 12 БКД × 3 проца × 2 угла
    uint8_t  yaz_data[YLS_NUM_BLOCKS][3][24]; // 213-1076 ЯАЗ (байт 18, бит 7 – авария)
    uint8_t  ylk_data[YLS_NUM_BLOCKS][16];    // 1077-1268 ЯЛК (пока 16 байт на блок)
    uint8_t  yvp_data[2][54];              // 1269-1376 ЯВП (2 ячейки)
    uint8_t  ytp_data[2][3][20];           // 1377-1496 ЯТП (2×3×20)
    uint8_t  ytm_data[2][3][20];           // 1497-1616 ЯТМ
    uint8_t  ygr_data[1][3][25];           // 1617-1691 ЯГР
    uint8_t  ylk_32_3_data[1][3][140];     // 1692-2111 ЯЛК-32-3
} YlsPacket_BKHO_A;                        // итого 2112 байт
#pragma pack(pop)

static_assert(sizeof(YlsPacket_BKHO_A) == 2112, "YlsPacket_BKHO_A size mismatch");

// Для отправки можно использовать усечённую версию (сейчас ЯЛС шлёт 1432 байта).
// Но мы рекомендуем отправлять полную структуру, пусть БЦВМ режет по seg_len.
#define YLS_PACKET_FULL_SIZE   2112
#define YLS_PACKET_CURRENT_SIZE 1432   // временно, пока остальное не готово

#endif