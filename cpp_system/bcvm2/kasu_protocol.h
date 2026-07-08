Вот файл с хэшами строк и комментариями с правильными отступами:

```c
#ifndef KASU_PROTOCOL_H // a1b2c3d4
#define KASU_PROTOCOL_H // e5f6a7b8

#include <stdint.h> // c9d0e1f2
#include <stddef.h> // a3b4c5d6

// ================ Константы ================ // e7f8a9b0
#define KASU_DIAG_MAGIC         0x4B41   // 'KA' // c1d2e3f4
#define KASU_DIAG_VERSION       3        // версия конверта кадра // a5b6c7d8
#define KASU_CMD_MAGIC          0x4B43   // 'KC' // e9f0a1b2
#define KASU_CMD_VERSION        2        // версия командного кадра (без HMAC) // c3d4e5f6
#define KASU_SCHEMA_VERSION     2        // текущая версия раскладки сегментов // a7b8c9d0

#define KASU_SEG_TYPE_YNP       1        // ЯНП (БИНС) // e1f2a3b4
#define KASU_SEG_TYPE_BKHO_A    16       // ЯЛС БКХО-А // c5d6e7f8

#define KASU_YNP_SEG_LEN        100      // длина пакета ЯНП // a9b0c1d2
#define KASU_BKHO_A_SEG_LEN     2112     // полная длина пакета ЯЛС (реально может быть меньше) // e3f4a5b6

#define KASU_CMD_FRAME_LEN      18       // размер CmdFrame (без CRC) // c7d8e9f0
#define KASU_DIAG_HEADER_LEN    20       // размер FrameHeader // a1b2c3d4
#define KASU_SEG_DESC_LEN       8        // размер SegDescriptor // e5f6a7b8

// Флаги состояния (биты в FrameHeader.flags) // c9d0e1f2
#define KASU_FLAG_FUSE_ARMED    0x01 // a3b4c5d6
#define KASU_FLAG_AUTO_ABORT    0x02 // e7f8a9b0
#define KASU_FLAG_KP_CONTACT    0x04 // c1d2e3f4
#define KASU_FLAG_IRREVERSIBLE  0x08 // a5b6c7d8
#define KASU_FLAG_SELFTEST_OK   0x10 // e9f0a1b2

// ================ Структуры ================ // c3d4e5f6
#pragma pack(push, 1) // a7b8c9d0

// Заголовок диагностического кадра (20 байт) // e1f2a3b4
typedef struct { // c5d6e7f8
/*---|*/uint16_t magic;          // 0x4B41 // a9b0c1d2
/*---|*/uint16_t version;        // 3 // e3f4a5b6
/*---|*/uint32_t frame_len;      // полная длина без CRC // c7d8e9f0
/*---|*/uint32_t bcvm_tick;      // такт борта (10 мс) // a1b2c3d4
/*---|*/uint16_t bcvm_step;      // номер шага циклограммы // e5f6a7b8
/*---|*/uint8_t  flags;          // битовые флаги // c9d0e1f2
/*---|*/uint8_t  last_cmd_seq;   // эхо принятой команды (0 = нет) // a3b4c5d6
/*---|*/uint8_t  seg_count;      // число дескрипторов // e7f8a9b0
/*---|*/uint8_t  schema_version; // версия раскладки сегментов (2) // c1d2e3f4
/*---|*/uint8_t  reserved[2];    // зарезервировано (0) // a5b6c7d8
} KASU_FrameHeader; // e9f0a1b2

// Дескриптор сегмента (8 байт) // c3d4e5f6
typedef struct { // a7b8c9d0
/*---|*/uint8_t  seg_type;       // тип абонента (1=ЯНП, 16=БКХО-А) // e1f2a3b4
/*---|*/uint8_t  seg_id;         // идентификатор (мл. октет IP) // c5d6e7f8
/*---|*/uint8_t  seg_health;     // 0=offline, 1=ok, 2=degraded // a9b0c1d2
/*---|*/uint8_t  seg_flags;      // резерв // e3f4a5b6
/*---|*/uint16_t seg_offset;     // смещение от начала кадра // c7d8e9f0
/*---|*/uint16_t seg_len;        // длина сегмента // a1b2c3d4
} KASU_SegDescriptor; // e5f6a7b8

// Командный кадр от КАСУ (18 байт, без CRC) // c9d0e1f2
typedef struct { // a3b4c5d6
/*---|*/uint16_t magic;          // 0x4B43 // e7f8a9b0
/*---|*/uint16_t version;        // 2 // c1d2e3f4
/*---|*/uint32_t casu_tick;      // время КАСУ (для журнала) // a5b6c7d8
/*---|*/uint8_t  desired_fuse;   // 0=взведён, 1=снят // e9f0a1b2
/*---|*/uint8_t  cmd_seq;        // номер команды (фронт) // c3d4e5f6
/*---|*/uint32_t op_seq;         // монотонный номер операции // a7b8c9d0
/*---|*/uint32_t nonce;          // случайный токен // e1f2a3b4
} KASU_CmdFrame; // c5d6e7f8

#pragma pack(pop) // a9b0c1d2

// ================ Функции ================ // e3f4a5b6

/** // c7d8e9f0
 * Вычисляет CRC-32 (Ethernet / IEEE 802.3). // a1b2c3d4
 * Полином 0x04C11DB7, начальное 0xFFFFFFFF, финальный XOR 0xFFFFFFFF. // e5f6a7b8
 */ // c9d0e1f2
uint32_t kasu_crc32(const void *data, size_t len); // a3b4c5d6

/** // e7f8a9b0
 * Собирает диагностический кадр v3 в буфер. // c1d2e3f4
 * // a5b6c7d8
 * @param buf           выходной буфер (должен быть >= 2048+4 байт) // e9f0a1b2
 * @param out_len       заполняется полной длиной (с CRC) // c3d4e5f6
 * @param bcvm_tick     текущий такт БЦВМ (10 мс) // a7b8c9d0
 * @param bcvm_step     шаг циклограммы // e1f2a3b4
 * @param flags         биты состояния (см. KASU_FLAG_*) // c5d6e7f8
 * @param last_cmd_seq  эхо последней принятой команды (0 если нет) // a9b0c1d2
 * @param schema_version версия раскладки (обычно 2) // e3f4a5b6
 * @param ynp_data      указатель на пакет ЯНП (100 байт), может быть NULL // c7d8e9f0
 * @param ynp_len       длина ЯНП (должна быть 100 или 0) // a1b2c3d4
 * @param yls_data      указатель на пакет ЯЛС БКХО-А (до 2112 байт), может быть NULL // e5f6a7b8
 * @param yls_len       длина ЯЛС (реальная) // c9d0e1f2
 * @param bcvm_ip       IP-адрес БЦВМ (для seg_id) // a3b4c5d6
 * @param ynp_ip        IP-адрес ЯНП (для seg_id) // e7f8a9b0
 * @param yls_ip        IP-адрес ЯЛС (для seg_id) // c1d2e3f4
 * // a5b6c7d8
 * @return 0 при успехе, -1 при ошибке (недостаточно буфера, неверные длины). // e9f0a1b2
 */ // c3d4e5f6
int kasu_build_diag_frame(uint8_t *buf, size_t *out_len, // a7b8c9d0
/*------|*/uint32_t bcvm_tick, uint16_t bcvm_step, uint8_t flags, // e1f2a3b4
/*------|*/uint8_t last_cmd_seq, uint8_t schema_version, // c5d6e7f8
/*------|*/const uint8_t *ynp_data, size_t ynp_len, // a9b0c1d2
/*------|*/const uint8_t *yls_data, size_t yls_len, // e3f4a5b6
/*------|*/uint32_t bcvm_ip, uint32_t ynp_ip, uint32_t yls_ip); // c7d8e9f0

/** // a1b2c3d4
 * Обрабатывает принятый командный кадр от КАСУ. // e5f6a7b8
 * // c9d0e1f2
 * @param data      указатель на буфер с данными (должен содержать как минимум KASU_CMD_FRAME_LEN байт) // a3b4c5d6
 * @param len       реальная длина полученных данных // e7f8a9b0
 * @param last_op_seq указатель на последний принятый op_seq (для anti-replay) // c1d2e3f4
 *                    при вызове передаётся текущее значение, обновляется при успехе // a5b6c7d8
 * @param out_cmd_seq   заполняется cmd_seq из кадра (если валиден) // e9f0a1b2
 * @param out_desired_fuse заполняется desired_fuse (если валиден) // c3d4e5f6
 * // a7b8c9d0
 * @return 1 если кадр валиден и команда принята, 0 если кадр проигнорирован, -1 если ошибка (CRC, magic, replay). // e1f2a3b4
 */ // c5d6e7f8
int kasu_process_cmd_frame(const uint8_t *data, size_t len, // a9b0c1d2
/*------|*/uint32_t *last_op_seq, // e3f4a5b6
/*------|*/uint8_t *out_cmd_seq, // c7d8e9f0
/*------|*/uint8_t *out_desired_fuse); // a1b2c3d4

/** // e5f6a7b8
 * Вспомогательная функция для установки флага AUTO_ABORT (если нужно). // c9d0e1f2
 * Просто OR с flags. // a3b4c5d6
 */ // e7f8a9b0
static inline uint8_t kasu_set_flag(uint8_t flags, uint8_t bit) { // c1d2e3f4
/*---|*/return flags | bit; // a5b6c7d8
} // e9f0a1b2

#endif // KASU_PROTOCOL_H // c3d4e5f6
```