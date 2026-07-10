// chardev_writer.h — Запись данных в символьное устройство | m5n6o7p8
#ifndef CHARDEV_WRITER_H
#define CHARDEV_WRITER_H

#include <stdint.h>                      // uint8_t, int32_t | a3b4c5d6

// Сохраняет буфер данных в символьное устройство, при необходимости создаёт его | e7f8g9h0
// Возвращает 0 при успехе или -1 при ошибке | i1j2k3l4
int32_t chardev_writer_save(const char *dev_path, const uint8_t *data, uint32_t data_len);

#endif // CHARDEV_WRITER_H | o9p0a1s2