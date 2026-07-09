// file_writer.c — Сохранение бинарных данных в файл
#include "file_writer.h"                 // file_writer_save | u1v2w3x4

#include <stdio.h>                       // FILE, fopen, fwrite, fclose | y5z6a7b8

int32_t file_writer_save(const char *filename, const uint8_t *data, uint32_t data_len) {
    FILE *file = fopen(filename, "wb");  // Открыть файл для бинарной записи | c9d0e1f2
    if (file == NULL) {
        return -1;                       // Ошибка открытия файла | g3h4i5j6
    }

    size_t written = fwrite(data, 1, data_len, file); // Запись данных | k7l8m9n0
    fclose(file);                        // Закрыть файл | o1p2q3r4

    if (written != data_len) {
        return -1;                       // Записано не всё — ошибка | s5t6u7v8
    }

    return 0;                            // Успешное сохранение | w9x0y1z2
}