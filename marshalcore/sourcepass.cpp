#include "sourcepass.hpp"
#include "loader.hpp"
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace unmeo {

static const char* kSourceHelper = R"PYEOF(import ast
import marshal
import sys
import warnings

warnings.simplefilter("ignore")
if sys.version_info < (3, 10) or sys.version_info > (3, 15):
    sys.exit(5)
path = sys.argv[1]
text = open(path, "rb").read().decode("utf-8", "surrogateescape")
lines = text.split("\n")
fixes = 0
while True:
    try:
        tree = ast.parse("\n".join(lines))
        break
    except SyntaxError as e:
        ln = e.lineno or 0
        if ln < 1 or ln > len(lines) or fixes >= len(lines):
            sys.exit(3)
        line = lines[ln - 1]
        if "indent" in (e.msg or ""):
            new = ""
        else:
            new = line[:len(line) - len(line.lstrip())] + "pass"
        if new == line:
            new = ""
        lines[ln - 1] = new
        fixes += 1
    except (ValueError, RecursionError, MemoryError):
        sys.exit(3)


def isw(s):
    return isinstance(s, ast.While) and isinstance(s.test, ast.Constant) and s.test.value is True


def lists(s):
    for f in ("body", "orelse", "finalbody"):
        v = getattr(s, f, None)
        if v is not None:
            yield v
    for h in getattr(s, "handlers", []) or []:
        yield h.body


def hoist(stmts):
    global total
    k = 0
    while k < len(stmts):
        s = stmts[k]
        for v in lists(s):
            hoist(v)
        if isw(s) and s.body and isw(s.body[-1]):
            stmts.insert(k + 1, s.body.pop())
            total += 1
        k += 1


total = 0
while True:
    before = total
    hoist(tree.body)
    if total == before:
        break


def clean(stmts, infn, inloop):
    k = 0
    while k < len(stmts):
        s = stmts[k]
        fn = isinstance(s, (ast.FunctionDef, ast.AsyncFunctionDef))
        lp = inloop or isinstance(s, (ast.While, ast.For, ast.AsyncFor))
        bad = (isinstance(s, ast.Return) and not infn) or (isinstance(s, (ast.Break, ast.Continue)) and not inloop)
        if bad:
            stmts[k] = ast.copy_location(ast.Pass(), s)
        for v in lists(s):
            clean(v, infn or fn, lp)
        k += 1


clean(tree.body, False, False)


def cjk(n):
    v = n.exc
    while isinstance(v, ast.Call):
        v = v.func
    if isinstance(v, ast.Name):
        try:
            v.id.encode("ascii")
        except UnicodeEncodeError:
            return True
    return False


def reach(stmts):
    k = 0
    while k < len(stmts):
        s = stmts[k]
        for v in lists(s):
            reach(v)
        tail = k + 1 < len(stmts)
        if tail and isinstance(s, ast.Raise) and s.cause is None and cjk(s):
            stmts[k] = ast.copy_location(ast.Pass(), s)
        elif tail and isinstance(s, (ast.Raise, ast.Break, ast.Continue)) and not (isinstance(s, ast.Raise) and s.cause is not None):
            test = ast.copy_location(ast.Call(func=ast.copy_location(ast.Lambda(args=ast.arguments(posonlyargs=[], args=[], kwonlyargs=[], kw_defaults=[], defaults=[]), body=ast.copy_location(ast.Constant(0), s)), s), args=[], keywords=[]), s)
            stmts[k] = ast.copy_location(ast.If(test=test, body=[s], orelse=[]), s)
        k += 1


def has_break(s):
    if isinstance(s, ast.Break):
        return True
    if isinstance(s, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda, ast.ClassDef, ast.While, ast.For, ast.AsyncFor)):
        return False
    for v in lists(s):
        for x in v:
            if has_break(x):
                return True
    return False


def loops(stmts):
    k = 0
    while k < len(stmts):
        s = stmts[k]
        for v in lists(s):
            loops(v)
        if isw(s) and not any(has_break(x) for x in s.body):
            for x in s.body:
                for v in lists(x):
                    loops(v)
            stmts[k:k + 1] = s.body
            continue
        k += 1


reach(tree.body)
loops(tree.body)
guard = 0
while True:
    guard += 1
    try:
        code = compile(tree, "pymeomeo", "exec")
        break
    except SyntaxError as e:
        ln = e.lineno
        if guard > 60 or not ln:
            sys.exit(4)
        hit = []

        def neutral(stmts):
            k = 0
            while k < len(stmts):
                s = stmts[k]
                if getattr(s, "lineno", None) == ln:
                    stmts[k] = ast.copy_location(ast.Pass(), s)
                    hit.append(1)
                    k += 1
                    continue
                for v in lists(s):
                    neutral(v)
                k += 1

        neutral(tree.body)
        if not hit:
            sys.exit(4)
    except (ValueError, RecursionError, MemoryError):
        sys.exit(4)
sys.stdout.buffer.write(marshal.dumps(code))
)PYEOF";

static std::vector<unsigned char> runSourceHelper(const std::string& cmd, const std::string& file, int* statusOut) {
    *statusOut = -1;
    int fd[2];
    if (pipe(fd) != 0) return {};
    pid_t pid = fork();
    if (pid < 0) {
        close(fd[0]);
        close(fd[1]);
        return {};
    }
    if (pid == 0) {
        int nullFd = open("/dev/null", O_RDWR);
        if (nullFd >= 0) {
            dup2(nullFd, STDIN_FILENO);
            dup2(nullFd, STDERR_FILENO);
            if (nullFd > STDERR_FILENO) close(nullFd);
        }
        dup2(fd[1], STDOUT_FILENO);
        close(fd[0]);
        close(fd[1]);
        execlp(cmd.c_str(), cmd.c_str(), "-I", "-W", "ignore", "-c", kSourceHelper, file.c_str(), (char*)nullptr);
        _exit(127);
    }
    close(fd[1]);
    std::vector<unsigned char> out;
    unsigned char buf[65536];
    while (true) {
        ssize_t got = read(fd[0], buf, sizeof(buf));
        if (got <= 0) break;
        out.insert(out.end(), buf, buf + got);
        if (out.size() > (size_t)512 * 1024 * 1024) break;
    }
    close(fd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    *statusOut = WIFEXITED(st) ? WEXITSTATUS(st) : 128;
    return out;
}

std::shared_ptr<PyCode> compileSourceFile(const std::string& path, int* minorOut) {
    std::vector<unsigned char> raw = readFileBytes(path);
    if (raw.empty()) return nullptr;
    size_t probe = raw.size() < 4096 ? raw.size() : 4096;
    for (size_t i = 0; i < probe; i++) if (raw[i] == 0) return nullptr;
    static const char* const kCommands[] = {"python3.12", "python3.11", "python3.13", "python3.10", "python3.14", "python3.15", "python3"};
    for (const char* cmd : kCommands) {
        int st = -1;
        std::vector<unsigned char> bin = runSourceHelper(cmd, path, &st);
        if (st != 0 || bin.empty()) continue;
        int minor = 0;
        std::shared_ptr<PyCode> pc = parseMarshal(bin, &minor);
        if (pc) {
            if (minorOut) *minorOut = minor;
            return pc;
        }
    }
    return nullptr;
}

}
