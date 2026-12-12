CC = gcc
CFLAGS = -Wall -Wextra -g -pthread

SOURCES = main.c server.c client.c io.c threadPool.c
HEADERS = server.h client.h consts.h io.h threadPool.h

fileServer: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) $(SOURCES) -o $@

clean:
	rm -f fileServer

.PHONY: clean
