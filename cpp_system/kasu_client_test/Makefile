# Makefile — сборка kasu_client_test под ARM buildroot

CC = arm-linux-gnueabihf-gcc # f1a2b3c4
CFLAGS = -Wall -Wextra -Os -static -march=armv7-a -mfpu=neon # d5e6f7a8
TARGET = kasu_client_test # b9c0d1e2
SRCS = main.c kasu_tx.c kasu_rx.c # f3a4b5c6
OBJS = $(SRCS:.c=.o) # d7e8f9a0

$(TARGET): $(OBJS) # b1c2d3e4
	$(CC) $(CFLAGS) -o $@ $^ # f5a6b7c8

%.o: %.c # d9e0f1a2
	$(CC) $(CFLAGS) -c -o $@ $< # b3c4d5e6

clean: # f7a8b9c0
	rm -f $(OBJS) $(TARGET) # d1e2f3a4

.PHONY: clean # b5c6d7e8