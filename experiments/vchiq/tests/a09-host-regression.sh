#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# A09: frozen A08 reference, limited host regression; no fault injection.
set -euo pipefail
export LC_ALL=C
fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }
[[ $# == 1 ]] || fail "usage: $0 /path/to/gcmd-reference"
[[ $(id -u) != 0 ]] || fail "run as regular administrator"
bin="$(realpath -- "$1")"
[[ -f "$bin" && -x "$bin" ]] || fail "binary missing or not executable"
expected=cfb79f316f5d310b9ac5e91708d7b542be354d7809cf0ca2c40a8ea294e5f821
actual="$(sha256sum -- "$bin")"
[[ ${actual%% *} == "$expected" ]] || fail "not the frozen A08 binary"
[[ -c /dev/vchiq && ! -r /dev/vchiq && ! -w /dev/vchiq ]] ||
    fail "unexpected device access boundary"
tmp="$(mktemp -d /tmp/vchiq-a09.XXXXXXXX)"
trap 'rm -rf -- "$tmp"' EXIT
snapshot() {
    /usr/sbin/lsmod | grep '^vchiq[[:space:]]'
    stat -c '%F %a %u:%g %t:%T' /dev/vchiq
}
start="$(date '+%Y-%m-%d %H:%M:%S')"
echo "===== A09.01 Frozen input ====="
echo "binary_sha256=$expected"
snapshot | tee "$tmp/before"
echo "===== A09.02 Basic regression ====="
"$bin" --abi
"$bin" --help
rc=0
"$bin" --invalid >"$tmp/out" 2>&1 || rc=$?
[[ $rc == 2 ]] || fail "invalid CLI RC=$rc"
echo "[PASS] invalid CLI RC=2"
rc=0
/usr/bin/timeout --kill-after=2s 10s "$bin" --query >"$tmp/out" 2>&1 || rc=$?
cat "$tmp/out"
[[ $rc == 1 ]] || fail "unprivileged query RC=$rc"
grep -Fxq 'open /dev/vchiq: Permission denied' "$tmp/out" ||
    fail "unexpected access error"
if grep -q '^throttled_value=' "$tmp/out"; then fail "value on denied open"; fi
echo "[PASS] unprivileged query denied; no value"
for mode in probe connect service; do
    echo "--- $mode ---"
    sudo -n /usr/bin/timeout --kill-after=2s 10s "$bin" --"$mode"
    echo "[PASS] $mode RC=0"
done
echo "===== A09.03 Three sequential queries ====="
for round in 1 2 3; do
    echo "--- round $round/3 ---"
    rc=0
    if [[ -x /usr/bin/time ]]; then
        /usr/bin/time -f 'wrapper_elapsed_s=%e wrapper_user_s=%U wrapper_sys_s=%S wrapper_maxrss_KiB=%M' \
            sudo -n /usr/bin/timeout --kill-after=2s 10s "$bin" --query >"$tmp/out" 2>&1 || rc=$?
    else
        { TIMEFORMAT='wrapper_elapsed_s=%R wrapper_user_s=%U wrapper_sys_s=%S'; 
          time sudo -n /usr/bin/timeout --kill-after=2s 10s "$bin" --query; } >"$tmp/out" 2>&1 || rc=$?
    fi
    cat "$tmp/out"
    [[ $rc == 0 ]] || fail "round $round RC=$rc; stop without retry"
    for marker in '[PASS] QUEUE_MESSAGE' '[PASS] DEQUEUE_MESSAGE' '[PASS] GCMD response validated' '[PASS] CLOSED event / CLOSE_DELIVERED' '[PASS] CLOSE_SERVICE' '[PASS] SHUTDOWN' '[PASS] Completion thread joined' '[PASS] GCMD query lifecycle and close'; do
        [[ $(grep -Fxc "$marker" "$tmp/out") == 1 ]] || fail "missing or duplicate $marker"
    done
    [[ $(grep -Ec '^throttled_value=0x[0-9a-f]{8}$' "$tmp/out") == 1 ]] ||
        fail "missing or malformed normalized result"
    [[ $(grep -c '^throttled_value=' "$tmp/out") == 1 ]] ||
        fail "duplicate normalized result"
    echo "[PASS] round $round RC=0"
    sleep 1
done
echo "===== A09.04 Post-test state ====="
sudo -n /usr/bin/timeout --kill-after=2s 10s "$bin" --probe
snapshot | tee "$tmp/after"
diff -u "$tmp/before" "$tmp/after"
echo "[PASS] module/device metadata unchanged"
sudo -n journalctl -k -b --since "$start" --no-pager
echo "[PASS] automated checks; kernel journal requires manual review"
