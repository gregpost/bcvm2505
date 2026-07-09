// file_writer.c — Сохранение бинарных данных в файл
#include "file_writer.h"                 // file_writer_save

#include <stdio.h>                       // FILE, fopen, fwrite, fclose

int32_t file_writer_save(const char *filename, const uint8_t *data, uint32_t data_len) {
    FILE *file = fopen(filename, "wb");  // Открыть файл для бинарной записи
    if (file == NULL) {
        return -1;                       // Ошибка открытия файла
    }

    size_t written = fwrite(data, 1, data_len, file); // Запись данных
    fclose(file);                        // Закрыть файл

    if (written != data_len) {
        return -1;                       // Записано не всё — ошибка
    }

    return 0;                            // Успешное сохранение
}