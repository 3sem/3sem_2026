CC     ?= cc
CFLAGS ?= -O2 -Wall -Wextra

TARGET = echo_test

all: $(TARGET)

$(TARGET): main.c
	$(CC) $(CFLAGS) main.c -o $@

bench: $(TARGET)
	./bench/run.sh

clean:
	rm -f $(TARGET)
