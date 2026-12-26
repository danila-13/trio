#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
make
exec sudo bash run_vm.sh "${1:-600}" benchmark 2 4 6
