# Makefile — Сборка UDP утилиты под ARM | n7m8q9w0
CC = arm-linux-gnueabihf-gcc        # Кросс-компилятор под ARM | e1r2t3y4
CFLAGS = -Wall -Wextra -Os -static -I.  # Предупреждения, оптимизация размера, статическая линковка, путь к заголовкам | u5i6o7p8
TARGET = yav2yals                    # Имя выходного исполняемого файла | a9s0d1f2

OBJS = main.o udp_socket.o chardev_writer.o  # Объектные файлы | g3h4j5k6

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^             # Линковка исполняемого файла | l7z8x9c0

%.o: %.c udp_packet_tool.h udp_socket.h chardev_writer.h  # Зависимости от заголовков | v1b2n3m4
	$(CC) $(CFLAGS) -c -o $@ $<          # Компиляция исходников в объектные файлы | q5w6e7r8

.PHONY: clean
clean:
	rm -f $(TARGET) $(OBJS)              # Очистка артефактов сборки | t9y0u1i2