// udp_packet_tool.h — Конфигурация и константы UDP утилиты
#ifndef UDP_PACKET_TOOL_H
#define UDP_PACKET_TOOL_H

#define PROGRAM_VERSION "1.0.0"          // Версия программы

// Сетевые параметры
#define SRC_IP          "192.168.17.246" // IP-адрес источника
#define DST_IP          "192.168.17.230" // IP-адрес назначения
#define SRC_PORT        200              // Порт источника
#define DST_PORT        200              // Порт назначения

// Размеры пакетов
#define TX_PACKET_SIZE  80               // Размер отправляемого пакета (байт)
#define RX_PACKET_SIZE  1432             // Размер принимаемого пакета (байт)

// Имя выходного файла
#define OUTPUT_FILENAME "received_packet.bin" // Файл для сохранения ответа

#endif // UDP_PACKET_TOOL_H