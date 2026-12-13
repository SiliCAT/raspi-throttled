# SPDX-License-Identifier: GPL-2.0-only
CC = gcc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic
CPPFLAGS = -I../experiments/vchiq
LDFLAGS = -static
SHARED = ../experiments/vchiq
HEADERS = $(SHARED)/vchiq_abi.h $(SHARED)/gcmd-response.h $(SHARED)/gcmd-receive.h

.PHONY: all check clean
all: raspi-throttled-query

raspi-throttled-query: raspi-throttled-query.c $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ raspi-throttled-query.c

test-product: raspi-throttled-query.c $(HEADERS) tests/mock-product.c $(SHARED)/tests/mock-minimal-vchiq.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -Wl,--wrap=open,--wrap=ioctl,--wrap=close -o $@ raspi-throttled-query.c tests/mock-product.c

check: raspi-throttled-query test-product
	sh tests/test-product.sh

clean:
	rm -f raspi-throttled-query test-product
