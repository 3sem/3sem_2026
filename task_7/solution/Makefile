CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -O2 -pthread

BINDIR := bin
BINS := server client

.PHONY: all clean test

all: $(addprefix $(BINDIR)/,$(BINS))

$(BINDIR)/%: src/%.c src/common.h
	mkdir -p $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $<

test: all
	./test.sh

clean:
	rm -rf $(BINDIR) files downloads
