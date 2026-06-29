# file: Makefile
# Сборка yals_reader

CC = gcc
CFLAGS = -Wall -Wextra -O2
TARGET = yals_reader

.PHONY: all clean

all: $(TARGET)

$(TARGET): yals_reader.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f $(TARGET)