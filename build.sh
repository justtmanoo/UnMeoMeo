#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

CXX_BIN="${CXX:-}"
if [ -z "$CXX_BIN" ]; then
  if command -v g++ >/dev/null 2>&1; then
    CXX_BIN=g++
  elif command -v clang++ >/dev/null 2>&1; then
    CXX_BIN=clang++
  else
    echo "Cần g++ hoặc clang++ để build" >&2
    exit 1
  fi
fi

PREFIX="${PREFIX:-/usr/local}"
if [ ! -w "$PREFIX/bin" ] 2>/dev/null && [ "$(id -u)" != "0" ]; then
  PREFIX="$HOME/.local/bin"
  BINDIR="$PREFIX"
else
  BINDIR="$PREFIX/bin"
fi

mkdir -p build
OBJS=()
for src in $(find . -mindepth 2 -name '*.cpp' -not -path './.git/*' | sort); do
  obj="build/${src#./}.o"
  mkdir -p "$(dirname "$obj")"
  "$CXX_BIN" -std=c++17 -O2 -Wall -I. -c "$src" -o "$obj"
  OBJS+=("$obj")
done
"$CXX_BIN" -std=c++17 -O2 -o umeomeo "${OBJS[@]}" -lbz2 -lz
install -d "$BINDIR"
install -m 755 umeomeo "$BINDIR/umeomeo"
echo "Đã cài umeomeo → $BINDIR/umeomeo"
