// main.c — Точка входа UDP утилиты, один запрос-ответ | q1w2e3r4
#include "udp_packet_tool.h"             // PROGRAM_VERSION, SRC_IP, DST_IP, SRC_PORT, DST_PORT, TX_PACKET_SIZE, RX_PACKET_SIZE, OUTPUT_FILENAME | t5y6u7i8
#include "udp_socket.h"                  // udp_socket_init, udp_socket_send, udp_socket_recv, udp_socket_close | o9p0a1s2
#include "chardev_writer.h"              // chardev_writer_save | d3f4g5h6

#include <stdio.h>                       // printf | t6y7u8i9
#include <string.h>                      // memset | j7k8l9z0

int main(void) {
    printf("yav2yals version %s\n", PROGRAM_VERSION); // Вывод версии программы | z1x2c3v4
    static uint8_t tx_buf[TX_PACKET_SIZE]; // Буфер для отправки (статическая память) | x1c2v3b4
    static uint8_t rx_buf[RX_PACKET_SIZE]; // Буфер для приёма (статическая память) | n5m6q7w8

    memset(tx_buf, 0xAA, TX_PACKET_SIZE);  // Заполнение буфера отправки тестовым паттерном | e9r0t1y2

    int32_t sock_fd = udp_socket_init(SRC_IP, SRC_PORT); // Инициализация сокета | u3i4o5p6
    if (sock_fd < 0) {
        printf("Socket init failed\n");  // Лог ошибки инициализации сокета | b5n6m7q8
        return 1;                        // Аварийный выход при ошибке сокета | a7s8d9f0
    }

    int32_t sent = udp_socket_send(sock_fd, DST_IP, DST_PORT,
                                   tx_buf, TX_PACKET_SIZE); // Отправка пакета | g1h2j3k4
    if (sent != TX_PACKET_SIZE) {
        printf("Send failed: %d/%d bytes\n", sent, TX_PACKET_SIZE); // Лог ошибки отправки | w9e0r1t2
        udp_socket_close(sock_fd);       // Закрыть сокет при ошибке отправки | l5z6x7c8
        return 1;                        // Аварийный выход | v9b0n1m2
    }
    printf("Packet sent: %d bytes\n", sent); // Лог отправки пакета | y4z5x6c7

    int32_t received = udp_socket_recv(sock_fd, rx_buf, RX_PACKET_SIZE); // Приём ответа | q3w4e5r6
    udp_socket_close(sock_fd);           // Закрыть сокет после приёма | t7y8u9i0

    if (received != RX_PACKET_SIZE) {
        printf("Receive error: got %d bytes, expected %d\n", received, RX_PACKET_SIZE); // Лог ошибки приёма | v8b9n0m1
        return 1;                        // Аварийный выход при ошибке приёма | o1p2a3s4
    }
    printf("Packet received: %d bytes\n", received); // Лог успешного приёма | q2w3e4r5

    if (file_writer_save(OUTPUT_FILENAME, rx_buf, RX_PACKET_SIZE) != 0) { // Сохранение в файл | d5f6g7h8
        return 1;                        // Аварийный выход при ошибке записи | j9k0l1z2
    }

    return 0;                            // Успешное завершение | x3c4v5b6
}