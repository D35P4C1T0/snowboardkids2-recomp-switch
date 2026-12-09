#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO_ROOT=$(CDPATH= cd -- "${SCRIPT_DIR}/.." && pwd)
NRO="${REPO_ROOT}/build/switch/full/snowboardkids2-recompiled.nro"
SWITCH_ADDRESS="${1:-${SWITCH_IP:-}}"

if [[ -z "${SWITCH_ADDRESS}" ]]; then
    echo "Usage: $0 <switch-ip>   (or set SWITCH_IP)" >&2
    exit 1
fi

if ! command -v nxlink >/dev/null 2>&1; then
    echo "nxlink not found; add ${DEVKITPRO:-/opt/devkitpro}/tools/bin to PATH." >&2
    exit 1
fi

if [[ ! -f "${NRO}" ]]; then
    echo "NRO not found: ${NRO}. Run ./scripts/switch-build.sh first." >&2
    exit 1
fi

echo "Sending ${NRO} to ${SWITCH_ADDRESS} (open hbmenu via title takeover first)..."
exec nxlink -s -a "${SWITCH_ADDRESS}" "${NRO}"
