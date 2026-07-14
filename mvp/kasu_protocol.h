#ifndef KASU_PROTOCOL_H
#define KASU_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>

// ================ Константы ================
#define KASU_DIAG_MAGIC         0x4B41   // 'KA'
#define KASU_DIAG_VERSION       3        // версия конверта кадра
#define KASU_CMD_MAGIC          0x4B43   // 'KC'
#define KASU_CMD_VERSION        2        // историческая версия командного кадра (без HMAC, борт больше НЕ принимает)
#define KASU_CMD_VERSION_AUTH   3        // подписанный командный кадр (HMAC-Стрибог + CRC) — единственный принимаемый
#define KASU_SCHEMA_VERSION     2        // текущая версия раскладки сегментов

#define KASU_SEG_TYPE_YNP       1        // ЯНП (БИНС)
#define KASU_SEG_TYPE_BKHO_A    16       // ЯЛС БКХО-А

#define KASU_YNP_SEG_LEN        100      // длина пакета ЯНП
#define KASU_BKHO_A_SEG_LEN     2112     //  длина пакета ЯЛС (реально может быть меньше)

#define KASU_CMD_FRAME_LEN      18       // размер старого CmdFrame v2 (историческая справка)
#define KASU_DIAG_HEADER_LEN    20       // размер FrameHeader
#define KASU_SEG_DESC_LEN       8        // размер SegDescriptor

// Подписанный командный кадр v3 (раскладка зафиксирована в КАСУ kasu_mvp/core/protocol.h)
#define KASU_CMD_MAC_LEN        32       // длина имитовставки HMAC-Стрибог-256
#define KASU_CMD_V3_FRAME_LEN   54       // полный размер кадра v3
#define KASU_CMD_V3_CORE_LEN    18       // ядро [0..18) — под HMAC
#define KASU_CMD_V3_CRC_OFF     50       // CRC-32 считается над [0..50)

// Флаги состояния (биты в FrameHeader.flags)
#define KASU_FLAG_FUSE_ARMED    0x01
#define KASU_FLAG_AUTO_ABORT    0x02
#define KASU_FLAG_KP_CONTACT    0x04
#define KASU_FLAG_IRREVERSIBLE  0x08
#define KASU_FLAG_SELFTEST_OK   0x10
#define KASU_FLAG_DIAG_SIGNED   0x20  // кадр подписан (MAC-32 перед CRC), согласовано с КАСУ 11.07.2026

// Подписанный диагностический кадр: MAC-32 (HMAC-Стрибог-256) вставляется
// между сегментами и CRC. Ключ — KASU_DIAG_PSK (diag_key.h), ОТДЕЛЬНЫЙ от
// KASU_CMD_PSK (разделение ключей по направлению канала).
#define KASU_DIAG_MAC_LEN       32

// ================ Структуры ================
#pragma pack(push, 1)

// Заголовок диагностического кадра (20 байт)
typedef struct {
    uint16_t magic;          // 0x4B41
    uint16_t version;        // 3
    uint32_t frame_len;      // ПОЛНАЯ длина кадра целиком, включая CRC (и MAC,
                              // если подписан) — то, сколько байт реально на
                              // проводе. Подтверждено с КАСУ 11.07.2026: так было
                              // уже до подписи (header+map+segments+4 CRC).
    uint32_t bcvm_tick;      // такт борта (10 мс)
    uint16_t bcvm_step;      // номер шага циклограммы
    uint8_t  flags;          // битовые флаги
    uint8_t  last_cmd_seq;   // эхо принятой команды (0 = нет)
    uint8_t  seg_count;      // число дескрипторов
    uint8_t  schema_version; // версия раскладки сегментов (2)
    uint8_t  command_for_yls; // команда отправленная в ялс ддля понимания какой из тестов проводился
    uint8_t  reserved;    // зарезервировано (0)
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

// Старый командный кадр v2 (18 байт, без подписи). Борт его больше НЕ принимает,
// структура оставлена как документация раскладки ядра v3 (первые 18 байт совпадают).
typedef struct {
    uint16_t magic;          // 0x4B43
    uint16_t version;        // 2
    uint32_t casu_tick;      // время КАСУ (для журнала)
    uint8_t  desired_fuse;   // 0=взведён, 1=снят
    uint8_t  cmd_seq;        // номер команды (фронт)
    uint32_t op_seq;         // монотонный номер операции
    uint32_t nonce;          // случайный токен
} KASU_CmdFrame;

// Подписанный командный кадр v3 от КАСУ (54 байта):
// ядро 18 байт → HMAC-Стрибог-256(CMD_PSK, [0..18)) → CRC-32 над [0..50).
typedef struct {
    uint16_t magic;                     // 0x4B43
    uint16_t version;                   // 3 (KASU_CMD_VERSION_AUTH)
    uint32_t casu_tick;                 // время КАСУ (для журнала)
    uint8_t  desired_fuse;              // 0=взведён, 1=снят
    uint8_t  cmd_seq;                   // номер команды (фронт)
    uint32_t op_seq;                    // монотонный номер операции (anti-replay)
    uint32_t nonce;                     // случайный токен
    uint8_t  mac[KASU_CMD_MAC_LEN];     // HMAC-Стрибог-256 над ядром [0..18)
    uint32_t crc;                       // CRC-32 над [0..50)
} KASU_CmdFrameV3;

#pragma pack(pop)

// Контроль раскладки: 54 байта, как у КАСУ. Используем _Static_assert (C11):
// реальные тулчейны проекта — gcc 15 (WSL/кросс ARM) и MSVC, оба его понимают;
// на доисторическом gcc 6 с -std=gnu11 он тоже доступен, так что трюк с
// typedef char[(cond)?1:-1] не нужен.
_Static_assert(sizeof(KASU_CmdFrameV3) == KASU_CMD_V3_FRAME_LEN,
               "KASU_CmdFrameV3 must be 54 bytes");

// ================ Функции ================

/**
 * Вычисляет CRC-32 (Ethernet / IEEE 802.3).
 * Полином 0x04C11DB7, начальное 0xFFFFFFFF, финальный XOR 0xFFFFFFFF.
 */
uint32_t kasu_crc32(const void *data, size_t len);

/**
 * Собирает диагностический кадр v3 в буфер. Кадр ВСЕГДА подписывается
 * (KASU_FLAG_DIAG_SIGNED выставляется автоматически): [header+map+segments]
 * -> MAC-32 (HMAC-Стрибог-256(KASU_DIAG_PSK, [0..core))) -> CRC-32 (над
 * [0..core+32), т.е. защищает и сам MAC). Ключ — diag_key.h, инклюдится
 * напрямую в .c, отдельным параметром не передаётся (по образцу
 * kasu_process_cmd_frame/cmd_key.h).
 *
 * @param buf           выходной буфер (должен быть >= 2048+36 байт)
 * @param out_len       заполняется полной длиной (с CRC)
 * @param bcvm_tick     текущий такт БЦВМ (10 мс)
 * @param bcvm_step     шаг циклограммы
 * @param flags         биты состояния (см. KASU_FLAG_*)
 * @param last_cmd_seq  эхо последней принятой команды (0 если нет)
 * @param schema_version версия раскладки (обычно 2)
 * @param ynp_data      указатель на пакет ЯНП (100 байт), может быть NULL
 * @param ynp_len       длина ЯНП (должна быть 100 или 0)
 * @param ynp_health    здоровье узла ЯНП: 0=не отвечает, 1=жив (см. SegDescriptor.seg_health)
 * @param yls_data      указатель на пакет ЯЛС БКХО-А (до 2112 байт), может быть NULL
 * @param yls_len       длина ЯЛС (реальная)
 * @param yls_health    здоровье узла ЯЛС: 0=не отвечает, 1=жив (см. SegDescriptor.seg_health)
 * @param ynp_ip        IP-адрес ЯНП (для seg_id)
 * @param yls_ip        IP-адрес ЯЛС (для seg_id)
 * @param yls_command   команда (YV_COMMANDS из yls_packet.h), отправленная на ЯЛС
 *                       в этом же такте — чтобы КАСУ знала, что означает эхо-маска
 *                       в ответе ЯЛС (обычный режим / TEST1 / TEST2)
 *
 * @return 0 при успехе, -1 при ошибке (недостаточно буфера, неверные длины).
 */
int kasu_build_diag_frame(uint8_t *buf, size_t *out_len,
                          uint32_t bcvm_tick, uint16_t bcvm_step, uint8_t flags,
                          uint8_t last_cmd_seq, uint8_t schema_version,
                          const uint8_t *ynp_data, size_t ynp_len, uint8_t ynp_health,
                          const uint8_t *yls_data, size_t yls_len, uint8_t yls_health,
                          uint32_t ynp_ip, uint32_t yls_ip, uint8_t yls_command);

/**
 * Обрабатывает принятый подписанный командный кадр v3 от КАСУ (54 байта).
 *
 * Порядок проверки — как у КАСУ (kasu_mvp/core/cmd_codec.cpp):
 *   длина >= 54 → magic 0x4B43 → version 3 → CRC-32 над [0..50) →
 *   HMAC-Стрибог-256(CMD_PSK, [0..18)) → anti-replay по op_seq.
 * Голый v2 (18 байт, без подписи) больше НЕ принимается.
 *
 * @param data      указатель на буфер с данными (валидный кадр — KASU_CMD_V3_FRAME_LEN байт)
 * @param len       реальная длина полученных данных
 * @param last_op_seq указатель на последний принятый op_seq (для anti-replay)
 *                    при вызове передаётся текущее значение, обновляется при успехе
 * @param out_cmd_seq   заполняется cmd_seq из кадра (если валиден)
 * @param out_desired_fuse заполняется desired_fuse (если валиден)
 *
 * @return 1 если кадр валиден и команда принята,
 *         0 если кадр проигнорирован (повтор/устаревший op_seq),
 *        -1 если ошибка валидации (длина, magic, version, CRC, HMAC).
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