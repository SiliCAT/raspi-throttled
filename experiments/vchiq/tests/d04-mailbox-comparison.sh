#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# D04: exact admitted module, temporary load, balanced read-only comparison.
set -euo pipefail
export LC_ALL=C
fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }
[[ $# == 2 && $(id -u) != 0 ]] ||
    fail "usage as ordinary administrator: $0 /path/to/raspi-throttled.ko /path/to/gcmd-minimal"
ko="$(realpath -- "$1")"
bin="$(realpath -- "$2")"
sysfs=/sys/kernel/raspi-throttled/throttled
module=/sys/module/raspi_throttled
verify() {
    local actual rest
    [[ -f "$1" ]] || fail "missing $1"
    read -r actual rest < <(sha256sum -- "$1")
    [[ "$actual" == "$2" ]] || fail "SHA256 mismatch: $1"
    printf '%s sha256=%s\n' "$1" "$actual"
}
echo "===== D04.03 Admission ====="
[[ $(uname -r) == 6.12.121+deb13-arm64 && $(uname -m) == aarch64 ]] ||
    fail "unexpected running kernel"
verify "$ko" 8d4c4abc29ae68ef7efb5390d3def40fb11f7bced041b15ed326376f307e5cd0
verify "$bin" cc8a4e65a0ad0676b7e49042b90f01a7c3a15f4173c5664ac4300437bd009eec
[[ -x "$bin" && ! -e "$module" && ! -e "$sysfs" ]] ||
    fail "binary not executable or reference already present"
[[ -c /dev/vchiq && ! -r /dev/vchiq && ! -w /dev/vchiq ]] ||
    fail "unexpected VCHIQ access boundary"
for p in linux-image-6.12.121+deb13-arm64 linux-headers-6.12.121+deb13-arm64; do
    [[ $(dpkg-query -W -f='${Version}' "$p") == 6.12.121-1 ]] ||
        fail "unexpected package version: $p"
done
expected='6.12.121+deb13-arm64 SMP mod_unload modversions aarch64'
[[ $(/usr/sbin/modinfo -F name "$ko") == raspi_throttled &&
   $(/usr/sbin/modinfo -F vermagic "$ko") == "$expected" &&
   $(/usr/sbin/modinfo -F vermagic vchiq) == "$expected" ]] ||
    fail "module identity/vermagic mismatch"
symvers="/lib/modules/$(uname -r)/build/Module.symvers"
[[ -r "$symvers" ]] || fail "target Module.symvers unavailable"
tmp="$(mktemp -d /tmp/vchiq-d04.XXXXXXXX)"
attempted=0
start="$(date '+%Y-%m-%d %H:%M:%S')"
snapshot() {
    /usr/sbin/lsmod | grep '^vchiq[[:space:]]'
    stat -c '%F %a %u:%g %t:%T' /dev/vchiq
}
finish() {
    local rc="$1"
    trap - EXIT INT TERM HUP
    set +e
    echo "===== D04.06 Temporary module cleanup ====="
    if [[ "$attempted" == 1 && -e "$module" ]]; then
        sudo -n /usr/bin/timeout --kill-after=2s 10s /usr/sbin/rmmod raspi_throttled
        if [[ $? != 0 ]]; then
            echo 'FAIL: normal rmmod failed; do not force unload' >&2
            rc=1
        fi
    fi
    if [[ -e "$module" || -e "$sysfs" ]]; then
        echo 'FAIL: reference module or sysfs remains' >&2
        rc=1
    else
        echo '[PASS] reference module and sysfs absent'
    fi
    snapshot >"$tmp/after"
    if [[ -s "$tmp/before" ]] && diff -u "$tmp/before" "$tmp/after"; then
        echo '[PASS] VCHIQ module/device metadata unchanged'
    else
        rc=1
    fi
    printf 'tainted_after='; cat /proc/sys/kernel/tainted
    sudo -n journalctl -k -b --since "$start" --no-pager || rc=1
    rm -rf -- "$tmp"
    echo "D04_RC=$rc (kernel journal requires manual review)"
    exit "$rc"
}
trap 'finish $?' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
trap 'exit 129' HUP
snapshot | tee "$tmp/before"
printf 'tainted_before='; cat /proc/sys/kernel/tainted
/usr/sbin/modprobe --dump-modversions "$ko" | sort -k2,2 | tee "$tmp/imports"
awk 'NR==FNR{crc[$2]=tolower($1);next}
    NF!=2 || !($2 in crc) || tolower($1)!=crc[$2] || seen[$2]++ {bad=1;next}
    {n++}
    END {printf "host_crc_matches=%d\n",n; exit (bad || n!=16)}' \
    "$symvers" "$tmp/imports" || fail "host module CRC mismatch"
echo '[PASS] all 16 module import CRCs match host'
echo "===== D04.03 Temporary load ====="
attempted=1
sudo -n /usr/bin/timeout --kill-after=2s 10s /usr/sbin/insmod "$ko"
[[ -d "$module" && -r "$sysfs" && $(stat -c %a "$sysfs") == 444 ]] ||
    fail "expected read-only sysfs missing"
/usr/sbin/lsmod | grep '^raspi_throttled[[:space:]]'
echo '[PASS] temporary module loaded and sysfs mode 0444'
echo "===== D04.04 Balanced comparisons ====="
printf 'pair\tpath\tvalue\n' >"$tmp/results"
run_one() {
    local pair="$1" variant="$2" value marker
    echo "===== pair=$pair path=$variant ====="
    if [[ "$variant" == M ]]; then
        /usr/bin/timeout --kill-after=2s 10s cat "$sysfs" >"$tmp/out"
        cat "$tmp/out"
        [[ $(wc -l <"$tmp/out") == 1 ]] || fail "unexpected mailbox output"
        value="$(cat "$tmp/out")"
    else
        sudo -n /usr/bin/timeout --kill-after=2s 10s "$bin" --query >"$tmp/out" 2>&1 ||
            { cat "$tmp/out"; fail "GCMD query failed; no retry"; }
        cat "$tmp/out"
        for marker in '[PASS] GCMD response validated' '[PASS] CLOSED event consumed (legacy reference release)' '[PASS] CLOSE_SERVICE (legacy, no CLOSE_DELIVERED)' '[PASS] SHUTDOWN' '[PASS] completion queue drained (AWAIT_COMPLETION=0)' '[PASS] single-thread GCMD query lifecycle and close'; do
            [[ $(grep -Fxc "$marker" "$tmp/out") == 1 ]] || fail "missing or duplicate $marker"
        done
        [[ $(grep -c '^throttled_value=' "$tmp/out") == 1 ]] ||
            fail "unexpected GCMD output count"
        value="$(sed -n 's/^throttled_value=//p' "$tmp/out")"
    fi
    [[ "$value" =~ ^0x[0-9a-f]{8}$ ]] || fail "invalid full-width value"
    printf '%s\t%s\t%s\n' "$pair" "$variant" "$value" >>"$tmp/results"
    echo "[PASS] pair=$pair path=$variant RC=0"
    sleep 1
}
run_one 1 M
run_one 1 B
run_one 2 B
run_one 2 M
run_one 3 B
run_one 3 M
run_one 4 M
run_one 4 B
echo "===== D04.04 Results ====="
cat "$tmp/results"
awk -F '\t' 'NR>1{if($2=="M")m[$1]=$3;else b[$1]=$3}
    END{for(i=1;i<=4;i++)printf "pair=%d mailbox=%s gcmd=%s %s\n",i,m[i],b[i],(m[i]==b[i]?"MATCH":"DIFFERENT (sequential observations)")}' "$tmp/results"
echo '[PASS] eight reads completed; semantic evidence requires review'
