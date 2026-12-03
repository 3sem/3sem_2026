CC = gcc
CFLAGS = -O2 -Wall -Wextra -std=c11

all: monitor client

monitor: main.c daemon_ipc.c maps_diff.c common.h daemon_ipc.h maps_diff.h
	$(CC) $(CFLAGS) main.c daemon_ipc.c maps_diff.c -o monitor

client: client.c common.h
	$(CC) $(CFLAGS) client.c -o client

valgrind: monitor
	valgrind --leak-check=full --show-leak-kinds=all --track-fds=yes ./monitor -i -p $$$$ -t 200

clean:
	rm -f monitor client /tmp/proc_mon_*.fifo

.PHONY: all valgrind clean


