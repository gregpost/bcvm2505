# file: Makefile
# Сборка под ARM (Buildroot)

CROSS_COMPILE ?= /mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-
CC = $(CROSS_COMPILE)gcc
CFLAGS = -Wall -Wextra -O2 -static
TARGET = timecode_tftp_receiver

.PHONY: all clean

all: $(TARGET)

$(TARGET): timecode_tftp_receiver.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f $(TARGET)