Самый простой вариант: минимум строк, без генерации имён, просто остаться в консоли после загрузки.

<<<ЗАМЕНА_1>>> НАЧАЛО
Заменить:
```
#!/bin/bash
TARGET="root@192.168.17.246"
MODULE_PATH="/home/yav.ko"

make clean && make all && \
scp yav.ko $TARGET:$MODULE_PATH && \
ssh -t $TARGET "rmmod yav 2>/dev/null; insmod $MODULE_PATH; exec sh"
```
На:
```
#!/bin/bash
TARGET="root@192.168.17.246"
MODULE_PATH="/home/yav.ko"

make clean && make all && \
scp yav.ko $TARGET:$MODULE_PATH && \
ssh -t $TARGET "rmmod yav 2>/dev/null; insmod $MODULE_PATH; exec sh"
```
Был добавлен `exec sh` для удержания консоли после загрузки.
<<<ЗАМЕНА_1>>> КОНЕЦ

```
fix(deploy): добавить exec sh для удержания SSH-сессии
```

Новые порции кода не требуются.