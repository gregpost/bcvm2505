# file: Makefile
# Сборка всех утилит yav проекта из подпапок

CC = gcc
CFLAGS = -Wall -Wextra -O2
BINDIR = bin

TARGETS = timecode_udp_receiver timecode_tftp_receiver timecode_processor yals_reader

.PHONY: all clean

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