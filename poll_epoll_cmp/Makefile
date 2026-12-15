CC = gcc
CFLAGS = -O2 -Wall -Wextra -g

SOURCES = main.c benchmark.c
HEADERS = benchmark.h consts.h

bench: $(SOURCES) $(HEADERS)
	$(CC) $(CFLAGS) $(SOURCES) -o $@

clean:
	rm -f bench

.PHONY: clean
