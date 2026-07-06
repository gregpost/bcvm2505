/**
 * kasu_proto.h — общие структуры протокола КАСУ
 */
#pragma once
#include <stdint.h>

#define MAGIC_DIAG   0x4B41
#define MAGIC_CMD    0x4B43
#define DIAG_VERSION 3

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

typedef struct {
    uint16_t magic;
    uint16_t version;
    uint32_t casu_tick;
    uint8_t  desired_fuse;
    uint8_t  cmd_seq;
    uint32_t op_seq;
    uint32_t nonce;
} CmdFrame;
#pragma pack(pop)