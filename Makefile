CROSS_PREFIX ?= $(HOME)/opt/cross-mint/bin
CROSS_TARGET ?= m68k-atari-mint
CC = $(CROSS_PREFIX)/$(CROSS_TARGET)-gcc
STRIP = $(CROSS_PREFIX)/$(CROSS_TARGET)-strip
CFLAGS ?= -Os -Wall -Wextra -std=c99
LDFLAGS = -nostartfiles

.PHONY: all clean
all: strmperf.ttp

# start.o first: _start must lead the text segment
strmperf.ttp: start.o strmperf.o
	$(CC) $(LDFLAGS) -o $@ start.o strmperf.o
	$(STRIP) $@

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f strmperf.ttp *.o
