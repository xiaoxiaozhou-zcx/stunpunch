# stunpunchd - local build (cross-build handled by the OpenWrt package Makefile)
CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -std=gnu99
OBJS     = main.o stun.o config.o

all: stunpunchd

stunpunchd: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c stun.h config.h
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) stunpunchd

.PHONY: all clean
