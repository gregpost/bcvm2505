#ifndef KASU_PROTOCOL_H
#define KASU_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>

// ================ Константы ================
#define KASU_DIAG_MAGIC         0x4B41   // 'KA'
#define KASU_DIAG_VERSION       3        // версия конверта кадра
#define KASU_CMD_MAGIC          0x4B43   // 'KC'
#define KASU_CMD_VERSION        2        // версия командного кадра (без HMAC)
#define KASU_SCHEMA_VERSION     2        // текущая версия раскладки сегментов

#define KASU_SEG_TYPE_YNP       1        // ЯНП (БИНС)
#define KASU_SEG_TYPE_BKHO_A    16       // ЯЛС БКХО-А

#define KASU_YNP_SEG_LEN        100      // длина пакета ЯНП
#define KASU_BKHO_A_SEG_LEN     2112     // полная длина пакета ЯЛС (реально может быть меньше)

#define KASU_CMD_FRAME_LEN      18       // размер CmdFrame (без CRC)
#define KASU_DIAG_HEADER_LEN    20       // размер FrameHeader
#define KASU_SEG_DESC_LEN       8        // размер SegDescriptor

// Флаги состояния (биты в FrameHeader.flags)
#define KASU_FLAG_FUSE_ARMED    0x01
#define KASU_FLAG_AUTO_ABORT    0x02
#define KASU_FLAG_KP_CONTACT    0x04
#define KASU_FLAG_IRREVERSIBLE  0x08
#define KASU_FLAG_SELFTEST_OK   0x10

// ================ Структуры ================
#pragma pack(push, 1)

// Заголовок диагностического кадра (20 байт)
typedef struct {
    uint16_t magic;          // 0x4B41
    uint16_t version;        // 3
    uint32_t frame_len;      // полная длина без CRC
    uint32_t bcvm_tick;      // такт борта (10 мс)
    uint16_t bcvm_step;      // номер шага циклограммы
    uint8_t  flags;          // битовые флаги
    uint8_t  last_cmd_seq;   // эхо принятой команды (0 = нет)
    uint8_t  seg_count;      // число дескрипторов
    uint8_t  schema_version; // версия раскладки сегментов (2)
    uint8_t  reserved[2];    // зарезервировано (0)
} KASU_FrameHeader;

// Дескриптор сегмента (8 байт)
typedef struct {
    uint8_t  seg_type;       // тип абонента (1=ЯНП, 16=БКХО-А)
    uint8_t  seg_id;         // идентификатор (мл. октет IP)
    uint8_t  seg_health;     // 0=offline, 1=ok, 2=degraded
    uint8_t  seg_flags;      // резерв
    uint16_t seg_offset;     // смещение от начала кадра
    uint16_t seg_len;        // длина сегмента
} KASU_SegDescriptor;

// Командный кадр от КАСУ (18 байт, без CRC)
typedef struct {
    uint16_t magic;          // 0x4B43
    uint16_t version;        // 2
    uint32_t casu_tick;      // время КАСУ (для журнала)
    uint8_t  desired_fuse;   // 0=взведён, 1=снят
    uint8_t  cmd_seq;        // номер команды (фронт)
    uint32_t op_seq;         // монотонный номер операции
    uint32_t nonce;          // случайный токен
} KASU_CmdFrame;

#pragma pack(pop)

// ================ Функции ================

/**
 * Вычисляет CRC-32 (Ethernet / IEEE 802.3).
 * Полином 0x04C11DB7, начальное 0xFFFFFFFF, финальный XOR 0xFFFFFFFF.
 */
uint32_t kasu_crc32(const void *data, size_t len);

/**
 * Собирает диагностический кадр v3 в буфер.
 *
 * @param buf           выходной буфер (должен быть >= 2048+4 байт)
 * @param out_len       заполняется полной длиной (с CRC)
 * @param bcvm_tick     текущий такт БЦВМ (10 мс)
 * @param bcvm_step     шаг циклограммы
 * @param flags         биты состояния (см. KASU_FLAG_*)
 * @param last_cmd_seq  эхо последней принятой команды (0 если нет)
 * @param schema_version версия раскладки (обычно 2)
 * @param ynp_data      указатель на пакет ЯНП (100 байт), может быть NULL
 * @param ynp_len       длина ЯНП (должна быть 100 или 0)
 * @param yls_data      указатель на пакет ЯЛС БКХО-А (до 2112 байт), может быть NULL
 * @param yls_len       длина ЯЛС (реальная)
 * @param bcvm_ip       IP-адрес БЦВМ (для seg_id)
 * @param ynp_ip        IP-адрес ЯНП (для seg_id)
 * @param yls_ip        IP-адрес ЯЛС (для seg_id)
 *
 * @return 0 при успехе, -1 при ошибке (недостаточно буфера, неверные длины).
 */
int kasu_build_diag_frame(uint8_t *buf, size_t *out_len,
                          uint32_t bcvm_tick, uint16_t bcvm_step, uint8_t flags,
                          uint8_t last_cmd_seq, uint8_t schema_version,
                          const uint8_t *ynp_data, size_t ynp_len,
                          const uint8_t *yls_data, size_t yls_len,
                          uint32_t bcvm_ip, uint32_t ynp_ip, uint32_t yls_ip);

/**
 * Обрабатывает принятый командный кадр от КАСУ.
 *
 * @param data      указатель на буфер с данными (должен содержать как минимум KASU_CMD_FRAME_LEN байт)
 * @param len       реальная длина полученных данных
 * @param last_op_seq указатель на последний принятый op_seq (для anti-replay)
 *                    при вызове передаётся текущее значение, обновляется при успехе
 * @param out_cmd_seq   заполняется cmd_seq из кадра (если валиден)
 * @param out_desired_fuse заполняется desired_fuse (если валиден)
 *
 * @return 1 если кадр валиден и команда принята, 0 если кадр проигнорирован, -1 если ошибка (CRC, magic, replay).
 */
int kasu_process_cmd_frame(const uint8_t *data, size_t len,
                           uint32_t *last_op_seq,
                           uint8_t *out_cmd_seq,
                           uint8_t *out_desired_fuse);

/**
 * Вспомогательная функция для установки флага AUTO_ABORT (если нужно).
 * Просто OR с flags.
 */
static inline uint8_t kasu_set_flag(uint8_t flags, uint8_t bit) {
    return flags | bit;
}

#endif // KASU_PROTOCOL_H