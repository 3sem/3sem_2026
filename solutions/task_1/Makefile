CC     ?= cc
CFLAGS ?= -O2 -Wall -Wextra

TARGET = terminal

all: $(TARGET)

$(TARGET): main.c
	$(CC) $(CFLAGS) main.c -o $@

demo: $(TARGET)
	printf '%s\n' \
		'env | grep PATH | wc -l' \
		'ls /nonexistent' \
		'nosuchcommand' \
		| ./$(TARGET)

clean:
	rm -f $(TARGET)
