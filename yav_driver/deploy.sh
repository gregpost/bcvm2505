#!/bin/bash
# deploy - build, copy kernel module, load with unique name to /tmp
PROGRAM_VERSION="1.4"                                           # Версия скрипта

TARGET="root@192.168.17.246"                                    # IP целевого устройства
MODULE_FILE="yav.ko"                                            # Имя файла модуля

make clean && make all &&                                       # Сборка модуля
scp $MODULE_FILE $TARGET:/tmp/ &&                               # Копирование модуля в /tmp
ssh -t $TARGET "
    NEW_MOD=\$(mktemp /tmp/yav_XXXXXX.ko) &&                    # Генерация уникального имени на цели
    mv /tmp/$MODULE_FILE \$NEW_MOD &&                           # Переименование модуля
    rmmod yav 2>/dev/null;                                      # Выгрузка старого модуля (ошибка не критична)
    insmod \$NEW_MOD &&                                         # Загрузка нового модуля
    rm \$NEW_MOD                                                # Удаление файла после загрузки
"