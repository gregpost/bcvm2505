# Makefile — Сборка UDP утилиты под ARM
CC = arm-linux-gnueabihf-gcc        # Кросс-компилятор под ARM
CFLAGS = -Wall -Wextra -Os -static   # Предупреждения, оптимизация размера, статическая линковка
TARGET = udp_tool                    # Имя выходного исполняемого файла

OBJS = main.o udp_socket.o file_writer.o  # Объектные файлы

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^             # Линковка исполняемого файла

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<          # Компиляция исходников в объектные файлы

.PHONY: clean
clean:
	rm -f $(TARGET) $(OBJS)              # Очистка артефактов сборки