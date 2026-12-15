CC = cc
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -D_FILE_OFFSET_BITS=64
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic

.PHONY: all clean

all: sender receiver

sender receiver: %: %.c channel.c channel.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $< channel.c -o $@

clean:
	rm -f sender receiver
