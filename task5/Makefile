CC = gcc
CFLAGS = -O2 -Wall -Wextra -std=c11
TARGET = ipc_transfer
SRCS = main.c 2_signals_handler.c
OBJS = $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

%.o: %.c common.h shared_memory.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET) input.txt output.txt

.PHONY: all clean

