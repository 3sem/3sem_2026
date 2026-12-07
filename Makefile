CC      := gcc
CFLAGS  := -Wall -Wextra -Werror -O2 -std=gnu11

TARGET  := dir_watcher
SRCS    := main.c watch_engine.c fs_snapshot.c cmd_channel.c daemon_utils.c
OBJS    := $(SRCS:.c=.o)
HDRS    := src_common.h watch_engine.h

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c $(HDRS)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)