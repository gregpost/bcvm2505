// main.c — Точка входа UDP утилиты, один запрос-ответ
#include "udp_packet_tool.h"             // PROGRAM_VERSION, SRC_IP, DST_IP, SRC_PORT, DST_PORT, TX_PACKET_SIZE, RX_PACKET_SIZE, OUTPUT_FILENAME
#include "udp_socket.h"                  // udp_socket_init, udp_socket_send, udp_socket_recv, udp_socket_close
#include "file_writer.h"                 // file_writer_save

#include <string.h>                      // memset

int main(void) {
    static uint8_t tx_buf[TX_PACKET_SIZE]; // Буфер для отправки (статическая память)
    static uint8_t rx_buf[RX_PACKET_SIZE]; // Буфер для приёма (статическая память)

    memset(tx_buf, 0xAA, TX_PACKET_SIZE);  // Заполнение буфера отправки тестовым паттерном

    int32_t sock_fd = udp_socket_init(SRC_IP, SRC_PORT); // Инициализация сокета
    if (sock_fd < 0) {
        return 1;                        // Аварийный выход при ошибке сокета
    }

    int32_t sent = udp_socket_send(sock_fd, DST_IP, DST_PORT,
                                   tx_buf, TX_PACKET_SIZE); // Отправка пакета
    if (sent != TX_PACKET_SIZE) {
        udp_socket_close(sock_fd);       // Закрыть сокет при ошибке отправки
        return 1;                        // Аварийный выход
    }

    int32_t received = udp_socket_recv(sock_fd, rx_buf, RX_PACKET_SIZE); // Приём ответа
    udp_socket_close(sock_fd);           // Закрыть сокет после приёма

    if (received != RX_PACKET_SIZE) {
        return 1;                        // Аварийный выход при ошибке приёма
    }

    if (file_writer_save(OUTPUT_FILENAME, rx_buf, RX_PACKET_SIZE) != 0) { // Сохранение в файл
        return 1;                        // Аварийный выход при ошибке записи
    }

    return 0;                            // Успешное завершение
}