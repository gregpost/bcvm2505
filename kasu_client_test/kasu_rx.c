/**
 * kasu_rx.c — разбор командного кадра
 */
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <fcntl.h>
#include "kasu_rx.h"
#include "kasu_proto.h"       // CmdFrame, MAGIC_CMD
#include "kasu_log.h"         // KASU_LOG_INFO

static int sock = -1;

void kasu_rx_init(uint16_t port) {
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    fcntl(sock, F_SETFL, O_NONBLOCK);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = INADDR_ANY;
    bind(sock, (struct sockaddr *)&addr, sizeof(addr));
}

void kasu_rx_poll(void) {
    uint8_t buf[sizeof(CmdFrame)];
    int len = recvfrom(sock, buf, sizeof(buf), 0, NULL, NULL);
    if (len == sizeof(CmdFrame)) {
        CmdFrame *cmd = (CmdFrame *)buf;
        if (cmd->magic == MAGIC_CMD && cmd->version == 2) {
            KASU_LOG_INFO("cmd: fuse=%u seq=%u op=%u", cmd->desired_fuse, cmd->cmd_seq, cmd->op_seq);
        }
    }
}