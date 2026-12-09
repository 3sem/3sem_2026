CC     ?= cc
CFLAGS ?= -O2 -Wall -Wextra

TARGETS = shm mq fifo

all: $(TARGETS)

$(TARGETS): %: %.c
	$(CC) $(CFLAGS) $< -o $@

bench: $(TARGETS)
	./bench/run.sh

clean:
	rm -f $(TARGETS)
