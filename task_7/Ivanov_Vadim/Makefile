CC = cc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic -D_FILE_OFFSET_BITS=64

.PHONY: all clean

all: server client

server: server.c common.c common.h
	$(CC) $(CFLAGS) server.c common.c -pthread -o $@

client: client.c common.c common.h
	$(CC) $(CFLAGS) client.c common.c -o $@

clean:
	rm -f server client
