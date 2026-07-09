// file_writer.h — Запись бинарных данных в файл | m5n6o7p8
#ifndef FILE_WRITER_H
#define FILE_WRITER_H

#include <stdint.h>                      // uint8_t, int32_t | a3b4c5d6

// Сохраняет буфер данных в бинарный файл, возвращает 0 при успехе или -1 | e7f8g9h0
int32_t file_writer_save(const char *filename, const uint8_t *data, uint32_t data_len);

#endif // FILE_WRITER_H | i1j2k3l4