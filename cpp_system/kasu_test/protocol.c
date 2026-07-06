/**
 * protocol.c — разбор диагностического кадра КАСУ
 */
#include "protocol.h"
#include "log.h"             // log_info, log_warn

#define MAGIC_DIAG 0x4B41

void parse_frame(const uint8_t *data, int len) {
    if (len < (int)sizeof(FrameHeader)) {
        return;
    }
    const FrameHeader *hdr = (const FrameHeader *)data;
    if (hdr->magic != MAGIC_DIAG) {
        return;
    }
    if (hdr->version != 3) {
        return;
    }
    log_info("tick=%u step=%u flags=0x%02X cmd_seq=%u segs=%u schema=%u",
             hdr->bcvm_tick, hdr->bcvm_step, hdr->flags,
             hdr->last_cmd_seq, hdr->seg_count, hdr->schema_version);
    const SegDescriptor *seg = (const SegDescriptor *)(data + sizeof(FrameHeader));
    for (int i = 0; i < hdr->seg_count; i++) {
        log_info(" seg[%d]: type=0x%02X id=%u health=%u len=%u",
                 i, seg[i].seg_type, seg[i].seg_id,
                 seg[i].seg_health, seg[i].seg_len);
    }
}