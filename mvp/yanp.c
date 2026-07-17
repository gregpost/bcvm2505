// file: yanp.c
// Реализация обработки триггеров ЯНП

#include <stdio.h>         // printf
#include <string.h>        // memcpy
#include <stdint.h>        // uint8_t, uint32_t, uint64_t
#include <arpa/inet.h>     // inet_ntop
#include "config.h"        // BUFFER_SIZE, TRIGGER_IP, use_char_dev, packet_counter, ...
#include "io_interface.h"  // recv_from_240, send_to_230
#include "log_utils.h"     // log_bytes, log_event, log_packet_received
#include "timecode.h"      // process_timecodes, update_active_timecodes, calc_active_byte7
#include "time_utils.h"    // save_time_offset
#include "kasu_protocol.h" // KASU_FLAG_*, YV_COMMAND_*
#include "yls_packet.h"    // YlsRequestPacket, yls_init_request, PAYLOAD_SIZE
#include "yanp.h"          // собственный заголовок

int process_trigger(uint8_t* buffer, struct sockaddr_in* from_addr,
                    YlsRequestPacket* last_response_pkt, int* has_last_pkt) {
    extern int use_char_dev;
    extern int trigger_skip_count;
    extern uint32_t trigger_skip_counter;
    extern uint32_t packet_counter;
    extern int timecode_active;
    extern uint8_t flags;
    extern uint32_t last_test_packet;
    extern int current_test_state;
    extern int log_to_console;
    extern FILE* log_file;
    extern uint8_t ynp_buffer[100];
    extern size_t ynp_len;
    extern uint32_t ynp_last_seen_packet;
    extern int ynp_ever_seen;
    extern uint32_t bcvm_tick;
    extern uint32_t current_trigger_tact;
    extern uint32_t prev_trigger_tact;
    extern int32_t overflow_compensation;
    extern int32_t pending_target_sec;
    extern int32_t time_offset_sec;
    extern int64_t first_timecode_offset_packets;
    extern uint64_t timecode_start_packet;
    extern volatile sig_atomic_t send_enabled;
    extern int32_t timecode_elapsed_packets;
    extern int msb_set;
    extern int freq_interval_us;
    extern int send_repeat_count;
    extern uint32_t sent_to_230;
    extern int debug_full;
    extern int command_duration_packets;
    extern struct active_timecode_t active_timecodes[];
    extern int active_timecode_count;
    extern int debug_mode;

    int recvd = recv_from_240(buffer, BUFFER_SIZE);                      // приём пакета от ЯНП
    if (recvd <= 0) return 1;                                            // нет данных — выход с флагом пропуска

    if (!use_char_dev) {                                                 // UDP-режим: фильтр по IP
        char from_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &from_addr->sin_addr, from_ip, sizeof(from_ip));
        if (strcmp(from_ip, TRIGGER_IP) != 0) return 1;                 // пакет не от ЯНП
    }

    if (recvd >= 100) {                                                  // минимальная длина пакета ЯНП
        trigger_skip_counter++;                                          // счётчик пропуска триггеров
        if (trigger_skip_counter < (uint32_t)trigger_skip_count) return 0; // пропуск триггера
        trigger_skip_counter = 0;                                        // сброс счётчика пропуска
        packet_counter++;                                                // инкремент глобального счётчика пакетов
        if (!timecode_active) {                                          // если таймкоды ещё не активны
            flags &= ~KASU_FLAG_SELFTEST_OK;                             // сброс флага готовности самотеста
            if (packet_counter - last_test_packet >= TEST_INTERVAL_PACKETS) { // интервал самотеста
                last_test_packet = packet_counter;                       // обновление времени последнего теста
                current_test_state = (current_test_state % 2) + 1;       // переключение теста 1↔2
                log_event(current_test_state == 1 ? "САМОТЕСТ: Запуск Теста 1 (Процессор 1)" : "САМОТЕСТ: Запуск Теста 2 (Процессор 2)");
            }
        } else {                                                         // таймкоды активны
            if (current_test_state != 0) {                               // если был активен самотест
                current_test_state = 0;                                  // сброс состояния теста
                flags |= KASU_FLAG_SELFTEST_OK;                          // установка готовности
                log_event("САМОТЕСТ ЗАВЕРШЁН: переход в боевой режим");
            } else {
                flags |= KASU_FLAG_SELFTEST_OK;                          // подтверждение готовности
            }
        }
        log_packet_received();                                           // запись в журнал

        ynp_len = 100;                                                   // фиксация длины пакета
        memcpy(ynp_buffer, buffer, 100);                                 // сохранение в глобальный буфер
        ynp_last_seen_packet = packet_counter;                           // обновление времени последнего пакета
        ynp_ever_seen = 1;                                               // флаг «видели ЯНП»

        uint32_t trigger_tact = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) | 
                                ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24); // извлечение такта
        bcvm_tick = trigger_tact;                                        // синхронизация тика БЦВМ
        current_trigger_tact = trigger_tact;                             // сохранение текущего такта
        if (prev_trigger_tact > 0 && trigger_tact < prev_trigger_tact && 
            (prev_trigger_tact - trigger_tact) > UINT32_MAX / 2) {       // обнаружение переполнения
            overflow_compensation += (int32_t)((uint64_t)UINT32_MAX / 100) + 1; // компенсация
            printf("Обнаружено переполнение счётчика пакетов, компенсация: +%d сек\n",
                   (int32_t)((uint64_t)UINT32_MAX / 100) + 1);
        }
        prev_trigger_tact = trigger_tact;                                // обновление предыдущего такта

        if (pending_target_sec >= 0) {                                   // ожидание привязки времени
            int64_t abs_sec = (int64_t)(trigger_tact / 100) + overflow_compensation;
            time_offset_sec = (int32_t)(pending_target_sec - (abs_sec % 86400)); // расчёт смещения
            pending_target_sec = -1;                                     // сброс ожидания
            save_time_offset();                                          // сохранение смещения в файл
            printf("Привязка времени установлена: пакет %u, смещение: %d сек\n", trigger_tact, time_offset_sec);
        }

        update_active_timecodes();                                       // обновление активных таймкодов
        if (timecode_active) {                                           // если таймкоды активны
            int32_t elapsed = first_timecode_offset_packets + 
                              (int32_t)(packet_counter - timecode_start_packet); // вычисление elapsed
            process_timecodes(elapsed);                                  // обработка таймкодов
        }

        if (send_enabled || !timecode_active) {                          // если отправка разрешена
            if (timecode_active && timecode_elapsed_packets >= 0) msb_set = 1; // установка MSB
            YlsRequestPacket req;                                        // пакет запроса
            yls_init_request(&req);                                      // инициализация
            if (!timecode_active && current_test_state > 0) {           // режим самотеста
                req.data.command = (current_test_state == 1) ? YV_COMMAND_TEST1 : YV_COMMAND_TEST2;
                req.data.yps_mask_BKHO_A = 0xFF;                         // полная маска
                for (int i = 0; i < 12; i++) req.data.yps_mask[i] = 0xFF; // все каналы
            } else {                                                     // боевой режим
                req.data.command = YV_COMMAND_;                          // штатная команда
                uint8_t active_mask = calc_active_byte7();               // расчёт активной маски
                if (active_mask != 0) {                                  // есть активные маски
                    if (!(flags & KASU_FLAG_FUSE_ARMED)) {               // если предохранитель снят
                        flags |= KASU_FLAG_IRREVERSIBLE;                 // необратимая операция
                    } else {                                             // предохранитель взведён
                        active_mask = 0;                                 // подавление маски
                        if ((packet_counter % 100) == 0)
                            log_event("БЛОКИРОВКА: Боевая маска подавлена (предохранитель взведён, ждём СНЯТЬ от КАСУ)");
                    }
                }
                req.data.yps_mask_BKHO_A = active_mask;                  // установка маски в пакет
            }
            *last_response_pkt = req;                                    // сохранение ответа
            *has_last_pkt = 1;                                           // флаг наличия пакета
            if (debug_full) {
                int32_t elapsed = first_timecode_offset_packets + (int32_t)(packet_counter - timecode_start_packet);
                printf("[DEBUG-FULL] SEND mask=0x%02X command=0x%02X at packet %u elapsed=%d packets\n",
                       req.data.yps_mask_BKHO_A, req.data.command, packet_counter, elapsed);
            }
            if (freq_interval_us == 0) {                                 // режим по триггеру
                for (int r = 0; r < send_repeat_count; r++) {           // отправка с повторами
                    if (send_to_230(&req) == 0) sent_to_230++;          // отправка в 230
                    log_bytes(log_file, PAYLOAD_SIZE, (const uint8_t*)&req); // лог
                    if (log_to_console) log_bytes(stdout, PAYLOAD_SIZE, (const uint8_t*)&req);
                }
                *has_last_pkt = 0;                                       // сброс флага после отправки
            }
        }
    }
    return 0;                                                            // успешная обработка
}