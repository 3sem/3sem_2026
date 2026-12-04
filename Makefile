CC      := gcc
CFLAGS  := -Wall -Wextra -Werror -O2 -std=c11
LDFLAGS := -lrt

TARGET  := shm_pipe
SRCS    := ipc_transfer.c rt_signals.c
OBJS    := $(SRCS:.c=.o)
HDRS    := ipc_common.h shm_ring.h

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

test: $(TARGET)
	chmod +x verify.sh
	./verify.sh

clean:
	rm -f $(OBJS) $(TARGET) input.txt output.txt