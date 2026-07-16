// file: char_dev_transport.h
// Транспорт через символьное устройство /dev/yav

#ifndef CHAR_DEV_TRANSPORT_H
#define CHAR_DEV_TRANSPORT_H

#include <stddef.h>  // size_t
#include <stdint.h>  // uint8_t

// Инициализация: открывает /dev/yav, возвращает 0 при успехе
int char_dev_transport_init(void);

// Закрытие символьного устройства
void char_dev_transport_close(void);

// Отправка 80-байтного пакета на ЯЛС через ioctl
int char_dev_send_to_230(const uint8_t* data, size_t len);

// Приём от ЯЛС (1432 байта) через ioctl
int char_dev_recv_from_230(uint8_t* buf, size_t buf_size);

// Приём от ЯНП (100 байт) через ioctl
int char_dev_recv_from_240(uint8_t* buf, size_t buf_size);

#endif // CHAR_DEV_TRANSPORT_H