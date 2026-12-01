#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
HERE=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
source "$HERE/lib/deploy-common.sh"
[[ $# -le 1 ]] || die 'Usage: sudo bash install.sh [artifact-directory]'
root_lock
bundle=$(realpath -e -- "${1:-$HERE}")
[[ -d "$bundle" ]] || die 'Artifact directory required'
check_config
# Stage only the required fixed filenames; never source build-info or run bundle code.
stage=$(mktemp -d)
new_module=0
new_config=0
load_attempted=0
tmp_module=''
tmp_conf=''
cleanup() {
    local rc=$?
    trap - EXIT
    set +e
    if (( rc != 0 )); then
        info 'Installation failed; reverting changes made by this invocation.'
        if (( new_config )); then rm -f -- "$CONF"; fi
        if (( load_attempted )) && loaded; then
            if ! rmmod "$MOD"; then
                info 'Rollback unload failed; retaining module file. Inspect manually.'
                new_module=0
            fi
        fi
        if (( new_module )); then rm -f -- "$DEST"; depmod "$KVER" || info 'Rollback depmod failed'; fi
    fi
    [[ -z "$tmp_module" ]] || rm -f -- "$tmp_module"
    [[ -z "$tmp_conf" ]] || rm -f -- "$tmp_conf"
    rm -rf -- "$stage"
    exit "$rc"
}
trap cleanup EXIT
for f in raspi-throttled.ko build-info.txt SHA256SUMS; do
    [[ -f "$bundle/$f" && ! -L "$bundle/$f" ]] || die "Missing regular artifact: $f"
    install -m 0600 -- "$bundle/$f" "$stage/$f"
done
# Accept only one canonical SHA256 entry for each required file.
for f in raspi-throttled.ko build-info.txt; do
    awk -v f="$f" '$2==f && NF==2 && length($1)==64 && $1 !~ /[^0-9a-f]/ {print $1 "  " f; n++} END {if(n!=1) exit 1}' \
        "$stage/SHA256SUMS" > "$stage/check" || die "Invalid checksum entry: $f"
    (cd "$stage" && sha256sum --strict -c check)
done
meta() {
    awk -v key="$1" 'index($0,key "=")==1 { print substr($0,length(key)+2); n++ } END {if(n!=1) exit 1}' "$stage/build-info.txt"
}
target=$(meta kernel)
pkgver=$(meta package_version)
arch=$(meta arch)
commit=$(meta source_commit)
[[ "$target" == "$KVER" && "$arch" == arm64 && -n "$pkgver" && "$commit" =~ ^[0-9a-f]{40}$ ]] ||
    die 'Artifact metadata does not match running ABI'
check_target "$stage/raspi-throttled.ko" "$pkgver"
if exists "$DEST"; then
    check_module "$DEST"
    cmp -s "$stage/raspi-throttled.ko" "$DEST" ||
        die 'Different installed binary; uninstall explicitly before replacement'
else
    loaded && die 'Module already loaded outside this installation; unload manually first'
fi
# Refuse an alternate module with the same name, even before installing.
if prior=$(modinfo -k "$KVER" -n "$MOD" 2>/dev/null); then
    [[ -e "$DEST" && $(realpath -e "$prior") == "$(realpath -e "$DEST")" ]] ||
        die "Conflicting indexed module: $prior"
fi
if ! exists "$DEST"; then
    install -d -m 0755 -- "$(dirname "$DEST")"
    tmp_module=$(mktemp "$(dirname "$DEST")/.raspi-throttled.XXXXXX")
    install -m 0644 -- "$stage/raspi-throttled.ko" "$tmp_module"
    mv -T -- "$tmp_module" "$DEST"
    tmp_module=''
    new_module=1
fi
depmod "$KVER"
check_resolution
if ! loaded; then
    load_attempted=1
    modprobe "$MOD"
fi
check_live
# Publish persistent loading only after a successful live query.
if ! exists "$CONF"; then
    install -d -m 0755 -- "$(dirname "$CONF")"
    tmp_conf=$(mktemp "$(dirname "$CONF")/.raspi-throttled.XXXXXX")
    printf '%s\n' "$CONF_TEXT" > "$tmp_conf"
    chmod 0644 "$tmp_conf"
    mv -T -- "$tmp_conf" "$CONF"
    tmp_conf=''
    new_config=1
fi
printf '[PASS] Installed %s for %s (source %s)\n' "$MOD" "$KVER" "$commit"
