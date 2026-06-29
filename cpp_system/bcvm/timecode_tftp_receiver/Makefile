# file: Makefile
# Сборка timecode_tftp_receiver

CC = gcc
CFLAGS = -Wall -Wextra -O2
TARGET = timecode_tftp_receiver

.PHONY: all clean

all: $(TARGET)

$(TARGET): timecode_tftp_receiver.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f $(TARGET)