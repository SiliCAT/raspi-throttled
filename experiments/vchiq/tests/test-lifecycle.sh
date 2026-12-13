#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
export LC_ALL=C
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
run() {
    rc=0
    GCMD_TEST_CASE="$1" timeout --kill-after=1s 6s ./test-lifecycle --query >"$tmp/out" 2>&1 || rc=$?
    if [ "$rc" -ne "$2" ]; then
        cat "$tmp/out"
        echo "FAIL: $1 unexpected RC=$rc" >&2
        exit 1
    fi
    if [ "$2" -eq 0 ]; then
        [ "$(grep -c '^throttled_value=' "$tmp/out")" -eq 1 ]
        [ "$(tail -n 1 "$tmp/out")" = "throttled_value=$3" ]
        grep -Fxq '[PASS] GCMD query lifecycle and close' "$tmp/out"
    else
        if grep -q '^throttled_value=' "$tmp/out"; then
            cat "$tmp/out"
            echo "FAIL: $1 published value on failure" >&2
            exit 1
        fi
        grep -Fq "$3" "$tmp/out" || { cat "$tmp/out"; exit 1; }
        # The main thread may _Exit before the worker prints perror.
        if [ "$#" -eq 4 ]; then
            grep -Fxq "$4" "$tmp/out" || { cat "$tmp/out"; exit 1; }
        fi
    fi
    echo "[PASS] lifecycle $1 RC=$rc"
}
run zero 0 0x00000000
run nonzero 0 0x00050005
run open 1 'open /dev/vchiq:'
run config 1 'VCHIQ GET_CONFIG:'
run version 1 'VCHIQ LIB_VERSION:'
run connect 1 'VCHIQ CONNECT:'
run create 1 'VCHIQ CREATE_SERVICE GCMD:'
run thread_create 1 'FAIL: pthread_create:'
run queue 1 'VCHIQ QUEUE_MESSAGE:'
run dequeue 1 'VCHIQ DEQUEUE_MESSAGE:'
run timeout 1 'VCHIQ DEQUEUE_MESSAGE: Connection timed out'
run parse 1 'FAIL: invalid GCMD throttled response'
run await 1 'FAIL: CLOSE_SERVICE:' '[MOCK] injected AWAIT_COMPLETION EIO'
run ack 1 'FAIL: CLOSE_SERVICE:' '[MOCK] injected CLOSE_DELIVERED EIO'
run close_service 1 'FAIL: CLOSE_SERVICE:'
run shutdown 1 'FAIL: SHUTDOWN:'
run thread_join 1 'FAIL: pthread_join:'
run fd_close 1 'close /dev/vchiq:'
echo '[PASS] 18 lifecycle/output cases'
