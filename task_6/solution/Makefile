CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -O2

BINDIR := bin
DAEMON_SRCS := src/main.c src/monitor.c src/commands.c src/util.c
HEADERS := $(wildcard src/*.h)

.PHONY: all clean test

all: $(BINDIR)/backupd $(BINDIR)/backupctl

$(BINDIR)/backupd: $(DAEMON_SRCS) $(HEADERS)
	mkdir -p $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $(DAEMON_SRCS)

$(BINDIR)/backupctl: src/backupctl.c
	mkdir -p $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $<

test: all
	./test.sh

clean:
	rm -rf $(BINDIR)
