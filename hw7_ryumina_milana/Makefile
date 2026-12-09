CC = gcc
CFLAGS = -Wall -Wextra -O2 -Iinclude
LDFLAGS = -pthread

all: server client

server: src/main_server.c src/server.c src/fifo_utils.c src/logger.c src/thread_pool.c
	$(CC) $(CFLAGS) -o server $^ $(LDFLAGS)

client: src/main_client.c src/client.c src/fifo_utils.c src/logger.c
	$(CC) $(CFLAGS) -o client $^ $(LDFLAGS)

clean:
	rm -f server client *.log

.PHONY: all clean