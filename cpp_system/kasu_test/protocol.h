/**
 * protocol.h — структуры протокола КАСУ и парсер кадра
 */
#pragma once
#include <stdint.h>

#pragma pack(push, 1)
typedef struct {
    uint16_t magic;
    uint16_t version;
    uint32_t frame_len;
    uint32_t bcvm_tick;
    uint16_t bcvm_step;
    uint8_t  flags;
    uint8_t  last_cmd_seq;
    uint8_t  seg_count;
    uint8_t  schema_version;
    uint8_t  reserved[2];
} FrameHeader;

typedef struct {
    uint8_t  seg_type;
    uint8_t  seg_id;
    uint8_t  seg_health;
    uint8_t  seg_flags;
    uint16_t seg_offset;
    uint16_t seg_len;
} SegDescriptor;
#pragma pack(pop)

void parse_frame(const uint8_t *data, int len);