#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
export LC_ALL=C
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
run() {
    scenario="$1"; mode="$2"; expected="$3"; marker="$4"
    rc=0
    GCMD_TEST_CASE="$scenario" timeout --kill-after=1s 6s ./test-minimal-lifecycle "$mode" >"$tmp/out" 2>&1 || rc=$?
    if [ "$rc" -ne "$expected" ] || ! grep -Fq "$marker" "$tmp/out"; then
        cat "$tmp/out"
        echo "FAIL: $scenario unexpected RC=$rc or missing marker" >&2
        exit 1
    fi
    if [ "$expected" -eq 0 ] && [ "$mode" = "--query" ]; then
        [ "$(grep -c '^throttled_value=' "$tmp/out")" -eq 1 ]
        [ "$(tail -n 1 "$tmp/out")" = "throttled_value=$5" ]
        grep -Fxq '[MOCK] explicit drain and fd close' "$tmp/out"
    else
        if grep -q '^throttled_value=' "$tmp/out"; then
            cat "$tmp/out"
            echo "FAIL: $scenario published unexpected value" >&2
            exit 1
        fi
    fi
    if [ "$scenario" = queue ] || [ "$scenario" = dequeue ] ||
       [ "$scenario" = timeout ] || [ "$scenario" = parse ]; then
        grep -Fxq '[MOCK] explicit drain and fd close' "$tmp/out"
    fi
    if [ "$scenario" = close_service ] || [ "$scenario" = shutdown ]; then
        if grep -q 'completion queue drained' "$tmp/out"; then exit 1; fi
    fi
    echo "[PASS] minimal $scenario RC=$rc"
}
run zero --query 0 'completion_events=2 opened=0 closed=1 messages=1' 0x00000000
run nonzero --query 0 'completion_events=2 opened=0 closed=1 messages=1' 0x00050005
run no_message --query 0 'completion_events=1 opened=0 closed=1 messages=0' 0x00000000
run opened --query 0 'completion_events=3 opened=1 closed=1 messages=1' 0x00000000
run service --service 0 'completion_events=1 opened=0 closed=1 messages=0'
run open --query 1 '[MOCK] injected open'
run config --query 1 '[MOCK] injected config'
run incompatible --query 1 'FAIL: invalid or incompatible'
run version --query 1 '[MOCK] injected version'
run connect --query 1 '[MOCK] injected connect'
run create --query 1 '[MOCK] injected create'
run queue --query 1 '[MOCK] injected queue'
run dequeue --query 1 '[MOCK] injected dequeue'
run timeout --query 1 'VCHIQ DEQUEUE_MESSAGE: Connection timed out'
run parse --query 1 'FAIL: invalid GCMD throttled response'
run close_service --query 1 '[MOCK] injected close_service'
run shutdown --query 1 '[MOCK] injected shutdown'
run await --query 1 '[MOCK] injected await'
run bad_count --query 1 'FAIL: invalid or excessive completion count'
run missing_closed --query 1 'FAIL: missing CLOSED event'
run duplicate_closed --query 1 'FAIL: unexpected or duplicate event'
run duplicate_message --query 1 'FAIL: unexpected or duplicate event'
run after_closed --query 1 'FAIL: unexpected or duplicate event'
run service_message --service 1 'FAIL: unexpected or duplicate event'
run wrong_cookie --query 1 'FAIL: unexpected completion payload or cookie'
run header --query 1 'FAIL: unexpected completion payload or cookie'
run bulk --query 1 'FAIL: unexpected completion payload or cookie'
run buffer_count --query 1 'FAIL: unexpected completion payload or cookie'
run unknown --query 1 'FAIL: unexpected or duplicate event'
run fd_close --query 1 '[MOCK] injected fd_close'
echo '[PASS] 30 minimal lifecycle/output cases'
