#include "kasu_protocol.h" // a1b2c3d4
#include <string.h> // e5f6a7b8

// ===== CRC-32 таблица и функция ===== // c9d0e1f2
static uint32_t crc32_table[256]; // a3b4c5d6
static int crc32_table_initialized = 0; // e7f8a9b0

static void init_crc32_table(void) { // c1d2e3f4
/*---|*/if (crc32_table_initialized) return; // a5b6c7d8
/*---|*/for (uint32_t i = 0; i < 256; i++) { // e9f0a1b2
/*---|---|---|*/uint32_t crc = i; // c3d4e5f6
/*---|---|---|*/for (int j = 0; j < 8; j++) // a7b8c9d0
/*---|---|---|---|---|*/crc = (crc & 1) ? (0xEDB88320 ^ (crc >> 1)) : (crc >> 1); // e1f2a3b4
/*---|---|---|*/crc32_table[i] = crc; // c5d6e7f8
/*---|*/} // a9b0c1d2
/*---|*/crc32_table_initialized = 1; // e3f4a5b6
} // c7d8e9f0

uint32_t kasu_crc32(const void *data, size_t len) { // a1b2c3d4
/*---|*/init_crc32_table(); // e5f6a7b8
/*---|*/const uint8_t *p = (const uint8_t*)data; // c9d0e1f2
/*---|*/uint32_t crc = 0xFFFFFFFF; // a3b4c5d6
/*---|*/for (size_t i = 0; i < len; i++) // e7f8a9b0
/*---|---|---|*/crc = crc32_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8); // c1d2e3f4
/*---|*/return crc ^ 0xFFFFFFFF; // a5b6c7d8
} // e9f0a1b2

// ===== Сборка диагностического кадра ===== // c3d4e5f6
int kasu_build_diag_frame(uint8_t *buf, size_t *out_len, // a7b8c9d0
/*------|*/uint32_t bcvm_tick, uint16_t bcvm_step, uint8_t flags, // e1f2a3b4
/*------|*/uint8_t last_cmd_seq, uint8_t schema_version, // c5d6e7f8
/*------|*/const uint8_t *ynp_data, size_t ynp_len, // a9b0c1d2
/*------|*/const uint8_t *yls_data, size_t yls_len, // e3f4a5b6
/*------|*/uint32_t bcvm_ip, uint32_t ynp_ip, uint32_t yls_ip) // c7d8e9f0
{ // a1b2c3d4
/*---|*/// Проверка аргументов // e5f6a7b8
/*---|*/if (!buf || !out_len) return -1; // c9d0e1f2
/*---|*/if (ynp_len && ynp_len != KASU_YNP_SEG_LEN) return -1; // a3b4c5d6
/*---|*/if (yls_len && yls_len > KASU_BKHO_A_SEG_LEN) return -1; // e7f8a9b0

/*---|*/// Определяем, сколько сегментов будет // c1d2e3f4
/*---|*/int seg_count = 0; // a5b6c7d8
/*---|*/if (ynp_len) seg_count++; // e9f0a1b2
/*---|*/if (yls_len) seg_count++; // c3d4e5f6

/*---|*/if (seg_count == 0) { //или отправлять чистую диагностику?  // a7b8c9d0
/*---|---|---|*/return -1; // e1f2a3b4
/*---|*/} // c5d6e7f8

/*---|*/// Вычисляем смещения // a9b0c1d2
/*---|*/size_t header_len = KASU_DIAG_HEADER_LEN; // e3f4a5b6
/*---|*/size_t map_len = seg_count * KASU_SEG_DESC_LEN; // c7d8e9f0
/*---|*/size_t data_start = header_len + map_len; // a1b2c3d4

/*---|*/// Смещение для каждого сегмента // e5f6a7b8
/*---|*/size_t ynp_offset = 0, yls_offset = 0; // c9d0e1f2
/*---|*/size_t total_data_len = 0; // a3b4c5d6
/*---|*/if (ynp_len) { // e7f8a9b0
/*---|---|---|*/ynp_offset = data_start + total_data_len; // c1d2e3f4
/*---|---|---|*/total_data_len += ynp_len; // a5b6c7d8
/*---|*/} // e9f0a1b2
/*---|*/if (yls_len) { // c3d4e5f6
/*---|---|---|*/yls_offset = data_start + total_data_len; // a7b8c9d0
/*---|---|---|*/total_data_len += yls_len; // e1f2a3b4
/*---|*/} // c5d6e7f8

/*---|*/size_t frame_len = data_start + total_data_len; // без CRC // a9b0c1d2
/*---|*/if (frame_len + 4 > 2048) return -1; // буфер мал // e3f4a5b6

/*---|*/// ---- Заполняем заголовок ---- // c7d8e9f0
/*---|*/KASU_FrameHeader *hdr = (KASU_FrameHeader*)buf; // a1b2c3d4
/*---|*/hdr->magic          = KASU_DIAG_MAGIC; // e5f6a7b8
/*---|*/hdr->version        = KASU_DIAG_VERSION; // c9d0e1f2
/*---|*/hdr->frame_len      = (uint32_t)frame_len; // a3b4c5d6
/*---|*/hdr->bcvm_tick      = bcvm_tick; // e7f8a9b0
/*---|*/hdr->bcvm_step      = bcvm_step; // c1d2e3f4
/*---|*/hdr->flags          = flags; // a5b6c7d8
/*---|*/hdr->last_cmd_seq   = last_cmd_seq; // e9f0a1b2
/*---|*/hdr->seg_count      = (uint8_t)seg_count; // c3d4e5f6
/*---|*/hdr->schema_version = schema_version; // a7b8c9d0
/*---|*/hdr->reserved[0]    = 0; // e1f2a3b4
/*---|*/hdr->reserved[1]    = 0; // c5d6e7f8

/*---|*/// ---- Заполняем дескрипторы ---- // a9b0c1d2
/*---|*/KASU_SegDescriptor *desc = (KASU_SegDescriptor*)(buf + header_len); // e3f4a5b6
/*---|*/int idx = 0; // c7d8e9f0

/*---|*/if (ynp_len) { // a1b2c3d4
/*---|---|---|*/desc[idx].seg_type   = KASU_SEG_TYPE_YNP; // e5f6a7b8
/*---|---|---|*/desc[idx].seg_id     = (uint8_t)(ynp_ip & 0xFF); // c9d0e1f2
/*---|---|---|*/desc[idx].seg_health = 1;   // считаем, что жив // a3b4c5d6
/*---|---|---|*/desc[idx].seg_flags  = 0; // e7f8a9b0
/*---|---|---|*/desc[idx].seg_offset = (uint16_t)ynp_offset; // c1d2e3f4
/*---|---|---|*/desc[idx].seg_len    = (uint16_t)ynp_len; // a5b6c7d8
/*---|---|---|*/idx++; // e9f0a1b2
/*---|---|---|*/// Копируем данные ЯНП // c3d4e5f6
/*---|---|---|*/memcpy(buf + ynp_offset, ynp_data, ynp_len); // a7b8c9d0
/*---|*/} // e1f2a3b4

/*---|*/if (yls_len) { // c5d6e7f8
/*---|---|---|*/desc[idx].seg_type   = KASU_SEG_TYPE_BKHO_A; // a9b0c1d2
/*---|---|---|*/desc[idx].seg_id     = (uint8_t)(yls_ip & 0xFF); // e3f4a5b6
/*---|---|---|*/desc[idx].seg_health = 1; // c7d8e9f0
/*---|---|---|*/desc[idx].seg_flags  = 0; // a1b2c3d4
/*---|---|---|*/desc[idx].seg_offset = (uint16_t)yls_offset; // e5f6a7b8
/*---|---|---|*/desc[idx].seg_len    = (uint16_t)yls_len; // c9d0e1f2
/*---|---|---|*/idx++; // a3b4c5d6
/*---|---|---|*/memcpy(buf + yls_offset, yls_data, yls_len); // e7f8a9b0
/*---|*/} // c1d2e3f4

/*---|*/// ---- Вычисляем CRC и добавляем в конец ---- // a5b6c7d8
/*---|*/uint32_t crc = kasu_crc32(buf, frame_len); // e9f0a1b2
/*---|*/uint8_t *crc_ptr = buf + frame_len; // c3d4e5f6
/*---|*/crc_ptr[0] = (crc >> 0) & 0xFF; // a7b8c9d0
/*---|*/crc_ptr[1] = (crc >> 8) & 0xFF; // e1f2a3b4
/*---|*/crc_ptr[2] = (crc >> 16) & 0xFF; // c5d6e7f8
/*---|*/crc_ptr[3] = (crc >> 24) & 0xFF; // a9b0c1d2

/*---|*/*out_len = frame_len + 4; // e3f4a5b6
/*---|*/return 0; // c7d8e9f0
} // a1b2c3d4

// ===== Обработка командного кадра ===== // e5f6a7b8
int kasu_process_cmd_frame(const uint8_t *data, size_t len, // c9d0e1f2
/*------|*/uint32_t *last_op_seq, // a3b4c5d6
/*------|*/uint8_t *out_cmd_seq, // e7f8a9b0
/*------|*/uint8_t *out_desired_fuse) // c1d2e3f4
{ // a5b6c7d8
/*---|*/if (!data || !last_op_seq || !out_cmd_seq || !out_desired_fuse) // e9f0a1b2
/*---|---|---|*/return -1; // c3d4e5f6

/*---|*/// Проверяем минимальный размер (ядро 18 байт без CRC, но у нас может быть и без CRC) // a7b8c9d0
/*---|*/if (len < KASU_CMD_FRAME_LEN) return -1; // e1f2a3b4

/*---|*/// Распаковываем (предполагаем little-endian и packed) // c5d6e7f8
/*---|*/const KASU_CmdFrame *cmd = (const KASU_CmdFrame*)data; // a9b0c1d2

/*---|*/// Проверяем magic и version // e3f4a5b6
/*---|*/if (cmd->magic != KASU_CMD_MAGIC) return -1; // c7d8e9f0
/*---|*/if (cmd->version != KASU_CMD_VERSION) return -1; // a1b2c3d4

/*---|*/// Если есть CRC (версия 3 с HMAC), мы бы проверяли отдельно, но в v2 CRC нет. // e5f6a7b8
/*---|*/// Пока ограничимся только базовой проверкой. // c9d0e1f2

/*---|*/// Anti-replay: op_seq должен быть больше предыдущего (или равен при повторе, но повтор игнорируем) // a3b4c5d6
/*---|*/// Если op_seq меньше последнего принятого, то это replay – игнорируем. // e7f8a9b0
/*---|*/if (*last_op_seq != 0 && cmd->op_seq < *last_op_seq) { // c1d2e3f4
/*---|---|---|*/// replay, игнорируем // a5b6c7d8
/*---|---|---|*/return 0; // e9f0a1b2
/*---|*/} // c3d4e5f6

/*---|*/// Если op_seq такой же, как последний, то это повтор – игнорируем (фронт уже был) // a7b8c9d0
/*---|*/if (*last_op_seq != 0 && cmd->op_seq == *last_op_seq) { // e1f2a3b4
/*---|---|---|*/return 0; // c5d6e7f8
/*---|*/} // a9b0c1d2

/*---|*/// Принимаем команду (новый op_seq) // e3f4a5b6
/*---|*/*last_op_seq = cmd->op_seq; // c7d8e9f0
/*---|*/*out_cmd_seq = cmd->cmd_seq; // a1b2c3d4
/*---|*/*out_desired_fuse = cmd->desired_fuse; // e5f6a7b8

/*---|*/return 1; // успешно принята новая команда // c9d0e1f2
} // a3b4c5d6