#include "kasu_protocol.h"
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
                          const uint8_t *ynp_data, size_t ynp_len,
                          const uint8_t *yls_data, size_t yls_len,
                          uint32_t bcvm_ip, uint32_t ynp_ip, uint32_t yls_ip)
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

    size_t frame_len = data_start + total_data_len; // без CRC
    if (frame_len + 4 > 2048) return -1; // буфер мал

    // ---- Заполняем заголовок ----
    KASU_FrameHeader *hdr = (KASU_FrameHeader*)buf;
    hdr->magic          = KASU_DIAG_MAGIC;
    hdr->version        = KASU_DIAG_VERSION;
    hdr->frame_len      = (uint32_t)frame_len;
    hdr->bcvm_tick      = bcvm_tick;
    hdr->bcvm_step      = bcvm_step;
    hdr->flags          = flags;
    hdr->last_cmd_seq   = last_cmd_seq;
    hdr->seg_count      = (uint8_t)seg_count;
    hdr->schema_version = schema_version;
    hdr->reserved[0]    = 0;
    hdr->reserved[1]    = 0;

    // ---- Заполняем дескрипторы ----
    KASU_SegDescriptor *desc = (KASU_SegDescriptor*)(buf + header_len);
    int idx = 0;

    if (ynp_len) {
        desc[idx].seg_type   = KASU_SEG_TYPE_YNP;
        desc[idx].seg_id     = (uint8_t)(ynp_ip & 0xFF);
        desc[idx].seg_health = 1;   // считаем, что жив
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
        desc[idx].seg_health = 1;
        desc[idx].seg_flags  = 0;
        desc[idx].seg_offset = (uint16_t)yls_offset;
        desc[idx].seg_len    = (uint16_t)yls_len;
        idx++;
        memcpy(buf + yls_offset, yls_data, yls_len);
    }

    // ---- Вычисляем CRC и добавляем в конец ----
    uint32_t crc = kasu_crc32(buf, frame_len);
    uint8_t *crc_ptr = buf + frame_len;
    crc_ptr[0] = (crc >> 0) & 0xFF;
    crc_ptr[1] = (crc >> 8) & 0xFF;
    crc_ptr[2] = (crc >> 16) & 0xFF;
    crc_ptr[3] = (crc >> 24) & 0xFF;

    *out_len = frame_len + 4;
    return 0;
}

// ===== Обработка командного кадра =====
int kasu_process_cmd_frame(const uint8_t *data, size_t len,
                           uint32_t *last_op_seq,
                           uint8_t *out_cmd_seq,
                           uint8_t *out_desired_fuse)
{
    if (!data || !last_op_seq || !out_cmd_seq || !out_desired_fuse)
        return -1;

    // Проверяем минимальный размер (ядро 18 байт без CRC, но у нас может быть и без CRC)
    if (len < KASU_CMD_FRAME_LEN) return -1;

    // Распаковываем (предполагаем little-endian и packed)
    const KASU_CmdFrame *cmd = (const KASU_CmdFrame*)data;

    // Проверяем magic и version
    if (cmd->magic != KASU_CMD_MAGIC) return -1;
    if (cmd->version != KASU_CMD_VERSION) return -1;

    // Если есть CRC (версия 3 с HMAC), мы бы проверяли отдельно, но в v2 CRC нет.
    // Пока ограничимся только базовой проверкой.

    // Anti-replay: op_seq должен быть больше предыдущего (или равен при повторе, но повтор игнорируем)
    // Если op_seq меньше последнего принятого, то это replay – игнорируем.
    if (*last_op_seq != 0 && cmd->op_seq < *last_op_seq) {
        // replay, игнорируем
        return 0;
    }

    // Если op_seq такой же, как последний, то это повтор – игнорируем (фронт уже был)
    if (*last_op_seq != 0 && cmd->op_seq == *last_op_seq) {
        return 0;
    }

    // Принимаем команду (новый op_seq)
    *last_op_seq = cmd->op_seq;
    *out_cmd_seq = cmd->cmd_seq;
    *out_desired_fuse = cmd->desired_fuse;

    return 1; // успешно принята новая команда
}