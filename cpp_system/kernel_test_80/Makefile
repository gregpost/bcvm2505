# Makefile — сборка user_sender под ARM buildroot
# c9d0e1_Makefile

CC = arm-linux-gnueabihf-gcc                # f1a2b3c4_Makefile — кросс-компилятор ARM
CFLAGS = -I. -I../drivers/yav -Wall -Wextra -Os -static -march=armv7-a -mfpu=neon # d5e6 — флаги ARM + пути к yav_ioctl.h
TARGET = user_sender                         # b9c0d1e2_Makefile — имя выходного бинарника
SRCS = user_sender.c                         # f3a4b5c6_Makefile — единственный исходник
OBJS = $(SRCS:.c=.o)                         # d7e8f9a0_Makefile — объектный файл

$(TARGET): $(OBJS)                           # b1c2d3e4_Makefile — цель сборки бинарника
	$(CC) $(CFLAGS) -o $@ $^                 # f5a6b7c8_Makefile — линковка

%.o: %.c                                     # d9e0f1a2_Makefile — правило компиляции .c в .o
	$(CC) $(CFLAGS) -c -o $@ $<              # b3c4d5e6_Makefile — компиляция без линковки

clean:                                       # f7a8b9c0_Makefile — очистка артефактов
	rm -f $(OBJS) $(TARGET)                  # d1e2f3a4_Makefile — удаление .o и бинарника

.PHONY: clean                                # b5c6d7e8_Makefile — цель clean не файл