#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
HERE=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
[[ $# -le 1 ]] || { echo 'Usage: sudo bash deploy.sh [artifact-directory]' >&2; exit 1; }
bash "$HERE/install.sh" "$@"
bash "$HERE/validate.sh"
