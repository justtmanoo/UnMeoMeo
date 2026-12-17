#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

CXX_BIN="${CXX:-$(command -v g++ || command -v clang++ || true)}"
if [ -z "$CXX_BIN" ]; then
  echo "Không tìm thấy trình biên dịch. Cài g++ hoặc clang++ rồi chạy lại." >&2
  exit 1
fi
if ! printf '#include <bzlib.h>\n#include <zlib.h>\nint main(){return 0;}\n' | "$CXX_BIN" -x c++ - -lbz2 -lz -o /dev/null; then
  echo "Thiếu thư viện bzip2/zlib. Cài libbz2-dev và zlib1g-dev (Ubuntu/Debian) hoặc bzip2 zlib (Arch) rồi chạy lại." >&2
  exit 1
fi

make -j"${JOBS:-$(nproc 2>/dev/null || echo 2)}" CXX="$CXX_BIN"
echo "Đã build xong: $(pwd)/umeomeo"
