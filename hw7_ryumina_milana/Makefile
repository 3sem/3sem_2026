CC = gcc
CFLAGS = -Wall -Wextra -O2 -Iinclude -pthread
LDFLAGS = -pthread

HEADERS = include/common.h include/server.h include/client.h include/thread_pool.h
SRCS_SERVER = src/main_server.c src/server.c src/thread_pool.c
SRCS_CLIENT = src/main_client.c src/client.c

all: server client

server: $(SRCS_SERVER) $(HEADERS)
	$(CC) $(CFLAGS) -o server $(SRCS_SERVER) $(LDFLAGS)

client: $(SRCS_CLIENT) $(HEADERS)
	$(CC) $(CFLAGS) -o client $(SRCS_CLIENT) $(LDFLAGS)

clean:
	rm -f server client *.log downloaded_*
	rm -rf tmp

.PHONY: all clean
