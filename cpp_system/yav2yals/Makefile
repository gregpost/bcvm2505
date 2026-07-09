# Makefile — Сборка UDP утилиты под ARM
CC = arm-linux-gnueabihf-gcc        # Кросс-компилятор под ARM
CFLAGS = -Wall -Wextra -Os -static -I.  # Предупреждения, оптимизация размера, статическая линковка, путь к заголовкам
TARGET = udp_tool                    # Имя выходного исполняемого файла

OBJS = main.o udp_socket.o file_writer.o  # Объектные файлы

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^             # Линковка исполняемого файла

%.o: %.c udp_packet_tool.h udp_socket.h file_writer.h  # Зависимости от заголовков
	$(CC) $(CFLAGS) -c -o $@ $<          # Компиляция исходников в объектные файлы

.PHONY: clean
clean:
	rm -f $(TARGET) $(OBJS)              # Очистка артефактов сборки