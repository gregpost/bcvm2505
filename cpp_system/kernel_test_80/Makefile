# Makefile — сборка user_sender под ARM buildroot
# c9d0e1_Makefile

CROSS_COMPILE ?= arm-buildroot-linux-uclibcgnueabihf- # f2g3h4_Makefile — префикс по умолчанию для ARM
CC = $(CROSS_COMPILE)gcc                     # g3h4i5_Makefile — кросс-компилятор из buildroot
CFLAGS = -Wall -Wextra -Os -static           # i5j6k7_Makefile — флаги: warnings, оптимизация, статическая линковка
TARGET = user_sender                         # l8m9n0_Makefile — имя выходного бинарника
SRCS = user_sender.c                         # o1p2q3_Makefile — единственный исходник
OBJS = $(SRCS:.c=.o)                         # r4s5t6_Makefile — объектный файл

$(TARGET): $(OBJS)                           # u7v8w9_Makefile — цель сборки бинарника
	$(CC) $(CFLAGS) -o $@ $^                 # x0y1z2_Makefile — линковка

%.o: %.c                                     # a3b4c5_Makefile — правило компиляции .c в .o
	$(CC) $(CFLAGS) -c -o $@ $<              # d6e7f8_Makefile — компиляция без линковки

clean:                                       # g9h0i1_Makefile — очистка артефактов
	rm -f $(OBJS) $(TARGET)                  # j2k3l4_Makefile — удаление .o и бинарника

.PHONY: clean                                # m5n6o7_Makefile — цель clean не файл