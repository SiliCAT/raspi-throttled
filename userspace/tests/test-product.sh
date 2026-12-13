#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
export LC_ALL=C
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
fail() {
    cat "$tmp/out" "$tmp/err" >&2
    echo "FAIL: $*" >&2
    exit 1
}
run() {
    scenario="$1"; expected="$2"; marker="$3"
    rc=0
    GCMD_TEST_CASE="$scenario" timeout --kill-after=1s 6s ./test-product >"$tmp/out" 2>"$tmp/err" || rc=$?
    [ "$rc" -eq "$expected" ] || fail "$scenario RC=$rc"
    grep -Fq "$marker" "$tmp/err" || fail "$scenario diagnostic/close marker missing"
    if [ "$expected" -eq 0 ]; then
        printf '%s\n' "$4" >"$tmp/expected"
        cmp "$tmp/expected" "$tmp/out" || fail "$scenario stdout mismatch"
        printf '%s\n' '[MOCK] explicit drain and fd close' >"$tmp/expected"
        cmp "$tmp/expected" "$tmp/err" || fail "$scenario unexpected stderr"
    else
        [ ! -s "$tmp/out" ] || fail "$scenario output on query failure"
    fi
    case "$scenario" in
        queue|dequeue|timeout|parse)
            grep -Fxq '[MOCK] explicit drain and fd close' "$tmp/err" ||
                fail "$scenario did not drain and close"
            ;;
        close_service|shutdown)
            if grep -Fq '[MOCK] explicit drain and fd close' "$tmp/err"; then
                fail "$scenario unexpected drain"
            fi
            ;;
    esac
    echo "[PASS] product $scenario RC=$rc"
}
run zero 0 '[MOCK] explicit drain and fd close' 0x00000000
run nonzero 0 '[MOCK] explicit drain and fd close' 0x00050005
run no_message 0 '[MOCK] explicit drain and fd close' 0x00000000
run opened 0 '[MOCK] explicit drain and fd close' 0x00000000
run open 1 '[MOCK] injected open'
run config 1 '[MOCK] injected config'
run incompatible 1 'FAIL: invalid or incompatible'
run version 1 '[MOCK] injected version'
run connect 1 '[MOCK] injected connect'
run create 1 '[MOCK] injected create'
run queue 1 '[MOCK] injected queue'
run dequeue 1 '[MOCK] injected dequeue'
run timeout 1 'VCHIQ DEQUEUE_MESSAGE: Connection timed out'
run parse 1 'FAIL: invalid GCMD throttled response'
run close_service 1 '[MOCK] injected close_service'
run shutdown 1 '[MOCK] injected shutdown'
run await 1 '[MOCK] injected await'
run bad_count 1 'FAIL: invalid or excessive completion count'
run missing_closed 1 'FAIL: missing CLOSED event'
run duplicate_closed 1 'FAIL: unexpected or duplicate event'
run duplicate_message 1 'FAIL: unexpected or duplicate event'
run after_closed 1 'FAIL: unexpected or duplicate event'
run wrong_cookie 1 'FAIL: unexpected completion payload or cookie'
run header 1 'FAIL: unexpected completion payload or cookie'
run bulk 1 'FAIL: unexpected completion payload or cookie'
run buffer_count 1 'FAIL: unexpected completion payload or cookie'
run unknown 1 'FAIL: unexpected or duplicate event'
run fd_close 1 '[MOCK] injected fd_close'

# No query path or real device allowed for CLI help/invalid arguments.
./test-product --help >"$tmp/out" 2>"$tmp/err"
printf '%s\n' 'Usage: raspi-throttled-query [--help]' >"$tmp/expected"
cmp "$tmp/expected" "$tmp/out" || fail 'help output'
[ ! -s "$tmp/err" ] || fail 'help stderr'
echo '[PASS] product help RC=0'
for arg in --query --invalid; do
    rc=0
    ./test-product "$arg" >"$tmp/out" 2>"$tmp/err" || rc=$?
    [ "$rc" -eq 2 ] && [ ! -s "$tmp/out" ] &&
        grep -Fxq 'Usage: raspi-throttled-query [--help]' "$tmp/err" ||
        fail "invalid $arg"
    echo "[PASS] product invalid $arg RC=2"
done
rc=0
GCMD_TEST_CASE=zero timeout --kill-after=1s 6s ./test-product >/dev/full 2>"$tmp/err" || rc=$?
[ "$rc" -eq 1 ] && grep -Fq 'write stdout:' "$tmp/err" &&
    grep -Fxq '[MOCK] explicit drain and fd close' "$tmp/err" ||
    { cat "$tmp/err" >&2; exit 1; }
echo '[PASS] product stdout write failure RC=1'
echo '[PASS] 32 product lifecycle/CLI/output cases'
