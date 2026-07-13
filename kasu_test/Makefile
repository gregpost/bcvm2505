# Makefile — сборка kasu_test под ARM buildroot

CC = $(CROSS_COMPILE)gcc
CFLAGS = -Wall -Wextra -Os -static
TARGET = kasu_test
SRCS = main.c protocol.c network.c cmd_tx.c log.c
OBJS = $(SRCS:.c=.o)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: clean