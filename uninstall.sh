#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
HERE=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
source "$HERE/lib/deploy-common.sh"
[[ $# == 0 ]] || die 'Usage: sudo bash uninstall.sh'
root_lock
check_config
if exists "$DEST"; then
    check_module "$DEST"
    if prior=$(modinfo -k "$KVER" -n "$MOD" 2>/dev/null); then
        [[ $(realpath -e "$prior") == "$(realpath -e "$DEST")" ]] ||
            die "Conflicting indexed module: $prior"
    fi
    if loaded; then
        rmmod "$MOD" || die 'Module busy; no persistent files removed'
    fi
    [[ ! -e /sys/kernel/raspi-throttled ]] || die 'Unexpected remaining sysfs interface'
    rm -f -- "$DEST"
elif loaded; then
    die 'Unmanaged loaded module; refusing to unload it'
fi
# This is the project-wide boot config; older ABI files are intentionally untouched.
if exists "$CONF"; then rm -f -- "$CONF"; fi
# Also repair an index left stale by an interrupted earlier removal.
[[ ! -d "/lib/modules/$KVER" ]] || depmod "$KVER"
printf '[PASS] Removed current ABI %s; other ABI files untouched\n' "$KVER"
