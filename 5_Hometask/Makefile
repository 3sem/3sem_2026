CC = cc
CFLAGS = -std=gnu17 -O2 -g -Wall -Wextra -Wpedantic -Werror
HEADERS = constants.h signalUtils.h senderFuncs.h receiverFuncs.h

.PHONY: all
all: sender receiver

sender: sender.c senderFuncs.c signalUtils.c $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) sender.c senderFuncs.c signalUtils.c $(LDFLAGS) $(LDLIBS) -o $@

receiver: receiver.c receiverFuncs.c signalUtils.c $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) receiver.c receiverFuncs.c signalUtils.c $(LDFLAGS) $(LDLIBS) -o $@
