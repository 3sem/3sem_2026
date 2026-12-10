CC = cc
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -Iheaders
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic -Werror
LDLIBS += -pthread -lm
PYTHON ?= python3

ifeq ($(shell uname -s),Linux)
LDLIBS += -lrt
endif

PROGRAMS = program_a program_b
OBJECTS = build/common.o build/program_a.o build/program_b.o

.PHONY: all clean test benchmark
all: $(PROGRAMS)

program_a: build/program_a.o build/common.o
program_b: build/program_b.o build/common.o

$(PROGRAMS):
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

build/%.o: sources/%.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread -MMD -MP -c $< -o $@

build:
	mkdir -p $@

test: all
	$(PYTHON) scripts/test_solution.py

benchmark: all
	$(PYTHON) scripts/benchmark.py

clean:
	$(RM) -r build $(PROGRAMS)

-include $(OBJECTS:.o=.d)
