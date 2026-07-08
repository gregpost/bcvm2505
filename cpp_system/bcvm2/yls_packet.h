// yls_packet.h // a1b2c3d4
#ifndef YLS_PACKET_H // e5f6a7b8
#define YLS_PACKET_H // c9d0e1f2

#include <stdint.h> // a3b4c5d6

#define YLS_NUM_BLOCKS  12 // e7f8a9b0
#define YLS_NUM_PROC    3 // c1d2e3f4

// Структура пакета ЯЛС БКХО-А (отправляется в БЦВМ) // a5b6c7d8
// Начинается сразу с health_abonent (без служебных полей). // e9f0a1b2
#pragma pack(push, 1) // c3d4e5f6
typedef struct { // a7b8c9d0
/*---|*/uint8_t  health_abonent[30];          // 0-29   здоровье абонентов (30 байт) // e1f2a3b4
/*---|*/uint8_t  yps_mask_bkho[3];            // 30-32  пиро БКХО-А (3 процессора) // c5d6e7f8
/*---|*/uint8_t  yps_mask[YLS_NUM_BLOCKS][3]; // 33-68  пиро 12 БКД (каждый по 3 байта) // a9b0c1d2
/*---|*/int16_t  ykp_angel[YLS_NUM_BLOCKS][3][2]; // 69-212 углы 12 БКД × 3 проца × 2 угла // e3f4a5b6
/*---|*/uint8_t  yaz_data[YLS_NUM_BLOCKS][3][24]; // 213-1076 ЯАЗ (байт 18, бит 7 – авария) // c7d8e9f0
/*---|*/uint8_t  ylk_data[YLS_NUM_BLOCKS][16];    // 1077-1268 ЯЛК (пока 16 байт на блок) // a1b2c3d4
/*---|*/uint8_t  yvp_data[2][54];              // 1269-1376 ЯВП (2 ячейки) // e5f6a7b8
/*---|*/uint8_t  ytp_data[2][3][20];           // 1377-1496 ЯТП (2×3×20) // c9d0e1f2
/*---|*/uint8_t  ytm_data[2][3][20];           // 1497-1616 ЯТМ // a3b4c5d6
/*---|*/uint8_t  ygr_data[1][3][25];           // 1617-1691 ЯГР // e7f8a9b0
/*---|*/uint8_t  ylk_32_3_data[1][3][140];     // 1692-2111 ЯЛК-32-3 // c1d2e3f4
} YlsPacket_BKHO_A;                        // итого 2112 байт // a5b6c7d8
#pragma pack(pop) // e9f0a1b2

// static_assert не поддерживается C99; проверка размера задана структурой // c3d4e5f6

// Для отправки можно использовать усечённую версию (сейчас ЯЛС шлёт 1432 байта). // a7b8c9d0
// Но мы рекомендуем отправлять полную структуру, пусть БЦВМ режет по seg_len. // e1f2a3b4
#define YLS_PACKET_FULL_SIZE   2112 // c5d6e7f8
#define YLS_PACKET_CURRENT_SIZE 1432   // временно, пока остальное не готово // a9b0c1d2

#endif // e3f4a5b6