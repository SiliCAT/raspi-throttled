#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
HERE=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
source "$HERE/lib/deploy-common.sh"
[[ $# == 0 ]] || die 'Usage: bash validate.sh'
check_module "$DEST"
check_resolution
check_config
[[ -f "$CONF" ]] || die 'Missing boot-load config'
[[ $(modinfo -F vermagic "$DEST") == "$KVER "* ]] || die 'Running ABI mismatch'
check_live
printf '[PASS] Installed module and persistent configuration validated for %s\n' "$KVER"
