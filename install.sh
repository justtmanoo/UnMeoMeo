#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

PREFIX="${PREFIX:-/usr/local}"
BINDIR="${BINDIR:-$PREFIX/bin}"
if [ "$(id -u)" != 0 ] && { { [ -d "$BINDIR" ] && [ ! -w "$BINDIR" ]; } || { [ ! -d "$BINDIR" ] && [ ! -w "$(dirname "$BINDIR")" ]; }; }; then
  if [ -n "${PREFIX+x}${BINDIR+x}" ]; then
    echo "Không có quyền ghi vào $BINDIR. Chạy: sudo PREFIX=$PREFIX BINDIR=$BINDIR ./install.sh" >&2
    exit 1
  fi
  [ -n "${HOME:-}" ] || { echo "Không xác định được thư mục cá nhân để cài. Chạy: sudo ./install.sh" >&2; exit 1; }
  BINDIR="$HOME/.local/bin"
fi

./build.sh
install -d "$BINDIR"
install -m 755 umeomeo "$BINDIR/umeomeo"
"$BINDIR/umeomeo" --help >/dev/null

echo "Đã cài umeomeo → $BINDIR/umeomeo"
case ":$PATH:" in *":$BINDIR:"*) ;; *) echo "Thêm vào PATH:  export PATH=\"$BINDIR:\$PATH\"" ;; esac
SHADOW="$(command -v umeomeo || true)"
if [ -n "$SHADOW" ] && [ "$SHADOW" != "$BINDIR/umeomeo" ]; then
  echo "Lưu ý: lệnh umeomeo đang trỏ tới $SHADOW, bản mới nằm ở $BINDIR/umeomeo"
fi
