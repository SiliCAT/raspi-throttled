#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Shared deployment helpers; source only from a trusted checkout or artifact.
set -euo pipefail
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
export LC_ALL=C
MOD=raspi_throttled
ATTR=/sys/kernel/raspi-throttled/throttled
KVER=$(uname -r)
DEST="/lib/modules/$KVER/extra/raspi-throttled.ko"
CONF=/etc/modules-load.d/raspi-throttled.conf
CONF_TEXT=$'# Managed by raspi-throttled\nraspi_throttled'

die() { printf '[FAIL] %s\n' "$*" >&2; exit 1; }
info() { printf '[INFO] %s\n' "$*"; }
root_lock() {
    (( EUID == 0 )) || die 'Run with sudo.'
    exec 9>/run/lock/raspi-throttled.lock
    flock -x 9
}
loaded() { [[ -d /sys/module/$MOD ]]; }
exists() { [[ -e "$1" || -L "$1" ]]; }
check_config() {
    if exists "$CONF"; then
        [[ -f "$CONF" && ! -L "$CONF" ]] || die "Unexpected config: $CONF"
        cmp -s "$CONF" <(printf '%s\n' "$CONF_TEXT") ||
            die "Refusing to modify unmanaged config: $CONF"
    fi
}
check_module() {
    [[ -f "$1" && ! -L "$1" ]] || die "Not a regular module: $1"
    [[ $(modinfo -F name "$1") == "$MOD" ]] || die "Unexpected module name: $1"
    [[ $(modinfo -F license "$1") == 'GPL v2' ]] || die "Unexpected license: $1"
    [[ $(modinfo -F description "$1") == 'Read-only Raspberry Pi firmware throttling status' ]] ||
        die "Unexpected module description: $1"
}
check_resolution() {
    local path
    path=$(modinfo -k "$KVER" -n "$MOD" 2>/dev/null) || die 'Module not indexed'
    [[ $(realpath -e "$path") == "$(realpath -e "$DEST")" ]] ||
        die "Module resolves to unexpected path: $path"
}
check_live() {
    local value
    loaded || die 'Module is not loaded'
    [[ -f "$ATTR" && $(stat -c '%a' "$ATTR") == 444 ]] ||
        die 'Missing or incorrect sysfs interface'
    value=$(cat "$ATTR") || die 'Firmware query failed'
    [[ "$value" =~ ^0x[0-9a-f]{8}$ ]] || die "Invalid response: $value"
    printf '[OK] %s = %s\n' "$ATTR" "$value"
}
check_target() {
    local ko=$1 pkgver=$2 ref expected actual symvers
    [[ $(uname -m) == aarch64 && $(dpkg --print-architecture) == arm64 ]] ||
        die 'Target must be Debian arm64'
    [[ $(dpkg-query -W -f='${db:Status-Status} ${Version}' "linux-image-$KVER") == "installed $pkgver" ]] ||
        die 'Exact target Debian image package is not installed'
    check_module "$ko"
    ref=$(find "/lib/modules/$KVER/kernel" -type f \( -name '*.ko' -o -name '*.ko.xz' -o -name '*.ko.zst' -o -name '*.ko.gz' \) -print -quit)
    [[ -n "$ref" ]] || die 'No reference kernel module'
    expected=$(modinfo -F vermagic "$ref")
    actual=$(modinfo -F vermagic "$ko")
    [[ -n "$expected" && "$actual" == "$expected" && "$actual" == "$KVER "* ]] ||
        die 'Full vermagic mismatch'
    symvers="/lib/modules/$KVER/build/Module.symvers"
    if [[ -s "$symvers" ]]; then
        modprobe --dump-modversions "$ko" | awk '
          NR==FNR { crc[$2]=tolower($1); next }
          NF!=2 || !($2 in crc) || tolower($1)!=crc[$2] { bad=1; next }
          { seen[$2]=1; n++ }
          END {
            split("module_layout rpi_firmware_property_list rpi_firmware_put rpi_firmware_find_node rpi_firmware_get", r, " ")
            for (i in r) if (!(r[i] in seen)) bad=1
            if (bad || !n) exit 1
            print "[OK] Local versioned references:", n
          }' "$symvers" - || die 'Local symbol CRC mismatch'
    else
        info 'Local headers absent; relying on CI CRC checks and kernel loader enforcement.'
    fi
}
