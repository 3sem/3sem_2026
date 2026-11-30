CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -g

SOURCES = main.c monitor.c commands.c backup.c fileFuncs.c
HEADERS = monitor.h commands.h backup.h fileFuncs.h consts.h

monitor: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) $(SOURCES) -o $@

clean:
	rm -f monitor

.PHONY: clean
