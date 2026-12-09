CC      = gcc
CFLAGS  = -Wall -Wextra -O3 -pthread
LDFLAGS =
LIBS    =

TARGETS = progA progB

all: $(TARGETS)

progA: progA.c common.h
	$(CC) $(CFLAGS) progA.c -o $@ $(LDFLAGS) $(LIBS)

progB: progB.c common.h
	$(CC) $(CFLAGS) progB.c -o $@ $(LDFLAGS) $(LIBS)

clean:
	rm -f $(TARGETS)

.PHONY: all clean