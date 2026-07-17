// file: kasu_handler.c
// Обработка КАСУ: приём команд, диагностика, обновление флагов

#include <stdio.h>         // printf, fprintf
#include <stdint.h>        // uint8_t, uint32_t
#include <string.h>        // strstr
#include <unistd.h>        // close
#include <sys/socket.h>    // sendto, recvfrom, struct sockaddr_in
#include <poll.h>          // pollfd, poll, POLLIN
#include <netinet/in.h>    // struct sockaddr_in (полное определение)
#include <arpa/inet.h>     // inet_ntop
#include "config.h"        // kasu_cmd_sock, flags, bcvm_tick, bcvm_step, last_cmd_seq_echo, ...
#include "kasu_protocol.h" // KASU_FLAG_*, kasu_process_cmd_frame, kasu_build_diag_frame, KASU_SCHEMA_VERSION
#include "kasu_handler.h"  // собственные декларации
#include "log_utils.h"     // log_event
#include "yls_packet.h"    // YlsRequestPacket (для last_command)

// <DEL> extern-декларации удалены — уже есть в config.h </DEL>

void kasu_process_incoming(void) {
#ifdef STRAIGHT_DIAG
    if (kasu_cmd_sock < 0) return;
    struct pollfd pfd_cmd;
    pfd_cmd.fd = kasu_cmd_sock;
    pfd_cmd.events = POLLIN;
    int ret_cmd = poll(&pfd_cmd, 1, 0);
    if (ret_cmd > 0 && (pfd_cmd.revents & POLLIN)) {
        uint8_t cmd_buf[64];
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        ssize_t n = recvfrom(kasu_cmd_sock, cmd_buf, sizeof(cmd_buf), 0,
                             (struct sockaddr*)&from, &from_len);
        if (n > 0) {
            uint8_t cmd_seq, desired_fuse;
            int res = kasu_process_cmd_frame(cmd_buf, n, &last_op_seq,
                                             &cmd_seq, &desired_fuse);
            if (res == 1) {
                if (desired_fuse == 0) {
                    flags |= KASU_FLAG_FUSE_ARMED;
                    log_event("КАСУ: ВЗВЕСТИ");
                } else {
                    if (!(flags & KASU_FLAG_AUTO_ABORT) && !(flags & KASU_FLAG_IRREVERSIBLE)) {
                        flags &= ~KASU_FLAG_FUSE_ARMED;
                        log_event("КАСУ: СНЯТЬ (разрешено)");
                    } else {
                        log_event("КАСУ: СНЯТЬ ОТКЛОНЕНО (AUTO_ABORT или IRREVERSIBLE)");
                    }
                }
                last_cmd_seq_echo = cmd_seq;
            } else if (res == -1) {
                log_event("Ошибка команды от КАСУ");
            }
        }
    }
#endif
}

void kasu_send_diag_if_fresh(int yls_fresh_this_tact, uint8_t last_command) {
    if (!yls_fresh_this_tact || (ynp_len == 0 && yls_len == 0)) return;

    uint8_t ynp_health = (ynp_ever_seen &&
        (packet_counter - ynp_last_seen_packet) <= KASU_NODE_TIMEOUT_TACTS) ? 1 : 0;
    uint8_t yls_health = (yls_ever_seen &&
        (packet_counter - yls_last_seen_packet) <= KASU_NODE_TIMEOUT_TACTS) ? 1 : 0;

    uint8_t diag_buf[2048];
    size_t diag_len;
    int ret = kasu_build_diag_frame(
        diag_buf, &diag_len,
        bcvm_tick, bcvm_step, flags, last_cmd_seq_echo,
        KASU_SCHEMA_VERSION,
        ynp_len ? ynp_buffer : NULL, ynp_len, ynp_health,
        yls_len ? yls_buffer : NULL, yls_len, yls_health,
        0xC0A811F0, 0xC0A811E6, last_command);
    if (ret == 0) {
#ifdef STRAIGHT_DIAG
        sendto(send_sock, diag_buf, diag_len, 0,
               (struct sockaddr*)&kasu_diag_addr, sizeof(kasu_diag_addr));
#else
        sendto(send_sock, diag_buf, diag_len, 0,
               (struct sockaddr*)&target_remote_addr, sizeof(target_remote_addr));
#endif
    }
}

void kasu_update_step_and_flags(void) {
    if (current_timecode_index >= 0) {
        bcvm_step = current_timecode_index;
        if (strstr(timecodes[current_timecode_index].name, "LIFT_OFF") != NULL) {
            flags |= KASU_FLAG_KP_CONTACT;
        }
    }
}

void init_kasu_sock(void) {
    extern int kasu_cmd_sock;
    kasu_cmd_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (kasu_cmd_sock < 0) {
        fprintf(stderr, "kasu cmd socket() failed\n");
    } else {
        struct sockaddr_in cmd_addr = {
            .sin_family = AF_INET,
            .sin_port = htons(15001),
            .sin_addr.s_addr = INADDR_ANY
        };
        if (bind(kasu_cmd_sock, (struct sockaddr*)&cmd_addr, sizeof(cmd_addr)) < 0) {
            fprintf(stderr, "kasu cmd bind() failed\n");
            close(kasu_cmd_sock);
            kasu_cmd_sock = -1;
        }
    }
}

void cleanup(int control_sock) {
    extern int char_dev_fd;
    extern int kasu_cmd_sock;
    extern int recv_sock;
    extern int send_sock;
    extern int tftp_sock;
    extern FILE* log_file;
    extern uint32_t sent_to_230;
    extern uint32_t received_from_230;
    if (char_dev_fd >= 0) close(char_dev_fd);
    if (kasu_cmd_sock >= 0) close(kasu_cmd_sock);
    printf("Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n",
           TARGET_IP, sent_to_230, TARGET_IP, received_from_230,
           sent_to_230 - received_from_230);
    fprintf(log_file, "Отправлено на %s: %u, принято от %s: %u, потеряно: %u\n",
            TARGET_IP, sent_to_230, TARGET_IP, received_from_230,
            sent_to_230 - received_from_230);
    fclose(log_file);
    if (recv_sock >= 0) close(recv_sock);
    if (send_sock >= 0) close(send_sock);
    close(control_sock);
    if (tftp_sock >= 0) close(tftp_sock);
}