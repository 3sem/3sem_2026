CC := gcc
CFLAGS := -std=c11 -D_GNU_SOURCE -Wall -Wextra -O2 -pthread
LDLIBS := -lm

BINDIR := bin
BINS := calc collect

.PHONY: all clean bench

all: $(addprefix $(BINDIR)/,$(BINS))

$(BINDIR)/%: src/%.c src/common.h
	mkdir -p $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

bench: all
	./bench.sh

clean:
	rm -rf $(BINDIR)
