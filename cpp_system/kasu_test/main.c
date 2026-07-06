/**
 * main.c — точка входа утилиты приёма пакетов КАСУ
 */
#include "protocol.h"         // FrameHeader, SegDescriptor, parse_frame
#include "network.h"          // udp_init, udp_recv

#define KASU_TEST_VERSION "1.0.0"

int main(void) {
    udp_init();
    uint8_t buf[2048];
    while (1) {
        int len = udp_recv(buf, sizeof(buf));
        if (len > 0) {
            parse_frame(buf, len);
        }
    }
    return 0;
}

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

/**
 * network.h — приём UDP-пакетов на порту 15000
 */
#pragma once
#include <stdint.h>

void udp_init(void);
int udp_recv(uint8_t *buf, int max_len);

/**
 * network.c — реализация UDP-сокета
 */
#include "network.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

static int sock = -1;

void udp_init(void) {
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(15000);
    addr.sin_addr.s_addr = INADDR_ANY;
    bind(sock, (struct sockaddr *)&addr, sizeof(addr));
}

int udp_recv(uint8_t *buf, int max_len) {
    return recvfrom(sock, buf, max_len, 0, NULL, NULL);
}

/**
 * log.h — минимальное логирование
 */
#pragma once

void log_info(const char *fmt, ...);
void log_warn(const char *fmt, ...);

/**
 * log.c — вывод в stdout
 */
#include "log.h"
#include <stdio.h>
#include <stdarg.h>

void log_info(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    printf("[INFO] ");
    vprintf(fmt, args);
    printf("\n");
    va_end(args);
}

void log_warn(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    printf("[WARN] ");
    vprintf(fmt, args);
    printf("\n");
    va_end(args);
}