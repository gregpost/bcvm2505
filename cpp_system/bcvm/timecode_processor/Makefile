# file: Makefile
# Сборка timecode_processor

CC = gcc
CFLAGS = -Wall -Wextra -O2
TARGET = timecode_processor

.PHONY: all clean

all: $(TARGET)

$(TARGET): timecode_processor.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f $(TARGET)