<div align="center">

# UnMeoNeo v2


![UnMeoMeo](https://github.com/justtmanoo/UnMeoMeo/blob/main/261201_12h47m27s_screenshot.png)


**A fast, fully static deobfuscator for `pymeomeo`-obfuscated Python — written in C++17.**

[![language](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=c%2B%2B&logoColor=white)](Makefile)
[![python](https://img.shields.io/badge/bytecode-Python%203.9%E2%80%933.15-3776AB?style=flat-square&logo=python&logoColor=white)](opcodemap)
[![platform](https://img.shields.io/badge/platform-Linux%20%7C%20macOS%20%7C%20WSL-lightgrey?style=flat-square)](#install)
[![analysis](https://img.shields.io/badge/analysis-100%25%20static-success?style=flat-square)](#how-it-works)

**Language:** [English](#english) | [Tiếng Việt](#tieng-viet)

</div>

---

<a id="english"></a>

# English

## What is it?

**UnMeoNeo v2** (binary: `umeomeo`) takes a Python file that was obfuscated with *pymeomeo* — plain `.py` wrappers, `.pyc`, or raw marshal data — peels off every wrapper layer, and reconstructs readable Python source from the inner code object.

It is a C++ port of the original Python tool and keeps the same engine and output. Everything is **static**: your input is parsed and evaluated symbolically, never executed, and no external process is ever spawned.

```text
# UnMeoMeo / Deobfuscate Pymeomeo Tool
# Author @justtmanoo
```

Every recovered file starts with that two-line header.

### Highlights

| | Feature | Details |
|---|---|---|
| 🔓 | **Layer unwrapping** | Raw marshal, `.pyc` (16-byte header), and bytes-literal chains using base85 / base64 / bz2 / zlib (up to 6 layers) |
| 🧠 | **Bytecode 3.9 – 3.15** | Opcode tables for seven CPython versions, including exception tables and inline caches |
| 🧮 | **Static evaluator** | Resolves lambda chains, `jian` / `ky` / `chr` payloads and alias environments without running code |
| 🧩 | **v2 renderer + legacy fallback** | Stack simulation → block generation → line filter; falls back to the legacy lifter if the result is not valid Python |
| ✅ | **Self-checking output** | v2 output is only accepted if it parses as Python and contains no unresolved markers |
| ⚡ | **Single binary** | ~14,500 lines of C++17, only `libbz2` and `zlib` as dependencies |

## Install

**Requirements:** a C++17 compiler (`g++` or `clang++`), `make` (optional), and the development headers for `libbz2` and `zlib`.

```bash
# Debian / Ubuntu
sudo apt install g++ make libbz2-dev zlib1g-dev

# Fedora
sudo dnf install gcc-c++ make bzip2-devel zlib-devel
```

### Option 1 — `build.sh` (build and install in one step)

```bash
git clone https://github.com/YOUR_USERNAME/umeomeo.git
cd umeomeo
./build.sh
```

The script picks `g++` or `clang++` (override with `CXX=...`) and installs to `$PREFIX/bin` (default `/usr/local/bin`). If that directory is not writable and you are not root, it installs to `~/.local/bin` instead — make sure that directory is on your `PATH`.

### Option 2 — `make`

```bash
make                  # builds ./umeomeo in place
sudo make install     # installs to /usr/local/bin
```

| Variable | Default | Purpose |
|---|---|---|
| `CXX` | `g++` | Compiler |
| `CXXFLAGS` | `-std=c++17 -O2 -Wall` | Compiler flags |
| `PREFIX` | `/usr/local` | Install prefix |
| `BINDIR` | `$(PREFIX)/bin` | Install directory |

Other targets: `make uninstall`, `make clean`.

> **Platform note:** the code uses POSIX APIs (`sys/resource.h`, `unistd.h`), so it targets Linux, macOS and WSL. Native Windows builds are not supported. The project was built and smoke-tested on Ubuntu 24.04 with g++ 13.

## Usage

### Direct mode (scripts, batch jobs)

```bash
umeomeo obf-target.py                 # writes to ./UnMeoNeo_out/
umeomeo obf-target.py -o out/         # custom output directory
umeomeo obf-target.py --out=out/      # same thing
umeomeo --help                        # prints: umeomeo <input.py> [-o outdir]
```

Output files are named `Mano-<name>.py`; a leading `obf-` and the original extension are stripped, so `obf-target.py` becomes `Mano-target.py`.

On success it prints the inner code object it found and where it wrote the result (values vary per file):

```text
inner code: <module> file=<name> version=3.<minor> nconst=<n> codesize=<n>
wrote UnMeoNeo_out/Mano-target.py (<bytes> bytes, <lines> lines)
```

| Exit code | Meaning |
|---|---|
| `0` | Source written (or help printed) |
| `1` | Input could not be read or decoded |

### Interactive mode

Run `umeomeo` with no arguments. You get a banner and a prompt for the file path (quoted paths are accepted). After each file it asks `More File? (y/N)`. Output goes to `./UnMeoNeo_out/`. Colors are enabled automatically when stdout is a terminal.

## How it works

```mermaid
flowchart LR
    IN(["Input<br/>.py / .pyc / marshal"]) --> L["marshalcore<br/>unwrap layers + parse marshal"]
    L --> E["evalmini<br/>alias scan + static evaluation"]
    OP["opcodemap<br/>opcodes 3.9-3.15"] -.-> R
    E --> R["rendereng v2<br/>stack sim + block gen"]
    R --> F["modfilter<br/>junk filter + Python parser check"]
    F --> V{"Valid Python?"}
    V -- "yes" --> OUT(["UnMeoNeo_out/<br/>Mano-name.py"])
    V -- "no" --> G["legacylif<br/>legacy lifter fallback"]
    G --> OUT

    style L fill:#1e3a8a,stroke:#60a5fa,color:#fff
    style E fill:#065f46,stroke:#34d399,color:#fff
    style R fill:#581c87,stroke:#c084fc,color:#fff
    style F fill:#7c2d12,stroke:#fb923c,color:#fff
    style G fill:#374151,stroke:#9ca3af,color:#fff
```

1. **Load** — `marshalcore` tries raw marshal, then a `.pyc` body, then repeatedly decodes bytes-literal layers until a code object appears.
2. **Evaluate** — `evalmini` scans class aliases, resolves the module environment and evaluates obfuscation helpers with a whitelist of safe builtins.
3. **Render** — `rendereng` strips decoy instructions, simulates the stack and generates source blocks.
4. **Verify** — `modfilter` removes junk lines, then the result must parse as Python and contain none of `??`, `_NeU_` or `NULL(`.
5. **Fallback** — if verification fails, `legacylif` produces the output instead. The fallback is silent, so skim the result when it matters.

### Project layout

| Directory | Role |
|---|---|
| `marshalcore/` | File reading, layer unwrapping (base85 / base64 / bz2 / zlib), marshal parsing |
| `opcodemap/` | Opcode tables for Python 3.9–3.15, instruction decoding, exception tables |
| `evalmini/` | Static evaluator: lambda chains, `jian` / `ky` / `chr` payloads, alias environment, safe builtins |
| `rendereng/` | v2 render engine: stack simulation, block generation, decoy removal |
| `modfilter/` | Junk-line filter and a Python lexer/parser used to validate the output |
| `legacylif/` | Legacy lifter used as a fallback |
| `entryrun/` | `main`, interactive loop, direct mode, pipeline dispatch |
| `unmeoart/` | Banner, gradient and stage-line rendering |

## Design principles

- **Static only** — no layer of the input is ever executed and no subprocess is spawned.
- **Evidence-based** — every decision comes from the bytecode, not from guessing.
- **Generic** — works on any pymeomeo file; nothing is hardcoded per sample.

## Known limitations

- Interactive mode needs a real terminal. If stdin is closed or piped (for example `echo | umeomeo`), the prompt loops instead of exiting — use direct mode in scripts.
- `-o` creates only the last path component; the parent directory must already exist.
- Only the last positional argument is used as input — process several files with a shell loop:
  ```bash
  for f in samples/*.py; do umeomeo "$f" -o out/; done
  ```
- The process address space is capped at 8 GiB, and a single bz2 layer is limited to 512 MiB when decompressed.

## Responsible use

Use UnMeoNeo only on files you own or are explicitly authorized to analyze (your own code, CTFs, authorized security research, malware triage).

---

<a id="tieng-viet"></a>

# Tiếng Việt

## Đây là gì?

**UnMeoNeo v2** (binary: `umeomeo`) nhận một file Python bị obfuscate bằng *pymeomeo* — gồm file `.py` dạng wrapper, `.pyc` hoặc dữ liệu marshal thô — bóc toàn bộ các lớp bọc rồi dựng lại source Python đọc được từ code object bên trong.

Đây là bản C++ của tool Python gốc, giữ nguyên engine và output. Mọi thứ đều **tĩnh**: file đầu vào chỉ được parse và đánh giá bằng mô phỏng, không bao giờ được chạy, và không có tiến trình ngoài nào được tạo ra.

```text
# UnMeoMeo / Deobfuscate Pymeomeo Tool
# Author @justtmanoo
```

Mọi file khôi phục được đều bắt đầu bằng đúng hai dòng header này.

### Điểm nổi bật

| | Tính năng | Chi tiết |
|---|---|---|
| 🔓 | **Bóc layer** | Marshal thô, `.pyc` (header 16 byte) và chuỗi bytes-literal base85 / base64 / bz2 / zlib (tối đa 6 lớp) |
| 🧠 | **Bytecode 3.9 – 3.15** | Bảng opcode cho bảy phiên bản CPython, gồm exception table và inline cache |
| 🧮 | **Static evaluator** | Giải lambda chain, payload `jian` / `ky` / `chr` và alias env mà không chạy code |
| 🧩 | **Render v2 + legacy dự phòng** | Mô phỏng stack → sinh block → lọc dòng; nếu kết quả không phải Python hợp lệ thì chuyển sang legacy lifter |
| ✅ | **Tự kiểm tra output** | Output v2 chỉ được nhận khi parse được thành Python và không còn ký hiệu chưa giải |
| ⚡ | **Một binary duy nhất** | Khoảng 14.500 dòng C++17, chỉ phụ thuộc `libbz2` và `zlib` |

## Cài đặt

**Yêu cầu:** trình biên dịch C++17 (`g++` hoặc `clang++`), `make` (tuỳ chọn), và header phát triển của `libbz2` và `zlib`.

```bash
# Debian / Ubuntu
sudo apt install g++ make libbz2-dev zlib1g-dev

# Fedora
sudo dnf install gcc-c++ make bzip2-devel zlib-devel
```

### Cách 1 — `build.sh` (build và cài trong một bước)

```bash
git clone https://github.com/YOUR_USERNAME/umeomeo.git
cd umeomeo
./build.sh
```

Script tự chọn `g++` hoặc `clang++` (ghi đè bằng `CXX=...`) và cài vào `$PREFIX/bin` (mặc định `/usr/local/bin`). Nếu thư mục đó không ghi được và bạn không phải root, script cài vào `~/.local/bin` — hãy chắc chắn thư mục này nằm trong `PATH`.

### Cách 2 — `make`

```bash
make                  # build ra ./umeomeo ngay tại chỗ
sudo make install     # cài vào /usr/local/bin
```

Các biến có thể ghi đè: `CXX`, `CXXFLAGS`, `PREFIX`, `BINDIR` (giá trị mặc định xem bảng ở [phần English](#install)). Target khác: `make uninstall`, `make clean`.

> **Lưu ý nền tảng:** code dùng API POSIX (`sys/resource.h`, `unistd.h`) nên nhắm tới Linux, macOS và WSL. Không hỗ trợ build Windows native. Dự án đã được build và chạy thử trên Ubuntu 24.04 với g++ 13.

## Cách sử dụng

### Chế độ trực tiếp (script, xử lý hàng loạt)

```bash
umeomeo obf-target.py                 # ghi vào ./UnMeoNeo_out/
umeomeo obf-target.py -o out/         # thư mục output tuỳ chọn
umeomeo obf-target.py --out=out/      # tương đương
umeomeo --help                        # in: umeomeo <input.py> [-o outdir]
```

File output đặt tên `Mano-<tên>.py`; tiền tố `obf-` và phần mở rộng gốc được bỏ, nên `obf-target.py` thành `Mano-target.py`.

Khi thành công, tool in ra code object bên trong và nơi ghi kết quả (giá trị thay đổi theo từng file):

```text
inner code: <module> file=<name> version=3.<minor> nconst=<n> codesize=<n>
wrote UnMeoNeo_out/Mano-target.py (<bytes> bytes, <lines> lines)
```

| Exit code | Ý nghĩa |
|---|---|
| `0` | Đã ghi source (hoặc đã in trợ giúp) |
| `1` | Không đọc hoặc giải mã được file đầu vào |

### Chế độ tương tác

Chạy `umeomeo` không tham số. Tool hiện banner và hỏi đường dẫn file (chấp nhận đường dẫn có dấu nháy). Sau mỗi file nó hỏi `More File? (y/N)`. Kết quả ghi vào `./UnMeoNeo_out/`. Màu sắc tự bật khi stdout là terminal.

## Cách hoạt động

Sơ đồ pipeline nằm ở [phần English](#how-it-works) phía trên. Tóm tắt:

1. **Load** — `marshalcore` thử marshal thô, rồi phần thân `.pyc`, rồi lặp lại việc giải các lớp bytes-literal cho tới khi ra code object.
2. **Evaluate** — `evalmini` quét class alias, giải module env và đánh giá các hàm obfuscate bằng danh sách builtin an toàn.
3. **Render** — `rendereng` loại chỉ thị mồi (decoy), mô phỏng stack và sinh các block source.
4. **Verify** — `modfilter` lọc dòng rác; kết quả phải parse được thành Python và không chứa `??`, `_NeU_` hay `NULL(`.
5. **Fallback** — nếu kiểm tra thất bại, `legacylif` sinh output thay thế. Việc chuyển sang fallback diễn ra âm thầm, nên hãy đọc lướt kết quả khi cần độ chắc chắn.

### Cấu trúc thư mục

| Thư mục | Vai trò |
|---|---|
| `marshalcore/` | Đọc file, bóc layer (base85 / base64 / bz2 / zlib), parse marshal |
| `opcodemap/` | Bảng opcode Python 3.9–3.15, decode chỉ thị, exception table |
| `evalmini/` | Static evaluator: lambda chain, payload `jian` / `ky` / `chr`, alias env, safe builtins |
| `rendereng/` | Engine render v2: mô phỏng stack, sinh block, loại decoy |
| `modfilter/` | Lọc dòng rác, lexer/parser Python dùng để kiểm chứng output |
| `legacylif/` | Legacy lifter dùng làm fallback |
| `entryrun/` | `main`, vòng lặp tương tác, chế độ trực tiếp, điều phối pipeline |
| `unmeoart/` | Banner, gradient, stage line |

## Nguyên tắc thiết kế

- **Chỉ phân tích tĩnh** — không chạy bất kỳ layer nào của file đầu vào và không tạo tiến trình con.
- **Dựa trên bằng chứng** — mọi quyết định đều xuất phát từ bytecode, không đoán.
- **Generic** — dùng được với mọi file pymeomeo, không hardcode theo từng file.

## Giới hạn đã biết

- Chế độ tương tác cần terminal thật. Nếu stdin đóng hoặc bị pipe (ví dụ `echo | umeomeo`), vòng nhập sẽ lặp mãi thay vì thoát — hãy dùng chế độ trực tiếp trong script.
- `-o` chỉ tạo thư mục cuối cùng của đường dẫn; thư mục cha phải tồn tại sẵn.
- Chỉ tham số vị trí cuối cùng được dùng làm input — muốn xử lý nhiều file hãy dùng vòng lặp shell:
  ```bash
  for f in samples/*.py; do umeomeo "$f" -o out/; done
  ```
- Không gian địa chỉ của tiến trình bị giới hạn 8 GiB, và mỗi lớp bz2 giải nén tối đa 512 MiB.

## Sử dụng có trách nhiệm

Chỉ dùng UnMeoNeo với file bạn sở hữu hoặc được phép phân tích rõ ràng (code của chính bạn, CTF, nghiên cứu bảo mật có uỷ quyền, malware triage).
