# file: Makefile
# Сборка всех утилит yav проекта из подпапок под ARM (Buildroot)

CROSS_COMPILE ?= /mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-
CC = $(CROSS_COMPILE)gcc
CFLAGS = -Wall -Wextra -O2 -static -fno-use-linker-plugin
BINDIR = bin

TARGETS = timecode_udp_receiver timecode_tftp_receiver timecode_processor yals_reader

.PHONY: all cleanё
`
all: $(BINDIR) $(addprefix $(BINDIR)/,$(TARGETS))

$(BINDIR):
	mkdir -p $(BINDIR)

$(BINDIR)/timecode_udp_receiver: timecode_udp_receiver/timecode_udp_receiver.c
	$(CC) $(CFLAGS) -o $@ $<

$(BINDIR)/timecode_tftp_receiver: timecode_tftp_receiver/timecode_tftp_receiver.c
	$(CC) $(CFLAGS) -o $@ $<

$(BINDIR)/timecode_processor: timecode_processor/timecode_processor.c
	$(CC) $(CFLAGS) -o $@ $<

$(BINDIR)/yals_reader: yals_reader/yals_reader.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -rf $(BINDIR)