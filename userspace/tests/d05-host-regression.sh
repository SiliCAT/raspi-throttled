#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# D05 initial host acceptance; no installation, no collector changes.
set -euo pipefail
export LC_ALL=C
fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }
[[ $# == 2 && $(id -u) != 0 ]] ||
    fail "usage as regular administrator: $0 /path/to/raspi-throttled-query /path/to/gcmd-minimal"
product="$(realpath -- "$1")"
reference="$(realpath -- "$2")"
verify() {
    local bin="$1" expected="$2" actual
    [[ -f "$bin" && -x "$bin" ]] || fail "missing executable: $bin"
    actual="$(sha256sum -- "$bin")"
    [[ "${actual%% *}" == "$expected" ]] || fail "unexpected SHA256: $bin"
    printf '%s bytes=%s sha256=%s\n' "$bin" "$(stat -c %s "$bin")" "$expected"
}
echo '===== D05.02.01 Frozen inputs ====='
verify "$product" f4982f95d44f24e80345cc62ebbf61cd461e71b7c685e4757bd8f112ccddc2db
verify "$reference" cc8a4e65a0ad0676b7e49042b90f01a7c3a15f4173c5664ac4300437bd009eec
[[ $(uname -m) == aarch64 ]] || fail "unexpected architecture"
[[ -c /dev/vchiq && ! -r /dev/vchiq && ! -w /dev/vchiq ]] ||
    fail "unexpected device access boundary"
tmp="$(mktemp -d /tmp/vchiq-d05.XXXXXXXX)"
trap 'rm -rf -- "$tmp"' EXIT
snapshot() {
    /usr/sbin/lsmod | grep '^vchiq[[:space:]]'
    stat -c '%F %a %u:%g %t:%T' /dev/vchiq
    printf 'taint='; cat /proc/sys/kernel/tainted
    if [[ -e /sys/module/raspi_throttled || -e /sys/kernel/raspi-throttled/throttled ]]; then
        echo 'mailbox_reference=present'
    else
        echo 'mailbox_reference=absent'
    fi
}
start="$(date '+%Y-%m-%d %H:%M:%S')"
uname -r
snapshot | tee "$tmp/before"
echo '===== D05.02.02 CLI/access contract ====='
"$product" --help >"$tmp/out" 2>"$tmp/err"
printf '%s\n' 'Usage: raspi-throttled-query [--help]' >"$tmp/expected"
cmp "$tmp/expected" "$tmp/out" && [[ ! -s "$tmp/err" ]] ||
    fail 'help output'
cat "$tmp/out"
echo '[PASS] help RC=0, stderr empty'
for arg in --query --invalid; do
    rc=0
    "$product" "$arg" >"$tmp/out" 2>"$tmp/err" || rc=$?
    [[ $rc == 2 && ! -s "$tmp/out" ]] &&
        cmp "$tmp/expected" "$tmp/err" || fail "invalid CLI $arg"
    echo "[PASS] $arg RC=2, stdout empty"
done
rc=0
/usr/bin/timeout --kill-after=2s 10s "$product" >"$tmp/out" 2>"$tmp/err" || rc=$?
cat "$tmp/err"
[[ $rc == 1 && ! -s "$tmp/out" ]] &&
    grep -Fxq 'open /dev/vchiq: Permission denied' "$tmp/err" ||
    fail "unprivileged query contract RC=$rc"
echo '[PASS] unprivileged query RC=1, stdout empty'
echo '===== D05.02.03 Product/reference pairs ====='
printf 'pair\tpath\tvalue\n' >"$tmp/results"
run_one() {
    local pair="$1" variant="$2" rc=0 value marker
    echo "--- pair=$pair path=$variant ---"
    if [[ "$variant" == P ]]; then
        sudo -n /usr/bin/timeout --kill-after=2s 10s "$product" >"$tmp/out" 2>"$tmp/err" || rc=$?
        cat "$tmp/out"
        cat "$tmp/err" >&2
        [[ $rc == 0 && ! -s "$tmp/err" ]] || fail "product RC=$rc or unexpected stderr"
        [[ $(wc -c <"$tmp/out") == 11 ]] || fail "product stdout length"
        value="$(cat "$tmp/out")"
        [[ "$value" =~ ^0x[0-9a-f]{8}$ ]] || fail "product stdout format"
        printf '%s\n' "$value" >"$tmp/expected"
        cmp "$tmp/expected" "$tmp/out" || fail "product stdout byte mismatch"
        echo '[PASS] exact 11-byte stdout, empty stderr'
    else
        sudo -n /usr/bin/timeout --kill-after=2s 10s "$reference" --query >"$tmp/out" 2>"$tmp/err" || rc=$?
        cat "$tmp/out"
        cat "$tmp/err" >&2
        [[ $rc == 0 && ! -s "$tmp/err" ]] || fail "reference RC=$rc or unexpected stderr"
        for marker in '[PASS] GCMD response validated' '[PASS] CLOSED event consumed (legacy reference release)' '[PASS] CLOSE_SERVICE (legacy, no CLOSE_DELIVERED)' '[PASS] SHUTDOWN' '[PASS] completion queue drained (AWAIT_COMPLETION=0)' '[PASS] single-thread GCMD query lifecycle and close'; do
            [[ $(grep -Fxc "$marker" "$tmp/out") == 1 ]] || fail "missing or duplicate marker: $marker"
        done
        [[ $(grep -c '^throttled_value=' "$tmp/out") == 1 ]] ||
            fail "reference value count"
        value="$(sed -n 's/^throttled_value=//p' "$tmp/out")"
        [[ "$value" =~ ^0x[0-9a-f]{8}$ ]] || fail "reference value format"
    fi
    printf '%s\t%s\t%s\n' "$pair" "$variant" "$value" >>"$tmp/results"
    echo "[PASS] pair=$pair path=$variant RC=0"
    sleep 1
}
run_one 1 P
run_one 1 B
run_one 2 B
run_one 2 P
run_one 3 P
run_one 3 B
echo '===== D05.02.04 Results ====='
cat "$tmp/results"
awk -F '\t' 'NR>1{if($2=="P")p[$1]=$3;else b[$1]=$3}
    END{for(i=1;i<=3;i++)printf "pair=%d product=%s reference=%s %s\n",i,p[i],b[i],(p[i]==b[i]?"MATCH":"DIFFERENT (sequential observations)")}' "$tmp/results"
echo '===== D05.02.05 Post-test state ====='
sudo -n /usr/bin/timeout --kill-after=2s 10s "$reference" --probe
snapshot | tee "$tmp/after"
diff -u "$tmp/before" "$tmp/after"
echo '[PASS] module/device/taint metadata unchanged'
sudo -n journalctl -k -b --since "$start" --no-pager
echo '[PASS] automated host checks; kernel journal requires manual review'
