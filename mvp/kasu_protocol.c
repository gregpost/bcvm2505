#include "kasu_protocol.h"
#include "hmac_streebog.h"
#include "cmd_key.h"
#include "diag_key.h"
#include <string.h>

// ===== CRC-32 таблица и функция =====
static uint32_t crc32_table[256];
static int crc32_table_initialized = 0;

static void init_crc32_table(void) {
    if (crc32_table_initialized) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t crc = i;
        for (int j = 0; j < 8; j++)
            crc = (crc & 1) ? (0xEDB88320 ^ (crc >> 1)) : (crc >> 1);
        crc32_table[i] = crc;
    }
    crc32_table_initialized = 1;
}

uint32_t kasu_crc32(const void *data, size_t len) {
    init_crc32_table();
    const uint8_t *p = (const uint8_t*)data;
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < len; i++)
        crc = crc32_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFF;
}

// ===== Сборка диагностического кадра =====
int kasu_build_diag_frame(uint8_t *buf, size_t *out_len,
                          uint32_t bcvm_tick, uint16_t bcvm_step, uint8_t flags,
                          uint8_t last_cmd_seq, uint8_t schema_version,
                          const uint8_t *ynp_data, size_t ynp_len, uint8_t ynp_health,
                          const uint8_t *yls_data, size_t yls_len, uint8_t yls_health,
                          uint32_t ynp_ip, uint32_t yls_ip, uint8_t yls_command)
{
    // Проверка аргументов
    if (!buf || !out_len) return -1;
    if (ynp_len && ynp_len != KASU_YNP_SEG_LEN) return -1;
    if (yls_len && yls_len > KASU_BKHO_A_SEG_LEN) return -1;

    // Определяем, сколько сегментов будет
    int seg_count = 0;
    if (ynp_len) seg_count++;
    if (yls_len) seg_count++;

    if (seg_count == 0) { //или отправлять чистую диагностику? 
        return -1;
    }

    // Вычисляем смещения
    size_t header_len = KASU_DIAG_HEADER_LEN;
    size_t map_len = seg_count * KASU_SEG_DESC_LEN;
    size_t data_start = header_len + map_len;

    // Смещение для каждого сегмента
    size_t ynp_offset = 0, yls_offset = 0;
    size_t total_data_len = 0;
    if (ynp_len) {
        ynp_offset = data_start + total_data_len;
        total_data_len += ynp_len;
    }
    if (yls_len) {
        yls_offset = data_start + total_data_len;
        total_data_len += yls_len;
    }

    // core_len — header+map+segments, БЕЗ MAC и БЕЗ CRC (это то, над чем
    // считается подпись). Полная длина на проводе (в т.ч. для hdr->frame_len)
    // — core_len + MAC(32) + CRC(4), см. ниже.
    size_t core_len = data_start + total_data_len;
    if (core_len + KASU_DIAG_MAC_LEN + 4 > 2048) return -1; // буфер мал

    // ---- Заполняем заголовок ----
    KASU_FrameHeader *hdr = (KASU_FrameHeader*)buf;
    hdr->magic          = KASU_DIAG_MAGIC;
    hdr->version        = KASU_DIAG_VERSION;
    hdr->frame_len      = (uint32_t)(core_len + KASU_DIAG_MAC_LEN + 4);
    hdr->bcvm_tick      = bcvm_tick;
    hdr->bcvm_step      = bcvm_step;
    hdr->flags          = flags | KASU_FLAG_DIAG_SIGNED; // кадр всегда подписывается
    hdr->last_cmd_seq   = last_cmd_seq;
    hdr->seg_count      = (uint8_t)seg_count;
    hdr->schema_version = schema_version;
    hdr->command_for_yls = yls_command; // какая команда (NORMAL/TEST1/TEST2) была послана на ЯЛС в этом такте
    hdr->reserved    = 0;

    // ---- Заполняем дескрипторы ----
    KASU_SegDescriptor *desc = (KASU_SegDescriptor*)(buf + header_len);
    int idx = 0;

    if (ynp_len) {
        desc[idx].seg_type   = KASU_SEG_TYPE_YNP;
        desc[idx].seg_id     = (uint8_t)(ynp_ip & 0xFF);
        desc[idx].seg_health = ynp_health;
        desc[idx].seg_flags  = 0;
        desc[idx].seg_offset = (uint16_t)ynp_offset;
        desc[idx].seg_len    = (uint16_t)ynp_len;
        idx++;
        // Копируем данные ЯНП
        memcpy(buf + ynp_offset, ynp_data, ynp_len);
    }

    if (yls_len) {
        desc[idx].seg_type   = KASU_SEG_TYPE_BKHO_A;
        desc[idx].seg_id     = (uint8_t)(yls_ip & 0xFF);
        desc[idx].seg_health = yls_health;
        desc[idx].seg_flags  = 0;
        desc[idx].seg_offset = (uint16_t)yls_offset;
        desc[idx].seg_len    = (uint16_t)yls_len;
        idx++;
        memcpy(buf + yls_offset, yls_data, yls_len);
    }

    // ---- Подпись: MAC-32 сразу после сегментов, над [0, core_len) ----
    uint8_t *mac_ptr = buf + core_len;
    hmac_streebog256(KASU_DIAG_PSK, KASU_DIAG_PSK_LEN, buf, core_len, mac_ptr);

    // ---- CRC-32 над [0, core_len+32) — защищает и core, и сам MAC ----
    size_t crc_off = core_len + KASU_DIAG_MAC_LEN;
    uint32_t crc = kasu_crc32(buf, crc_off);
    uint8_t *crc_ptr = buf + crc_off;
    crc_ptr[0] = (crc >> 0) & 0xFF;
    crc_ptr[1] = (crc >> 8) & 0xFF;
    crc_ptr[2] = (crc >> 16) & 0xFF;
    crc_ptr[3] = (crc >> 24) & 0xFF;

    *out_len = crc_off + 4; // = core_len + 32 + 4, совпадает с hdr->frame_len
    return 0;
}

// ===== Обработка подписанного командного кадра v3 =====
// Порядок проверки — зеркально КАСУ (kasu_mvp/core/cmd_codec.cpp::verifyCmdFrame):
// длина → magic/version → CRC-32 → HMAC-Стрибог → anti-replay.
// Голый v2 (18 байт, без подписи) больше не принимается: КАСУ его не шлёт,
// боевой протокол — только подписанный v3.
int kasu_process_cmd_frame(const uint8_t *data, size_t len,
                           uint32_t *last_op_seq,
                           uint8_t *out_cmd_seq,
                           uint8_t *out_desired_fuse)
{
    KASU_CmdFrameV3 cmd;
    uint8_t mac[KASU_CMD_MAC_LEN];

    if (!data || !last_op_seq || !out_cmd_seq || !out_desired_fuse)
        return -1;

    // 1. Длина: валидный кадр v3 — ровно 54 байта, но принимаем >= 54
    //    (хвостовой мусор датаграммы игнорируем, как и КАСУ)
    if (len < KASU_CMD_V3_FRAME_LEN) return -1;

    // Копируем в локальную структуру: буфер приёма может быть невыровнен
    // (предполагаем little-endian и pack(1) — как во всём протоколе)
    memcpy(&cmd, data, sizeof(cmd));

    // 2. Magic и version (только подписанный v3)
    if (cmd.magic != KASU_CMD_MAGIC) return -1;
    if (cmd.version != KASU_CMD_VERSION_AUTH) return -1;

    // 3. Целостность: CRC-32 над [0..50) против поля crc
    if (kasu_crc32(data, KASU_CMD_V3_CRC_OFF) != cmd.crc) return -1;

    // 4. Подлинность: HMAC-Стрибог-256(CMD_PSK) над ядром [0..18) против поля mac
    // TODO: на боевом изделии заменить memcmp на constant-time сравнение
    // (на стенде утечка по времени сравнения не критична)
    hmac_streebog256(KASU_CMD_PSK, KASU_CMD_PSK_LEN, data, KASU_CMD_V3_CORE_LEN, mac);
    if (memcmp(mac, cmd.mac, KASU_CMD_MAC_LEN) != 0) return -1;

    // 5. Anti-replay: op_seq должен расти. *last_op_seq == 0 — «ещё ничего
    //    не принимали» (первая команда проходит без проверки).
    // Меньший op_seq — устаревший/replay, игнорируем.
    if (*last_op_seq != 0 && cmd.op_seq < *last_op_seq) {
        return 0;
    }
    // Равный op_seq — повтор той же операции, игнорируем (фронт уже был).
    if (*last_op_seq != 0 && cmd.op_seq == *last_op_seq) {
        return 0;
    }

    // Принимаем команду (новый op_seq)
    *last_op_seq = cmd.op_seq;
    *out_cmd_seq = cmd.cmd_seq;
    *out_desired_fuse = cmd.desired_fuse;

    return 1; // успешно принята новая команда
}