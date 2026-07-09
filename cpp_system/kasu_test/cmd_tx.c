/**
 * cmd_tx.c — формирование и отправка командного кадра
 */
#include "cmd_tx.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <stdlib.h>
#include <time.h>             // time
#include <time.h>

#define MAGIC_CMD 0x4B43

#pragma pack(push, 1)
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

static int sock = -1;
static struct sockaddr_in addr;

void cmd_tx_init(const char *ip, uint16_t port) {
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_aton(ip, &addr.sin_addr);
}

void cmd_tx_send(uint8_t desired_fuse, uint8_t cmd_seq, uint32_t op_seq) {
    CmdFrame cmd;
    cmd.magic = MAGIC_CMD;
    cmd.version = 2;
    cmd.casu_tick = (uint32_t)time(NULL);
    cmd.desired_fuse = desired_fuse;
    cmd.cmd_seq = cmd_seq;
    cmd.op_seq = op_seq;
    cmd.nonce = (uint32_t)rand();
    sendto(sock, &cmd, sizeof(cmd), 0, (struct sockaddr *)&addr, sizeof(addr));
}