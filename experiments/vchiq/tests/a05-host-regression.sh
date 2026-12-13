#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# D03.A05: bounded sequential regression of the accepted A04 artifact.
set -euo pipefail
export LC_ALL=C
fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }
[[ $# -eq 1 ]] || fail "usage: $0 /path/to/gcmd-reference"
[[ $(id -u) != 0 ]] || fail "run as regular administrator, not root"
bin="$(realpath -- "$1")"
[[ -f "$bin" && -x "$bin" ]] || fail "binary missing or not executable"
expected=8a1deb82b8a91567291a9f0b37cac83437184579b64fdb8f22e6132f35d79d00
actual="$(sha256sum -- "$bin")"
[[ ${actual%% *} == "$expected" ]] || fail "not the accepted Run #4 binary"
[[ -c /dev/vchiq && ! -r /dev/vchiq && ! -w /dev/vchiq ]] ||
    fail "unexpected device access boundary"
tmp="$(mktemp -d /tmp/vchiq-a05.XXXXXXXX)"
trap 'rm -rf -- "$tmp"' EXIT
snapshot() {
    /usr/sbin/lsmod | grep '^vchiq[[:space:]]'
    stat -c '%F %a %u:%g %t:%T' /dev/vchiq
}
echo "===== A05.01 Baseline ====="
echo "binary_sha256=$expected"
start="$(date '+%Y-%m-%d %H:%M:%S')"
snapshot | tee "$tmp/before"
echo "===== A05.02 Safe negative paths ====="
rc=0
"$bin" --invalid >"$tmp/invalid" 2>&1 || rc=$?
cat "$tmp/invalid"
[[ $rc == 2 ]] || fail "invalid CLI RC=$rc"
echo "[PASS] invalid CLI RC=2"
rc=0
/usr/bin/timeout --kill-after=2s 10s "$bin" --service >"$tmp/denied" 2>&1 || rc=$?
cat "$tmp/denied"
[[ $rc == 1 ]] || fail "unprivileged service RC=$rc"
grep -Fxq 'open /dev/vchiq: Permission denied' "$tmp/denied" || fail "unexpected access error"
echo "[PASS] unprivileged open denied"
echo "===== A05.03 Sequential lifecycle ====="
for round in 1 2 3 4 5; do
    echo "--- round $round/5 ---"
    rc=0
    sudo -n /usr/bin/timeout --kill-after=2s 10s "$bin" --service >"$tmp/round" 2>&1 || rc=$?
    cat "$tmp/round"
    [[ $rc == 0 ]] || fail "round $round RC=$rc; stop without retry"
    grep -Eq '^\[PASS\] CREATE_SERVICE GCMD handle=0x[0-9a-f]{8}$' "$tmp/round" || fail "missing service open"
    for marker in '[PASS] LIB_VERSION' '[PASS] CONNECT' '[PASS] CLOSED event / CLOSE_DELIVERED' '[PASS] CLOSE_SERVICE' '[PASS] SHUTDOWN' '[PASS] Completion thread joined' '[PASS] GCMD service lifecycle and close'; do
        [[ $(grep -Fxc "$marker" "$tmp/round") == 1 ]] || fail "missing or duplicate $marker"
    done
    echo "[PASS] round $round RC=0"
    sleep 1
done
echo "===== A05.04 Post-test probe ====="
sudo -n /usr/bin/timeout --kill-after=2s 10s "$bin" --probe
echo "===== A05.05 Post-test state ====="
snapshot | tee "$tmp/after"
diff -u "$tmp/before" "$tmp/after"
echo "[PASS] module/device metadata unchanged"
sudo -n journalctl -k -b --since "$start" --no-pager
echo "[PASS] automated checks; kernel journal requires manual review"
