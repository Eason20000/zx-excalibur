CC ?= cc
AR ?= ar
CFLAGS ?= -O2 -g -Wall -Wextra -Werror -std=c11 -D_GNU_SOURCE -Iinclude
LDFLAGS ?=

SRCS := src/ioctl.c src/ctx.c src/bo.c src/resource.c src/submit.c src/cmd.c
OBJS := $(SRCS:.c=.o)

all: libzx6k.a tests/m0_probe tests/m0_patch tests/m1_replay tests/m1_seq

libzx6k.a: $(OBJS)
	$(AR) rcs $@ $^

tests/m0_probe: tests/m0_probe.c libzx6k.a
	$(CC) $(CFLAGS) $< -o $@ libzx6k.a $(LDFLAGS)

tests/m0_patch: tests/m0_patch.c libzx6k.a
	$(CC) $(CFLAGS) $< -o $@ libzx6k.a $(LDFLAGS)

tests/m1_replay: tests/m1_replay.c libzx6k.a
	$(CC) $(CFLAGS) $< -o $@ libzx6k.a $(LDFLAGS)

tests/m1_seq: tests/m1_seq.c libzx6k.a
	$(CC) $(CFLAGS) $< -o $@ libzx6k.a $(LDFLAGS)

clean:
	rm -f $(OBJS) libzx6k.a tests/m0_probe tests/m0_patch tests/m1_replay tests/m1_seq

.PHONY: all clean
