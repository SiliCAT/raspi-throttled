#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# B06: frozen B05 client, limited host regression; no fault injection.
set -euo pipefail
export LC_ALL=C
fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }
[[ $# == 1 ]] || fail "usage: $0 /path/to/gcmd-minimal"
[[ $(id -u) != 0 ]] || fail "run as regular administrator"
bin="$(realpath -- "$1")"
[[ -f "$bin" && -x "$bin" ]] || fail "binary missing or not executable"
expected=cc8a4e65a0ad0676b7e49042b90f01a7c3a15f4173c5664ac4300437bd009eec
actual="$(sha256sum -- "$bin")"
[[ ${actual%% *} == "$expected" ]] || fail "not the frozen B05 binary"
[[ -c /dev/vchiq && ! -r /dev/vchiq && ! -w /dev/vchiq ]] ||
    fail "unexpected device access boundary"
tmp="$(mktemp -d /tmp/vchiq-b06.XXXXXXXX)"
trap 'rm -rf -- "$tmp"' EXIT
snapshot() {
    /usr/sbin/lsmod | grep '^vchiq[[:space:]]'
    stat -c '%F %a %u:%g %t:%T' /dev/vchiq
}
start="$(date '+%Y-%m-%d %H:%M:%S')"
echo "===== B06.01 Frozen input ====="
echo "binary_sha256=$expected"
snapshot | tee "$tmp/before"
echo "===== B06.02 Basic regression ====="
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
echo "===== B06.03 Three sequential queries ====="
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
    for marker in '[PASS] QUEUE_MESSAGE' '[PASS] DEQUEUE_MESSAGE' '[PASS] GCMD response validated' '[PASS] CLOSED event consumed (legacy reference release)' '[PASS] CLOSE_SERVICE (legacy, no CLOSE_DELIVERED)' '[PASS] SHUTDOWN' '[PASS] completion queue drained (AWAIT_COMPLETION=0)' '[PASS] single-thread GCMD query lifecycle and close'; do
        [[ $(grep -Fxc "$marker" "$tmp/out") == 1 ]] || fail "missing or duplicate $marker"
    done
    [[ $(grep -Ec '^throttled_value=0x[0-9a-f]{8}$' "$tmp/out") == 1 ]] ||
        fail "missing or malformed normalized result"
    [[ $(grep -c '^throttled_value=' "$tmp/out") == 1 ]] ||
        fail "duplicate normalized result"
    echo "[PASS] round $round RC=0"
    sleep 1
done
echo "===== B06.04 Post-test state ====="
sudo -n /usr/bin/timeout --kill-after=2s 10s "$bin" --probe
snapshot | tee "$tmp/after"
diff -u "$tmp/before" "$tmp/after"
echo "[PASS] module/device metadata unchanged"
sudo -n journalctl -k -b --since "$start" --no-pager
echo "[PASS] automated checks; kernel journal requires manual review"
