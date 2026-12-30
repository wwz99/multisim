#!/usr/bin/env python3
"""
Decide which library a MultiSIM production file may use.

Every C++17 standard header is allowed, except those whose whole purpose is an external resource or asynchronous
execution (RESTRICTED_HEADERS). What an allowed header offers is limited by behavior: Clang itself reports every reference
to a restricted type or function (CAPABILITIES), so aliases and macros are found while comments, strings and business
functions of the same name are not. Rules and reasons: docs/MultiSIM_CPP_Coding_Standard.md#standard-library

Not found: a wait without any clock or library call (spinning on an atomic), a blocking call that another component hands
in, a function that the file declares itself although no allowed header does, compiler builtins and other reserved names, and
inline assembly. Those stay with the review.
"""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
import argparse
from collections import namedtuple
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess
import tempfile

BASIS = "docs/MultiSIM_CPP_Coding_Standard.md#standard-library"
FLAGS = ("-std=c++17", "-fno-exceptions", "-fno-rtti")

# All headers of ISO C++17, clauses 20.5.1.2 and D.5. This is the standard's own list and not a selection: it changes only
# with the language version of the build. The C headers are accepted under both names.
CPP17_HEADERS = frozenset("""
    algorithm any array atomic bitset charconv chrono codecvt complex condition_variable deque exception execution filesystem
    forward_list fstream functional future initializer_list iomanip ios iosfwd iostream istream iterator limits list locale map
    memory memory_resource mutex new numeric optional ostream queue random ratio regex scoped_allocator set shared_mutex
    sstream stack stdexcept streambuf string string_view strstream system_error thread tuple type_traits typeindex typeinfo
    unordered_map unordered_set utility valarray variant vector
    cassert cctype cerrno cfenv cfloat cinttypes climits clocale cmath csetjmp csignal cstdarg cstddef cstdint cstdio cstdlib
    cstring ctime cuchar cwchar cwctype ccomplex ciso646 cstdalign cstdbool ctgmath""".split())
LATER_HEADERS = frozenset("""
    barrier bit compare concepts coroutine expected flat_map flat_set format generator latch mdspan numbers print ranges
    semaphore source_location span spanstream stacktrace stdatomic.h stdfloat stop_token syncstream version""".split())

# title: what is done, why: which part of the architecture it breaks, use: the mechanism that already exists.
Capability = namedtuple("Capability", "title why use")
CAPABILITIES = {
    "thread": Capability(
        "创建或持有线程", "业务线程不受模块的 Stop、Drain 和调用租约管理，退出时可能访问已释放的对象",
        "由宿主线程进入 SimModule，设备操作经 Owner 的端口提交，例如 SimRadioOwnerDispatchPort 和 SimCardCommandTransport，"
        "结果作为回执送回。只比较线程身份时用 std::thread::id 和 std::this_thread::get_id()"),
    "async": Capability(
        "异步执行或等待异步结果", "任务的生命周期脱离请求和模块管理，取消、超时和关闭都收不到它",
        "用 Request/Completion（SimRuntimeOperationStore、SimLegacyCompletion）登记请求，由回执完成"),
    "wait": Capability(
        "阻塞、睡眠或自建定时", "占住事件线程会拖住其他卡的事件和关闭流程，自建超时会绕过请求的生命周期",
        "时长用 std::chrono 表达后交给宿主端口，由宿主计时和等待，例如 SimLegacyPrimaryWaitPort 和 SimRetrySchedulerPort。"
        "业务只处理应答和超时回执"),
    "clock": Capability(
        "直接读取系统时钟", "时间来源无法由测试控制，通常意味着业务自己实现超时",
        "时长和截止预算用 std::chrono 表达后交给宿主端口，超时作为回执进入。需要时间点时由端口传入"),
    "process": Capability(
        "控制进程或读写进程环境", "SIM 运行在共享的 Telephony 进程中，影响范围超出本模块",
        "失败用错误码或结果状态返回，配置和系统参数由 Port 或 Adapter 提供"),
    "file": Capability(
        "直接访问文件系统", "业务绕过 Store 和 Adapter 直接使用外部资源，Host 也无法替换它",
        "持久化经所属 Owner 的 Store 端口，由 Adapter 实现"),
    "console": Capability(
        "读写进程的标准流", "标准流属于整个进程，产品日志也收不到",
        "日志用 TELEPHONY_LOG* 设施，拼接字符串用 <sstream>、<string> 或 std::snprintf"),
    "platform": Capability(
        "调用平台、POSIX 或第三方接口", "会让业务绕过端口直接使用外部资源，也会破坏 Host 独立编译",
        "由所属 Owner 声明窄端口，平台实现放在宿主适配器中。确需新依赖时提交架构裁决"),
}
RESTRICTED_HEADERS = {
    "execution": "async", "future": "async", "filesystem": "file", "fstream": "file", "iostream": "console",
    "csetjmp": "process", "csignal": "process"}

# Classes of namespace std by enclosing namespace; "_V2" is the inline namespace of libstdc++.
CLASSES = {
    "thread": ("class thread;", "class jthread;"),
    "wait": ("class condition_variable;", "inline namespace _V2 { class condition_variable_any; }",
             "class timed_mutex;", "class recursive_timed_mutex;", "class shared_timed_mutex;"),
    "process": ("class locale;",),
    "platform": ("class random_device;",),
    "clock": ("namespace chrono { inline namespace _V2 { struct steady_clock; } }",
              "namespace chrono { inline namespace _V2 { struct system_clock; } }"),
}
TEMPLATES_AND_FUNCTIONS = """
namespace std {
namespace chrono {
template <typename, typename> class duration;
template <typename, typename> class time_point;
}
namespace this_thread {
template <typename R, typename P> MARK("wait") void sleep_for(const chrono::duration<R, P> &);
template <typename C, typename D> MARK("wait") void sleep_until(const chrono::time_point<C, D> &);
MARK("wait") void yield() noexcept;
}
typedef void (*terminate_handler)();
MARK("process") terminate_handler set_terminate(terminate_handler) noexcept;
MARK("process") void terminate() noexcept;
namespace pmr {
class memory_resource;
MARK("process") memory_resource *set_default_resource(memory_resource *) noexcept;
}
}
"""
# An allowed header brings along whatever the C library declares, directly or through another header. The compiler lists all
# those functions, and only the ones below are allowed: they work on their arguments and memory alone. A function that nobody
# has thought of is therefore restricted.
C_HEADERS = ("fcntl.h", "locale.h", "pthread.h", "sched.h", "signal.h", "stdio.h", "stdlib.h", "sys/select.h", "sys/time.h", "time.h",
             "unistd.h", "wchar.h")
HARMLESS_C_HEADERS = ("ctype.h", "fenv.h", "inttypes.h", "math.h", "string.h", "uchar.h", "wctype.h")
HARMLESS_FUNCTIONS = frozenset("""
    snprintf sprintf sscanf vsnprintf vsprintf vsscanf
    abs aligned_alloc atof atoi atol atoll bsearch calloc div free labs ldiv llabs lldiv malloc mblen mbstowcs mbtowc qsort rand
    realloc srand strtod strtof strtol strtold strtoll strtoul strtoull wcstombs wctomb
    asctime ctime difftime gmtime localtime mktime strftime localeconv
    btowc mbrlen mbrtowc mbsinit mbsrtowcs swprintf swscanf vswprintf vswscanf wcrtomb wcscat wcschr wcscmp wcscoll wcscpy wcscspn
    wcsftime wcslen wcsncat wcsncmp wcsncpy wcspbrk wcsrchr wcsrtombs wcsspn wcsstr wcstod wcstof wcstok wcstol wcstold wcstoll
    wcstoul wcstoull wcsxfrm wctob wmemchr wmemcmp wmemcpy wmemmove wmemset""".split())
# What the restricted ones do, for the message; every other one counts as a platform interface.
FUNCTIONS = {
    "thread": "pthread_create",
    "wait": "sleep usleep nanosleep clock_nanosleep pause select pselect alarm timer_create timer_settime pthread_join "
            "pthread_cond_wait pthread_cond_timedwait sched_yield",
    "clock": "time clock clock_gettime gettimeofday timespec_get",
    "process": "system exit _exit _Exit quick_exit atexit at_quick_exit abort fork vfork execv execve execvp getenv setenv "
               "unsetenv putenv signal raise kill popen syscall setlocale",
    "file": "fopen freopen fdopen fclose fflush setbuf setvbuf fgetpos fsetpos fseek ftell rewind feof ferror clearerr tmpfile tmpnam "
            "remove rename mkstemp mkdtemp open creat unlink rmdir access read write pipe",
    "console": "printf vprintf fprintf vfprintf dprintf vdprintf puts fputs putchar putc fputc fwrite perror "
               "scanf vscanf fscanf vfscanf getchar getc fgetc fgets fread ungetc "
               "wprintf vwprintf fwprintf vfwprintf putwchar putwc fputwc fputws fwide "
               "wscanf vwscanf fwscanf vfwscanf getwchar getwc fgetwc fgetws ungetwc",
}
CPP_LINKAGE = ("at_quick_exit",)  # glibc declares it for C++ with C++ linkage.
# Naming a thread or a point in time neither starts a thread nor reads a clock, and the classic locale is a constant.
# The compiler points at the name or, in front of a member, at the "::" behind it.
HARMLESS = r"::\s*(?:id|time_point|duration|rep|period|classic)\b"
HARMLESS_MEMBER = re.compile(r"(?:\w+\s*)?" + HARMLESS)

# The synchronous Primary ingress is the only code that owns a blocking admission. Each entry names one file and one type.
# Feature work never extends this table; a new need is an architecture change with review.
APPROVED_USE = {
    ("infrastructure/assembly/sim_module.h", "condition_variable"):
        "Primary admission: a manual call waits for the returning automatic frame, Stop wakes it",
    ("infrastructure/assembly/sim_module_factory.cpp", "steady_clock"):
        "Primary admission: the bounded wait keeps the Legacy budget",
}


def problem(*fields):
    """Builds one finding. Its format is loaded on a finding only, so the replay gate does not depend on the delivery rules."""
    from delivery_rules import problem as build
    return build(*fields)


def refusal(findings):
    """Returns the error that lists all findings with their place, reason and mechanism."""
    from delivery_rules import render
    return ValueError("Library use gate:\n" + render(findings))


def restricted(where, name, key):
    """Builds the finding for one restricted capability: place, what, why and what to use instead."""
    capability = CAPABILITIES[key]
    return problem(f"LIB-{key.upper()}", where, f"{name}：禁止{capability.title}。{capability.why}", BASIS, capability.use)


def include_finding(where, header):
    """Returns the finding for one angle include of a production file, or None when it is an allowed standard header."""
    name = "c" + header[:-2] if header.endswith(".h") else header
    if name in RESTRICTED_HEADERS:
        return restricted(where, f"<{header}>", RESTRICTED_HEADERS[name])
    if name in CPP17_HEADERS and header != "c" + name:
        return None
    if header in LATER_HEADERS:
        return problem("LIB-VERSION", where, f"<{header}> 属于 C++17 之后的标准，工程按 C++17 编译", BASIS, "改用 C++17 提供的能力")
    return problem(
        "LIB-PLATFORM", where, f"<{header}> 不是 C++17 标准头文件。平台、POSIX 和第三方接口会让业务绕过端口直接使用外部资源，"
        "也会破坏 Host 独立编译", BASIS, "由所属 Owner 声明窄端口，平台实现放在宿主适配器中。确需新依赖时提交架构裁决")


SILENCING_ATTRIBUTES = ("deprecated", "__deprecated__", "unavailable", "__unavailable__")


def restricted_functions(command):
    """Returns {name: capability} of all functions that the C headers declare, except the harmless ones."""
    def declared(headers):
        text = "#define _GLIBCXX_INCLUDE_NEXT_C_HEADERS\n" + "".join(f"#include <{name}>\n" for name in headers)
        done = subprocess.run([*command, "-x", "c++", "-fsyntax-only", "-Xclang", "-ast-dump", "-"], input=text,
                              capture_output=True, text=True)
        if done.returncode:
            raise ValueError("library use: 无法读取本机 C 库的声明\n" + done.stderr[-2000:])
        return set(re.findall(r"FunctionDecl 0x[^'\n]* (\w+) '", done.stdout))

    known = {name: key for key, names in FUNCTIONS.items() for name in names.split()}
    names = declared(C_HEADERS)
    if not set(known) <= names:
        raise ValueError("library use: 本机 C 库没有声明 " + "、".join(sorted(set(known) - names)))
    # Names with an underscore in front implement macros such as errno and assert.
    names = {name for name in names - declared(HARMLESS_C_HEADERS) - HARMLESS_FUNCTIONS if not name.startswith("_")}
    return {name: known.get(name, "platform") for name in sorted(names | set(known))}


def guard_text(functions):
    """Returns the header that marks every restricted name, so that the compiler reports each use of it."""
    lines = ['#define MARK(key) __attribute__((__deprecated__("multisim-library:" key)))']
    for key, declarations in CLASSES.items():
        lines += ["namespace std { " + re.sub(r"\b(class|struct) (?=\w+;)", rf'\1 MARK("{key}") ', text) + " }"
                  for text in declarations]
    lines.append(TEMPLATES_AND_FUNCTIONS)
    # The C functions are marked before a C++ header can carry them into namespace std, where a later mark is not seen.
    # The macro makes the headers of libstdc++ pass on the plain C header. Each function is declared again with its own type,
    # so the marks need no copy of the signatures of this C library.
    lines.append("#define _GLIBCXX_INCLUDE_NEXT_C_HEADERS")
    lines += [f"#include <{name}>" for name in C_HEADERS]
    lines.append("#undef _GLIBCXX_INCLUDE_NEXT_C_HEADERS")
    lines += [("" if name in CPP_LINKAGE else 'extern "C" ') + f'MARK("{key}") decltype(::{name}) {name};'
              for name, key in functions.items()]
    lines += [f"#include <{name}>" for name in sorted(CPP17_HEADERS - set(RESTRICTED_HEADERS))]
    # A function marked with one of these attributes silences the report for its body. From here on they mean nothing.
    lines += ["#undef MARK"] + [f"#define {name} multisim_ignored" for name in SILENCING_ATTRIBUTES]
    return "\n".join(lines) + "\n"


class Analyzer:
    """Compiles production files against the marked standard library and collects what the compiler reports."""

    def __init__(self, compiler, output):
        self.flags = [compiler, *FLAGS, "-Wno-everything", "-Wdeprecated-declarations", "-fno-caret-diagnostics"]
        header = Path(output) / "library_guard.h"
        self.functions = restricted_functions([compiler, *FLAGS])
        header.write_text(guard_text(self.functions))
        self.guard = Path(output) / "library_guard.pch"
        # Reading the library once and reusing it keeps the whole check at a few seconds.
        done = subprocess.run([*self.flags, "-x", "c++-header", str(header), "-o", str(self.guard)],
                              capture_output=True, text=True)
        if done.returncode:
            raise ValueError("library use: 受限名称与本机标准库不匹配，行为检查无法进行\n" + done.stderr[-2000:])

    def reports(self, source, unit, defines=()):
        """Returns {(file, line, column, name, capability)} for one file and the project headers that it includes."""
        done = subprocess.run([*self.flags, *(f"-D{name}" for name in defines), "-include-pch", str(self.guard),
                               "-I", str(source), "-x", "c++", "-fsyntax-only", str(unit)], capture_output=True, text=True)
        if done.returncode:
            errors = "\n".join(line for line in done.stderr.splitlines() if "error:" in line)
            raise ValueError(f"library use: {unit} 无法编译，行为检查没有结果\n{errors[:2000]}")
        return set(re.findall(r"^(.+?):(\d+):(\d+): warning: '([^']*)' is deprecated: multisim-library:(\w+)",
                              done.stderr, re.M))


def conditional_code(text):
    """Returns (macros, [(line, text)]): what decides which lines are compiled, and those lines. The include guard is none."""
    guard = re.search(r"^[ \t]*#[ \t]*ifndef[ \t]+(\w+)\s*\n[ \t]*#[ \t]*define[ \t]+\1\b", text, re.M)
    first, depth, macros, rows = text.count("\n", 0, guard.start()) + 1 if guard else 0, 0, set(), []
    for number, line in enumerate(text.splitlines(), 1):
        directive = re.match(r"[ \t]*#[ \t]*(ifdef|ifndef|if|elif|endif)\b(.*)", line)
        if directive and number != first:
            depth += {"endif": -1, "elif": 0}.get(directive[1], 1)
            macros |= set(re.findall(r"\b[A-Za-z]\w*", directive[2]))
        elif depth > 0:
            rows.append((number, line))
    return macros - {"defined", "true", "false"}, rows


def conditional_uses(name, text):
    """
    Yields restricted std names between conditional directives, found by their text.

    No single build compiles every branch, so the compiler report alone could miss one. Aliases stay unknown here.
    """
    keys = {found: key for key, rows in CLASSES.items() for row in rows for found in re.findall(r"(\w+);", row)}
    keys.update(sleep_for="wait", sleep_until="wait", high_resolution_clock="clock")
    pattern = re.compile(r"::\s*(" + "|".join(keys) + r")\b(?!\s*" + HARMLESS + ")")
    for number, line in conditional_code(text)[1]:
        for match in pattern.finditer(re.sub(r'"(?:\\.|[^"\\])*"', '""', line)):
            yield name, number, match[1], keys[match[1]]


def silencers(name, text):
    """Finds directives that would hide a use from the compiler report."""
    words = "|".join(SILENCING_ATTRIBUTES)
    pattern = re.compile(r"^[ \t]*(?:#|%:)[ \t]*(?:line\b|\d|(?:\\\r?\n|.)*?\b(?:diagnostic|system_header|" + words + r")\b)"
                         r"|\b_Pragma\s*\(", re.M)
    return [problem("LIB-SUPPRESS", f"{name}:{text.count(chr(10), 0, match.start()) + 1}",
                    f"{' '.join(match[0].replace(chr(92), ' ').split())} 会让编译器不再报告受限能力，或报告到错误的位置", BASIS, "删除该指令，修正它所掩盖的警告")
            for match in pattern.finditer(text)]


def compiled_units(codes):
    """Returns the source files and the headers that none of them includes; the other headers are compiled along with them."""
    def reach(start):
        found, pending = set(), [start]
        while pending:
            name = pending.pop()
            if name in codes and name not in found:
                found.add(name)
                for text in re.findall(r'^[ \t]*#[ \t]*include[ \t]*"([^"]+)"', codes[name], re.M):
                    pending += [text, os.path.normpath(Path(name).parent / text)]
        return found

    units, reached = [], set()
    for name in sorted(codes, key=lambda name: (name.endswith((".h", ".hpp")), name)):
        if name not in reached:
            units.append(name)
            reached |= reach(name)
    return units


def check_library_use(source, files, analyzer, units=None):
    """
    Rejects restricted behavior in production files.

    files maps names relative to source to paths; units limits the compiled files, everything is compiled by default.
    """
    from check_structure import code_with_line_breaks  # That module imports include_finding from this one.
    source, found, seen, lines = Path(source), [], set(), {}
    codes = {name: code_with_line_breaks(files[name].read_text()) for name in sorted(units or files)}
    jobs = [(files[name], ()) for name in units or compiled_units(codes)]
    # The branch that this build leaves out is compiled as well, otherwise nobody would look at it.
    jobs += [(files[name], tuple(sorted(macros))) for name in codes for macros in [conditional_code(codes[name])[0]] if macros]
    with ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        for rows in pool.map(lambda job: analyzer.reports(source, *job), jobs):
            for path, line, column, symbol, key in rows:
                text = lines.setdefault(path, Path(path).read_bytes().splitlines())[int(line) - 1]
                if not HARMLESS_MEMBER.match(text[int(column) - 1:].decode(errors="replace")):
                    name = Path(path).resolve().relative_to(source.resolve()).as_posix()
                    seen.add((name, int(line), re.sub(r"<.*", "", symbol), key))
    for name, code in codes.items():
        found += silencers(name, code)
        seen |= set(conditional_uses(name, code))
    found += [restricted(f"{name}:{line}", symbol, key) for name, line, symbol, key in sorted(seen)
              if (name, symbol) not in APPROVED_USE]
    if found:
        raise refusal(found)
    return {"files": len(codes), "compiled": len(jobs), "capabilities": sorted(CAPABILITIES)}


def main():
    from check_structure import SOURCE, SUFFIXES, module_files
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--compiler", default="clang++")
    args = parser.parse_args()
    files = {path.relative_to(SOURCE).as_posix(): path for path in module_files(SOURCE) if path.suffix in SUFFIXES}
    with tempfile.TemporaryDirectory(prefix="multisim-library-use-") as temporary:
        try:
            print("library use: PASS", check_library_use(SOURCE, files, Analyzer(args.compiler, temporary)))
        except ValueError as error:
            parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
