# SPDX-License-Identifier: GPL-2.0-only
CC = gcc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -pthread
LDFLAGS = -static

.PHONY: all check clean
all: gcmd-reference

gcmd-reference: gcmd-reference.c vchiq_abi.h gcmd-response.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ gcmd-reference.c

test-response: tests/test-response.c gcmd-response.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ tests/test-response.c

check: gcmd-reference test-response
	./test-response
	./gcmd-reference --abi > abi.txt
	diff -u tests/expected-abi.txt abi.txt
	./gcmd-reference --help
	@rc=0; ./gcmd-reference --invalid >/dev/null 2>&1 || rc=$$?; test "$$rc" -eq 2

clean:
	rm -f gcmd-reference abi.txt test-response
