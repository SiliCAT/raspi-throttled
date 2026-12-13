# SPDX-License-Identifier: GPL-2.0-only
CC = gcc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -pthread
LDFLAGS = -static

.PHONY: all check clean check-minimal
all: gcmd-reference gcmd-minimal

gcmd-reference: gcmd-reference.c vchiq_abi.h gcmd-response.h gcmd-receive.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ gcmd-reference.c

test-response: tests/test-response.c gcmd-response.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ tests/test-response.c

test-receive: tests/test-receive.c gcmd-receive.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ tests/test-receive.c

test-lifecycle: gcmd-reference.c vchiq_abi.h gcmd-response.h gcmd-receive.h tests/mock-vchiq.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -Wl,--wrap=open,--wrap=ioctl,--wrap=close,--wrap=pthread_create,--wrap=pthread_join -o $@ gcmd-reference.c tests/mock-vchiq.c

check: gcmd-reference test-response test-receive test-lifecycle
	sh tests/test-lifecycle.sh
	./test-receive
	./test-response
	./gcmd-reference --abi > abi.txt
	diff -u tests/expected-abi.txt abi.txt
	./gcmd-reference --help
	@rc=0; ./gcmd-reference --invalid >/dev/null 2>&1 || rc=$$?; test "$$rc" -eq 2

# B03: same compiler/static link policy; no explicit pthread flag.
gcmd-minimal: gcmd-minimal.c vchiq_abi.h gcmd-response.h gcmd-receive.h
	$(CC) $(CPPFLAGS) $(filter-out -pthread,$(CFLAGS)) $(LDFLAGS) -o $@ gcmd-minimal.c

test-minimal-lifecycle: gcmd-minimal.c vchiq_abi.h gcmd-response.h gcmd-receive.h tests/mock-minimal-vchiq.c
	$(CC) $(CPPFLAGS) $(filter-out -pthread,$(CFLAGS)) $(LDFLAGS) -Wl,--wrap=open,--wrap=ioctl,--wrap=close -o $@ gcmd-minimal.c tests/mock-minimal-vchiq.c

check-minimal: gcmd-minimal test-minimal-lifecycle
	sh tests/test-minimal-lifecycle.sh
	./gcmd-minimal --abi > minimal-abi.txt
	diff -u tests/expected-minimal-abi.txt minimal-abi.txt
	./gcmd-minimal --help
	@rc=0; ./gcmd-minimal --invalid >/dev/null 2>&1 || rc=$$?; test "$$rc" -eq 2
	@rc=0; ./gcmd-minimal --query extra >/dev/null 2>&1 || rc=$$?; test "$$rc" -eq 2

clean:
	rm -f gcmd-reference abi.txt test-response test-receive test-lifecycle gcmd-minimal minimal-abi.txt test-minimal-lifecycle
