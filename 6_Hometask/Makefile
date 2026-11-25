CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -g

monitor: main.c fileFuncs.c backup.c fileFuncs.h backup.h consts.h
	$(CC) $(CFLAGS) main.c fileFuncs.c backup.c -o monitor

clean:
	rm -f monitor

.PHONY: clean
