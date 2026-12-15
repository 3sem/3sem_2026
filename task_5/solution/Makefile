CC := gcc
CFLAGS := -std=c11 -D_GNU_SOURCE -Wall -Wextra -O2

BINDIR := bin
BINS := sender receiver

.PHONY: all clean test

all: $(addprefix $(BINDIR)/,$(BINS))

$(BINDIR)/%: src/%.c src/common.c src/common.h
	mkdir -p $(BINDIR)
	$(CC) $(CFLAGS) -o $@ src/$*.c src/common.c

test: all
	./test.sh

clean:
	rm -rf $(BINDIR) testdata
