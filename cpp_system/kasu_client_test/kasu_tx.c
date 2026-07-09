/**
 * kasu_tx.c — формирование и отправка диагностического кадра
 */
#include "kasu_tx.h"
#include "kasu_proto.h"       // FrameHeader, SegDescriptor, MAGIC_DIAG, DIAG_VERSION
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <string.h>

static int sock = -1;
static struct sockaddr_in addr;

#include <stdio.h>              // perror

void kasu_tx_init(const char *ip, uint16_t port) {
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) { perror("socket"); return; }
    struct sockaddr_in local = {0};
    local.sin_family = AF_INET;
    local.sin_port = htons(123);
    local.sin_addr.s_addr = INADDR_ANY;
    if (bind(sock, (struct sockaddr *)&local, sizeof(local)) < 0) {
        perror("bind port 123");
    }
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_aton(ip, &addr.sin_addr);
}

void kasu_tx_send_diag(uint32_t tick, uint16_t step, uint8_t flags,
                       uint8_t last_cmd_seq, const uint8_t *segs, int segs_len) {
    uint8_t buf[2048];
    FrameHeader *hdr = (FrameHeader *)buf;
    hdr->magic = MAGIC_DIAG;
    hdr->version = DIAG_VERSION;
    hdr->frame_len = sizeof(FrameHeader) + segs_len;
    hdr->bcvm_tick = tick;
    hdr->bcvm_step = step;
    hdr->flags = flags;
    hdr->last_cmd_seq = last_cmd_seq;
    hdr->seg_count = 1;
    hdr->schema_version = 1;
    hdr->reserved[0] = 0;
    hdr->reserved[1] = 0;
    if (segs && segs_len > 0) {
        memcpy(buf + sizeof(FrameHeader), segs, segs_len);
    }
    int sent = sendto(sock, buf, hdr->frame_len, 0, (struct sockaddr *)&addr, sizeof(addr));
    if (sent < 0) { perror("sendto"); }
}