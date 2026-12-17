#!/usr/bin/env bash
set -euo pipefail

PREFIX="${PREFIX:-/usr/local}"
if [ -n "${BINDIR+x}" ]; then
  TARGETS=("$BINDIR/umeomeo")
else
  TARGETS=("$PREFIX/bin/umeomeo" "${HOME:-/root}/.local/bin/umeomeo")
fi

FOUND=0
for target in "${TARGETS[@]}"; do
  [ -e "$target" ] || continue
  FOUND=1
  dir="$(dirname "$target")"
  if [ "$(id -u)" != 0 ] && [ ! -w "$dir" ]; then
    echo "Không có quyền ghi vào $dir. Chạy: sudo ./uninstall.sh" >&2
    exit 1
  fi
  rm -f "$target"
  echo "Đã gỡ $target"
done
[ "$FOUND" = 1 ] || echo "Không tìm thấy umeomeo để gỡ"
