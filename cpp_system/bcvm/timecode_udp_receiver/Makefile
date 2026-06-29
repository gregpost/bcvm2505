# file: Makefile
# Сборка timecode_udp_receiver

CC = gcc
CFLAGS = -Wall -Wextra -O2
TARGET = timecode_udp_receiver

.PHONY: all clean

all: $(TARGET)

$(TARGET): timecode_udp_receiver.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f $(TARGET)