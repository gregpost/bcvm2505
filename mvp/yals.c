// file: yals.c
// Реализация обработки ответов ЯЛС: отправка по частоте, приём и маршрутизация

#include <stdio.h>          // printf
#include <string.h>         // strcmp
#include <stdint.h>         // uint8_t, uint32_t, uint16_t
#include <arpa/inet.h>      // inet_ntop
#include "config.h"         // use_char_dev, send_enabled, freq_interval_us, ...
#include "io_interface.h"   // recv_from_230, send_to_230
#include "log_utils.h"      // log_bytes, log_event
#include "kasu_protocol.h"  // KASU_FLAG_*, kasu_process_cmd_frame
#include "yls_packet.h"     // YlsRequestPacket, PAYLOAD_SIZE
#include "yals.h"           // собственный заголовок

void process_freq_send(YlsRequestPacket* pkt, int* has_pkt) {
    extern volatile sig_atomic_t send_enabled;
    extern int freq_interval_us;
    extern int send_repeat_count;
    extern uint32_t sent_to_230;
    extern FILE* log_file;
    extern int log_to_console;

    if (!send_enabled || freq_interval_us <= 0 || !*has_pkt) return;     // проверка условий частотной отправки
    for (int r = 0; r < send_repeat_count; r++) {                        // цикл повторов
        if (send_to_230(pkt) == 0) sent_to_230++;                        // отправка пакета
        log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)pkt);           // запись в лог-файл
        if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)pkt); // вывод в консоль
    }
    *has_pkt = 0;                                                        // сброс флага наличия пакета
}

int process_yls_response(struct sockaddr_in from_addr, struct pollfd* fds_yls) {
    extern int use_char_dev;
    extern uint8_t yls_buffer[8192];
    extern size_t yls_len;
    extern uint32_t packet_counter;
    extern uint32_t yls_last_seen_packet;
    extern int yls_ever_seen;
    extern uint32_t received_from_230;
    extern FILE* log_file;
    extern int log_to_console;
    extern uint32_t last_op_seq;
    extern uint8_t last_cmd_seq_echo;
    extern uint8_t flags;

    int fresh = 0;                                                       // флаг свежего пакета
    if (!use_char_dev && !(fds_yls->revents & POLLIN)) return 0;        // нет событий на сокете
    int recvd = recv_from_230(yls_buffer, sizeof(yls_buffer));           // приём данных
    if (recvd <= 0) return 0;                                            // нет данных
    if (!use_char_dev) {                                                 // UDP-режим: фильтр по IP
        char from_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &from_addr.sin_addr, from_ip, sizeof(from_ip));
        if (strcmp(from_ip, TARGET_IP) != 0) return 0;                   // пакет не от ЯЛС
    }
    received_from_230++;                                                 // счётчик принятых пакетов
    #ifdef ROUTE_DIAG
    if (!use_char_dev && recvd >= KASU_CMD_V3_FRAME_LEN) {              // проверка кадра КАСУ через ЯЛС
        uint16_t magic = ((uint16_t)yls_buffer[0] << 8) | yls_buffer[1];
        uint16_t version = ((uint16_t)yls_buffer[2] << 8) | yls_buffer[3];
        if (magic == KASU_CMD_MAGIC && version == KASU_CMD_VERSION_AUTH) {
            uint8_t cmd_seq, desired_fuse;
            int res = kasu_process_cmd_frame(yls_buffer, recvd, &last_op_seq, &cmd_seq, &desired_fuse);
            if (res == 1) {                                              // команда обработана
                if (desired_fuse == 0) { flags |= KASU_FLAG_FUSE_ARMED; log_event("КАСУ (через ЯЛС): ВЗВЕСТИ"); }
                else if (!(flags & KASU_FLAG_AUTO_ABORT) && !(flags & KASU_FLAG_IRREVERSIBLE)) {
                    flags &= ~KASU_FLAG_FUSE_ARMED; log_event("КАСУ (через ЯЛС): СНЯТЬ (разрешено)");
                } else { log_event("КАСУ (через ЯЛС): СНЯТЬ ОТКЛОНЕНО"); }
                last_cmd_seq_echo = cmd_seq;                             // эхо cmd_seq
            } else if (res == -1) { log_event("Ошибка команды от КАСУ (через ЯЛС)"); }
            return 0;
        }
    }
    #endif
    yls_len = recvd;                                                     // сохранение длины пакета
    yls_last_seen_packet = packet_counter;                               // обновление времени последнего пакета
    yls_ever_seen = 1;                                                   // флаг «видели ЯЛС»
    fresh = 1;                                                           // пакет свежий
    if (recvd >= 4) {                                                    // минимальная длина для лога
        log_bytes(log_file, recvd, yls_buffer);                          // запись в лог-файл
        if (log_to_console) log_bytes(stdout, recvd, yls_buffer);        // вывод в консоль
    }
    return fresh;                                                        // возврат флага свежести
}