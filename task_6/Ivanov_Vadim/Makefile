CC = cc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic -D_FILE_OFFSET_BITS=64

.PHONY: all clean

all: monitor

monitor: monitor.c maps.c maps.h
	$(CC) $(CFLAGS) monitor.c maps.c -o $@

clean:
	rm -f monitor
