#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# B07: same-session, counterbalanced, bounded comparison of frozen A and B.
set -euo pipefail
export LC_ALL=C
fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }
[[ $# == 2 ]] || fail "usage: $0 /path/to/gcmd-reference /path/to/gcmd-minimal"
[[ $(id -u) != 0 ]] || fail "run as regular administrator"
A="$(realpath -- "$1")"
B="$(realpath -- "$2")"
verify() {
    local bin="$1" expected="$2" actual
    [[ -f "$bin" && -x "$bin" ]] || fail "missing executable $bin"
    actual="$(sha256sum -- "$bin")"
    [[ "${actual%% *}" == "$expected" ]] || fail "unexpected SHA256: $bin"
    printf '%s bytes=%s sha256=%s\n' "$bin" "$(stat -c %s "$bin")" "$expected"
}
echo "===== B07.01 Frozen inputs ====="
verify "$A" cfb79f316f5d310b9ac5e91708d7b542be354d7809cf0ca2c40a8ea294e5f821
verify "$B" cc8a4e65a0ad0676b7e49042b90f01a7c3a15f4173c5664ac4300437bd009eec
[[ -c /dev/vchiq && ! -r /dev/vchiq && ! -w /dev/vchiq ]] ||
    fail "unexpected device access boundary"
tmp="$(mktemp -d /tmp/vchiq-b07.XXXXXXXX)"
trap 'rm -rf -- "$tmp"' EXIT
snapshot() {
    /usr/sbin/lsmod | grep '^vchiq[[:space:]]'
    stat -c '%F %a %u:%g %t:%T' /dev/vchiq
}
start="$(date '+%Y-%m-%d %H:%M:%S')"
uname -r
snapshot | tee "$tmp/before"
printf 'load_before='; cat /proc/loadavg
if [[ -x /usr/bin/time ]]; then
    echo "program_metrics=GNU time (inside sudo/timeout; target command only)"
    measure_program=1
else
    echo "program_metrics=unavailable; Bash wrapper timing only"
    measure_program=0
fi
printf 'pair\tvariant\tvalue\twall_s\tuser_s\tsys_s\tprogram_wall_s\tprogram_user_s\tprogram_sys_s\tprogram_maxrss_KiB\n' >"$tmp/results"
run_one() {
    local pair="$1" variant="$2" bin rc=0 marker value wall user sys pwall puser psys rss
    local -a cmd=(/usr/bin/timeout --kill-after=2s 10s)
    local -a markers=('[PASS] QUEUE_MESSAGE' '[PASS] DEQUEUE_MESSAGE' '[PASS] GCMD response validated' '[PASS] SHUTDOWN')
    if [[ "$variant" == A ]]; then
        bin="$A"
        markers+=('[PASS] CLOSED event / CLOSE_DELIVERED' '[PASS] CLOSE_SERVICE' '[PASS] Completion thread joined' '[PASS] GCMD query lifecycle and close')
    else
        bin="$B"
        markers+=('[PASS] CLOSED event consumed (legacy reference release)' '[PASS] CLOSE_SERVICE (legacy, no CLOSE_DELIVERED)' '[PASS] completion queue drained (AWAIT_COMPLETION=0)' '[PASS] single-thread GCMD query lifecycle and close')
    fi
    if [[ $measure_program == 1 ]]; then
        cmd+=(/usr/bin/time -f 'program_metrics %e %U %S %M')
    fi
    cmd+=("$bin" --query)
    echo "===== B07 pair=$pair variant=$variant ====="
    TIMEFORMAT='wrapper_metrics %R %U %S'
    { time sudo -n "${cmd[@]}"; } >"$tmp/out" 2>&1 || rc=$?
    cat "$tmp/out"
    [[ $rc == 0 ]] || fail "$variant RC=$rc; stop without retry"
    for marker in "${markers[@]}"; do
        [[ $(grep -Fxc "$marker" "$tmp/out") == 1 ]] || fail "missing or duplicate $marker"
    done
    [[ $(grep -Ec '^throttled_value=0x[0-9a-f]{8}$' "$tmp/out") == 1 &&
       $(grep -c '^throttled_value=' "$tmp/out") == 1 ]] ||
       fail "missing or malformed normalized result"
    value="$(sed -n 's/^throttled_value=//p' "$tmp/out")"
    [[ $(grep -c '^wrapper_metrics ' "$tmp/out") == 1 ]] || fail "missing wrapper timing"
    read -r wall user sys < <(sed -n 's/^wrapper_metrics //p' "$tmp/out")
    pwall=NA; puser=NA; psys=NA; rss=NA
    if [[ $measure_program == 1 ]]; then
        [[ $(grep -c '^program_metrics ' "$tmp/out") == 1 ]] || fail "missing program timing"
        read -r pwall puser psys rss < <(sed -n 's/^program_metrics //p' "$tmp/out")
    fi
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' \
        "$pair" "$variant" "$value" "$wall" "$user" "$sys" "$pwall" "$puser" "$psys" "$rss" >>"$tmp/results"
    echo "[PASS] pair=$pair variant=$variant RC=0"
    sleep 1
}
echo "===== B07.02 Counterbalanced A/B ====="
run_one 1 A
run_one 1 B
run_one 2 B
run_one 2 A
run_one 3 B
run_one 3 A
run_one 4 A
run_one 4 B
echo "===== B07.03 Measurements ====="
cat "$tmp/results"
awk -F '\t' 'NR>1 {
    k=$2; n[k]++; wall[k]+=$4; cpu[k]+=$5+$6;
    if($7!="NA"){pwall[k]+=$7; pcpu[k]+=$8+$9; rss[k]+=$10; pn[k]++}
    if(k=="A"){a[$1]=$3}else{b[$1]=$3}
}
END {
    for(i=1;i<=2;i++){
        k=(i==1?"A":"B")
        printf "%s n=%d mean_wrapper_wall_ms=%.3f mean_wrapper_cpu_ms=%.3f\n",k,n[k],1000*wall[k]/n[k],1000*cpu[k]/n[k]
        if(pn[k]) printf "%s mean_program_wall_ms=%.3f mean_program_cpu_ms=%.3f mean_program_maxrss_KiB=%.1f\n",k,1000*pwall[k]/pn[k],1000*pcpu[k]/pn[k],rss[k]/pn[k]
    }
    for(i=1;i<=4;i++) printf "pair=%d A=%s B=%s %s\n",i,a[i],b[i],(a[i]==b[i]?"MATCH":"DIFFERENT (sequential observations)")
}' "$tmp/results"
echo "===== B07.04 Post-test state ====="
printf 'load_after='; cat /proc/loadavg
sudo -n /usr/bin/timeout --kill-after=2s 10s "$A" --probe
sudo -n /usr/bin/timeout --kill-after=2s 10s "$B" --probe
snapshot | tee "$tmp/after"
diff -u "$tmp/before" "$tmp/after"
echo "[PASS] module/device metadata unchanged"
sudo -n journalctl -k -b --since "$start" --no-pager
echo "[PASS] automated comparison complete; journal requires manual review"
