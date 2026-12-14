# Host unit tests for max1704x.c: the I2C bus is replaced by a mock MAX1704X
# register file (see test_max1704x.c). Run with `make -C test/host`.

CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -g -O0
CPPFLAGS += -Istubs -I../..

all: test

test_max1704x: test_max1704x.c ../../max1704x.c ../../max1704x.h $(wildcard stubs/*.h)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ test_max1704x.c ../../max1704x.c

test: test_max1704x
	./test_max1704x

clean:
	rm -f test_max1704x

.PHONY: all test clean
