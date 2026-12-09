CC = gcc
CFLAGS = -Wall -Wextra -O2 -g
LDFLAGS = -lrt

SRCS = main.c 2_signals_handlers.c
OBJS = $(SRCS:.c=.o)
TARGET = run

all: $(TARGET)

$(TARGET): $(OBJS)
	mkdir -p build
	$(CC) $(CFLAGS) -o build/$(TARGET) $(OBJS) $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS)
	rm -rf build

.PHONY: all clean