// file: control.c
// Реализация обработки управляющих UDP-пакетов с таймкодами

#include <stdio.h>          // printf, fwrite, stdout
#include <stdint.h>         // uint8_t, uint32_t, uint64_t
#include <string.h>         // NULL
#include <sys/socket.h>     // recvfrom, struct sockaddr_in, socklen_t
#include <netinet/in.h>     // struct sockaddr_in (полное определение)
#include "config.h"         // BUFFER_SIZE, allowed_control_ip, packet_counter, journal_start_packet, timecode_count
#include "control.h"        // собственный заголовок

void process_control_packet(int control_sock, uint8_t* buffer,
                            struct sockaddr_in* from_addr, socklen_t* from_len) {
    extern uint32_t allowed_control_ip;                                  // разрешённый IP для команд
    extern uint32_t packet_counter;                                      // глобальный счётчик пакетов
    extern uint64_t journal_start_packet;                                // начало журнала
    ssize_t recvd = recvfrom(control_sock, buffer, BUFFER_SIZE, 0,       // приём UDP-пакета
                              (struct sockaddr*)from_addr, from_len);
    if (recvd <= 0) return;                                              // нет данных
    if (allowed_control_ip != 0 && from_addr->sin_addr.s_addr != allowed_control_ip) return; // фильтр по IP
    printf("\n=== Принятый файл таймкодов (UDP) ===\n");                // заголовок вывода
    fwrite(buffer, 1, recvd, stdout);                                    // вывод содержимого
    printf("\n=== Конец файла ===\n\n");                                 // завершение вывода
    extern void parse_timecode_data(const char* data, ssize_t len);      // парсинг таймкодов
    extern void init_timecodes_and_schedule(void);                       // планирование старта
    extern int timecode_count;                                           // количество таймкодов
    parse_timecode_data((const char*)buffer, recvd);                     // разбор данных
    if (timecode_count > 0) {                                            // если таймкоды загружены
        journal_start_packet = packet_counter;                           // сброс журнала
        printf("Принято таймкодов по UDP: %d\n", timecode_count);       // вывод количества
        init_timecodes_and_schedule();                                   // инициализация расписания
    }
}