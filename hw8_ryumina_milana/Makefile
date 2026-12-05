CC = gcc
CFLAGS = -Wall -Wextra -O2 -Iinclude -pthread
LDFLAGS = -lm -pthread

# Общие файлы для клиента и сервера
COMMON_SRC = src/logger.c src/serializer.c src/udp_discovery.c

# Исходники клиента
CLIENT_SRC = src/client_main.c src/client.c src/tcp_client.c src/config.c $(COMMON_SRC)

# Исходники сервера
SERVER_SRC = src/server_main.c src/tcp_server.c $(COMMON_SRC)

all: client server

client: $(CLIENT_SRC)
	$(CC) $(CFLAGS) -o client $(CLIENT_SRC) $(LDFLAGS)

server: $(SERVER_SRC)
	$(CC) $(CFLAGS) -o server $(SERVER_SRC) $(LDFLAGS)

clean:
	rm -f client server *.log

.PHONY: all clean
