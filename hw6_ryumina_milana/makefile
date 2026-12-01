CC = gcc
CFLAGS = -Wall -Wextra -O2 -g -Iinclude
LDFLAGS = -lrt

# Список исходных файлов с новыми именами
SRCS = src/main.c \
       src/config_parser.c \
       src/file_utils.c \
       src/ipc_commands.c \
       src/monitor_daemon.c \
       src/backup_engine.c \
       src/logger.c

# Преобразуем .c в .o
OBJS = $(SRCS:.c=.o)
TARGET = monitor_daemon

all: $(TARGET)

# Линковка
$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

# Компиляция каждого .c в .o
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# Очистка
clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean