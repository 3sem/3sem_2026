CC     ?= cc
CFLAGS ?= -O2 -Wall -Wextra -pthread
LDLIBS ?= -pthread -lrt

TARGETS = a b

all: $(TARGETS)

$(TARGETS): %: %.c common.h
	$(CC) $(CFLAGS) $< -o $@ $(LDLIBS)

demo: $(TARGETS)
	./a /mc_demo 4 20000000 > /dev/null
	./b /mc_demo

bench: $(TARGETS)
	./bench/run.sh

clean:
	rm -f $(TARGETS)
