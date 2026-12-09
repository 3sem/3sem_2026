CC      := gcc
CFLAGS  := -Wall -Wextra -Wpedantic -std=c11 -O2
LDFLAGS := -pthread

SRV_BIN  := server
CLI_BIN  := client

SRV_SRCS := server.c thpool.c
SRV_OBJS := $(SRV_SRCS:.c=.o)

CLI_SRCS := client.c
CLI_OBJS := $(CLI_SRCS:.c=.o)

.PHONY: all clean fclean test

all: $(SRV_BIN) $(CLI_BIN)

$(SRV_BIN): $(SRV_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(CLI_BIN): $(CLI_OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

server.o: thpool.h
thpool.o: thpool.h

clean:
	rm -f $(SRV_OBJS) $(CLI_OBJS) $(SRV_BIN) $(CLI_BIN)

fclean: clean
	rm -f /tmp/srv_reg_req /tmp/srv_reg_ack /tmp/client_*_tx /tmp/client_*_rx
	rm -f /dev/shm/sem.srv_reg_sem
	rm -f downloaded_* test_sample.txt

test: all
	@echo "Test file content" > test_sample.txt
	@./$(SRV_BIN) & SRV_PID=$$!; \
	sleep 0.2; \
	./$(CLI_BIN) test_sample.txt & P1=$$!; \
	./$(CLI_BIN) test_sample.txt & P2=$$!; \
	./$(CLI_BIN) test_sample.txt & P3=$$!; \
	wait $$P1 $$P2 $$P3; \
	kill $$SRV_PID 2>/dev/null || true
