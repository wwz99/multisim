#!/usr/bin/env python3
"""
Decide which library a MultiSIM production file may use.

Every C++17 standard header is allowed, except those whose whole purpose is an external resource or asynchronous
execution (RESTRICTED_HEADERS). What an allowed header offers is limited by behavior (CAPABILITIES). For the check the
restricted functions are taken out of the library and only a marked variable is left of each name, so Clang reports
the place where a source writes it, also in a template or a branch that is never used. Aliases and macros are found as
well, while comments, strings and business functions of the same name are not. Every combination of the conditions in
a file is compiled, because one build shows only one branch. Clang also confirms for every file that the text checks
read the same words and directives as the compiler. Rules and reasons:
docs/MultiSIM_CPP_Coding_Standard.md#standard-library

The check stops ordinary code and the usual detours. Left to the review: a wait without any clock or library call
(spinning on an atomic), a blocking call that another component hands in, a member of a clock or locale that is
reached only through a template parameter in a branch that this machine does not compile, a use that needs certain
branches of two different files at once, and any other code that is disguised on purpose
(docs/deliveries/ENG-standard-library-governance/authorization.md).
"""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
import argparse
from collections import Counter, namedtuple
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
from itertools import product
from math import prod
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unicodedata

BASIS = "docs/MultiSIM_CPP_Coding_Standard.md#standard-library"
FLAGS = ("-std=c++17", "-fno-exceptions", "-fno-rtti")
MOST_BUILDS = 64  # Combinations of the conditions in one file; more of them are refused and never skipped.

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
CLASSES = {  # The text before the colon is the namespace within std.
    "thread": ("thread", "jthread"),
    "wait": ("condition_variable", "condition_variable_any", "timed_mutex", "recursive_timed_mutex", "shared_timed_mutex"),
    "process": ("locale",),
    "platform": ("random_device",),
    "clock": ("chrono:steady_clock", "chrono:system_clock", "chrono:high_resolution_clock"),
}
# Functions and class templates of the C++ library. Inside the library they get another name, and the standard name becomes a
# marked variable. A variable has no overloads and no instances, so the compiler reports it wherever a source writes the name:
# in a template that nobody uses, in a branch that this machine skips, or bound to a reference.
HIDDEN = {
    "std::this_thread": {"sleep_for": "wait", "sleep_until": "wait", "yield": "wait"},
    "std::pmr": {"set_default_resource": "process"},
    "std": {"terminate": "process", "set_terminate": "process", "unexpected": "process", "set_unexpected": "process",
            "set_new_handler": "process", "notify_all_at_thread_exit": "wait", "messages": "file", "messages_byname": "file",
            **{f"{facet}_byname": "process" for facet in ("codecvt", "collate", "ctype", "moneypunct", "numpunct", "time_get",
                                                          "time_put")}},
}
# These are members of classes that stay allowed, so the mark is slipped into their declaration.
MEMBERS = {"global": "process", "sync_with_stdio": "console"}
# The constructors of std::locale that take a name read the data of that locale. They are the explicit ones of this header;
# what the header includes itself comes first and stays unmarked.
NAMED_LOCALES = """
#include <string>
#include <ctime>
#include <ext/atomicity.h>
#define explicit FUNCTION("process", "locale") explicit
#include <bits/locale_classes.h>
#undef explicit
"""
# A source can reach a clock through a time point, without its name. The mark ends with the namespace that holds the clocks,
# because the library itself calls the function further down.
CLOCKS = """
#include <bits/c++config.h>
#undef _GLIBCXX_END_INLINE_ABI_NAMESPACE
#define _GLIBCXX_END_INLINE_ABI_NAMESPACE(name) } _Pragma("pop_macro(\\"now\\")")
#pragma push_macro("now")
#define now FUNCTION("clock", "now") now
#include <bits/chrono.h>
#undef _GLIBCXX_END_INLINE_ABI_NAMESPACE
#define _GLIBCXX_END_INLINE_ABI_NAMESPACE(name) }
"""
# An allowed header brings along whatever the C library declares, directly or through another header. The compiler lists all
# those functions, and only the ones below are allowed: they work on their arguments and memory alone. A function that nobody
# has thought of is therefore restricted.
# The headers here come in addition to those that the allowed headers open.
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
# The C++ library calls these itself, so they keep their other name until all of it has been read.
CALLED_BY_LIBRARY = re.compile(r"(?:pthread|sched)_|(?:bindtextdomain|nanosleep|textdomain|uselocale)$")
# The file function std::remove shares its name with an algorithm that everybody may use. That name becomes a marked object which
# passes the calls of the algorithm on. The compiler reports each use, and the arguments at that place tell which one it is.
# The two lists have a member of the same name, so they are read before.
REMOVE = """
#include <forward_list>
#include <list>
#define remove multisim_remove
#include <algorithm>
#undef remove
struct multisim_remove_algorithm {
    template <typename I, typename T> I operator()(I first, I last, const T &value) const
    { return std::multisim_remove(first, last, value); }
    template <typename P, typename I, typename T> I operator()(P &&, I first, I last, const T &value) const
    { return std::multisim_remove(first, last, value); }
};
"""
BUILTIN = "alloca"  # Clang knows the type of this function and accepts no variable of that name.
# Naming a thread or a point in time neither starts a thread nor reads a clock, and the classic locale is a constant.
# The compiler points at the name or, in front of a member, at the "::" behind it.
STANDARD_MACROS = "__(?:func|FILE|LINE|DATE|TIME|cplusplus|VA_ARGS|has_include)(?:__)?"
HARMLESS_NAMES = "id|time_point|duration|rep|period|classic"
HARMLESS_MEMBER = re.compile(r"(?:\w+\s*)?::\s*(?:" + HARMLESS_NAMES + r")\b")

# The synchronous Primary ingress is the only code that owns a blocking admission. Each entry names one file and one name.
# Feature work never extends this table; a new need is an architecture change with review.
APPROVED_USE = {
    ("infrastructure/assembly/sim_module.h", "condition_variable"):
        "Primary admission: a manual call waits for the returning automatic frame, Stop wakes it",
    ("infrastructure/assembly/sim_module_factory.cpp", "steady_clock"):
        "Primary admission: the bounded wait keeps the Legacy budget",
    ("infrastructure/assembly/sim_module_factory.cpp", "now"): "The same wait: the function of that clock",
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


# The directives that business code needs. All others change what the compiler reports, or where, or are extensions.
DIRECTIVES = frozenset("include include_next import define undef if ifdef ifndef elif elifdef elifndef else endif error warning".split())
SILENCING_ATTRIBUTES = ("deprecated", "__deprecated__", "unavailable", "__unavailable__")


def allowed_headers():
    """Returns the text that includes every allowed header of the standard."""
    return "".join(f"#include <{name}>\n" for name in sorted(CPP17_HEADERS - set(RESTRICTED_HEADERS)))


def is_algorithm(text):
    """Returns whether a text starts with a call of the algorithm remove, which has at least three arguments."""
    call = re.match(r"remove\s*\(", text)
    if not call:
        return False
    depth, end = 1, call.end()
    while depth and end < len(text):
        depth += (text[end] in "([{") - (text[end] in ")]}")
        end += 1
    arguments, inner = text[call.end():end - 1].replace("->", "."), None
    while inner != arguments:  # The commas inside other brackets separate something else.
        inner, arguments = arguments, re.sub(r"\([^()]*\)|\[[^][]*\]|\{[^{}]*\}|<[^<>]*>", "", arguments)
    return not depth and arguments.count(",") >= 2


def surroundings(command):
    """Returns (macros, C headers) that the allowed headers bring along, as the compiler finds them on this machine."""
    with tempfile.TemporaryDirectory() as directory:
        opened = Path(directory) / "opened"
        text = allowed_headers() + "".join(f"#include <{name}>\n" for name in C_HEADERS)
        done = subprocess.run([*command, "-x", "c++", "-dM", "-E", "-MD", "-MF", str(opened), "-"], input=text,
                              capture_output=True, text=True)
        if done.returncode:
            raise ValueError("library use: 无法读取本机标准库\n" + done.stderr[-2000:])
        paths = opened.read_text().replace("\\\n", " ").split()[1:]
    # The other files belong to the C++ library or to the compiler, or are parts that a C header includes itself.
    headers = [path for path in paths if path.startswith("/") and not re.search(r"/(?:c\+\+|clang|bits|gnu|asm|asm-generic)/", path)]
    return set(re.findall(r"^#define (\w+)", done.stdout, re.M)), sorted(set(headers))


def restricted_functions(command, headers):
    """Returns {name: capability} of all functions that the C headers declare, except the harmless ones."""
    def declared(headers):
        text = "#define _GLIBCXX_INCLUDE_NEXT_C_HEADERS\n" + "".join(f"#include {name}\n" for name in headers)
        done = subprocess.run([*command, "-x", "c++", "-fsyntax-only", "-Xclang", "-ast-dump", "-"], input=text,
                              capture_output=True, text=True)
        if done.returncode:
            raise ValueError("library use: 无法读取本机 C 库的声明\n" + done.stderr[-2000:])
        return set(re.findall(r"FunctionDecl 0x[^'\n]* (\w+) '", done.stdout))

    known = {name: key for key, names in FUNCTIONS.items() for name in names.split()}
    names = declared([f'"{path}"' for path in headers])
    if not set(known) <= names:
        raise ValueError("library use: 本机 C 库没有声明 " + "、".join(sorted(set(known) - names)))
    # Names with an underscore in front implement macros such as errno and assert.
    harmless = declared([f"<{name}>" for name in HARMLESS_C_HEADERS]) | HARMLESS_FUNCTIONS
    names = {name for name in names - harmless if not name.startswith("_")}
    return {name: known.get(name, "platform") for name in sorted(names | set(known))}


def guard_text(functions, headers, stdio):
    """
    Returns the header that takes the restricted names out of the library and leaves marked ones, which the compiler reports.

    Clang does not report a deprecated name inside a declaration that is deprecated itself, so nothing that a source can define
    may carry that mark, and the deprecations that the library and the source contain mean nothing.
    """
    def rename(names):
        return [f"#define {name} multisim_{name}" for name in names]

    def restore(names):
        return [f"#undef {name}" for name in names]

    def variable(name, key):
        return f'extern CLASS("{key}") const multisim_function {name};'

    classes = [(key, *entry.rpartition(":")[::2]) for key, entries in CLASSES.items() for entry in entries]
    functions = {name: key for name, key in functions.items() if name != BUILTIN}
    late = [name for name in functions if CALLED_BY_LIBRARY.match(name)]
    hidden = [name for names in HIDDEN.values() for name in names]
    lines = ['#define CLASS(key) __attribute__((__deprecated__("multisim-library:" key)))',
             '#define FUNCTION(key, name) __attribute__((__diagnose_if__(true, "multisim-library:" key ":" name, "warning")))',
             "struct multisim_function {};"]
    lines += rename(functions) + [f'#include "{path}"' for path in headers] + restore(functions)
    lines += rename(late) + ['extern "C" {', *(variable(name, functions[name]) for name in functions if name not in late), "}"]
    lines.append(f'extern "C" FUNCTION("platform", "{BUILTIN}") decltype(::{BUILTIN}) {BUILTIN};')
    lines += rename([name for _, _, name in classes] + hidden)
    # The header <cstdio> would bring the variable remove into std, where <algorithm> declares templates of that name.
    lines += ["#include <bits/c++config.h>", "#define _GLIBCXX_CSTDIO 1"]
    lines += [f"namespace {space} {{ using ::{name}; }}" for name in stdio if name != "remove" for space in ("std", "__gnu_cxx")]
    lines += [f"#define {name} multisim_ignored" for name in SILENCING_ATTRIBUTES]
    lines += [f'#define {name} FUNCTION("{key}", "{name}") {name}' for name, key in MEMBERS.items()]
    lines += [CLOCKS, NAMED_LOCALES, REMOVE, allowed_headers()]
    lines += restore([*MEMBERS, *(name for _, _, name in classes), *hidden, *late])
    lines += ["#pragma push_macro(\"__deprecated__\")", "#undef __deprecated__", "namespace std { class multisim_jthread; }"]
    lines += [f'namespace std{space and "::" + space} {{ using {name} CLASS("{key}") = multisim_{name}; }}'
              for key, space, name in classes]
    lines += [f"namespace {space} {{ {variable(name, key)} }}" for space, names in HIDDEN.items() for name, key in names.items()]
    lines += ['extern "C" {', *(variable(name, functions[name]) for name in late), "}"]
    lines += [f'namespace std {{ extern CLASS("{functions["remove"]}") const multisim_remove_algorithm remove; }}']
    lines += ["#pragma pop_macro(\"__deprecated__\")", "#undef CLASS", "#undef FUNCTION"]
    lines.append("#define _Pragma(text)")
    return "\n".join(lines) + "\n"


class Analyzer:
    """Compiles production files against the marked standard library and collects what the compiler reports."""

    def __init__(self, compiler, output):
        self.flags = [compiler, *FLAGS, "-Wno-everything", "-Wdeprecated-declarations", "-Wuser-defined-warnings", "-fno-caret-diagnostics",
                      "-ferror-limit=0"]
        header = Path(output) / "library_guard.h"
        self.macros, headers = surroundings([compiler, *FLAGS])
        self.functions = restricted_functions([compiler, *FLAGS], headers)
        text = subprocess.run([compiler, *FLAGS, "-E", "-P", "-x", "c++", "-"], input="#include <cstdio>\n", capture_output=True,
                              text=True, check=True).stdout
        header.write_text(guard_text(self.functions, headers, dict.fromkeys(re.findall(r"\busing ::(\w+);", text))))
        self.guard = Path(output) / "library_guard.pch"
        # Reading the library once and reusing it keeps the whole check at a few seconds.
        done = subprocess.run([*self.flags, "-x", "c++-header", str(header), "-o", str(self.guard)],
                              capture_output=True, text=True)
        if done.returncode:
            errors = "\n".join(line for line in done.stderr.splitlines() if "error:" in line)
            raise ValueError("library use: 受限名称与本机标准库不匹配，行为检查无法进行\n" + errors[:2000])

    def reports(self, source, unit, replaced=None, content=None):
        """
        Returns (errors, {(file, line, name, capability)}) for one file and the project headers that it includes.

        content stands in for the file replaced; its lines have the same numbers. A restricted name that is used also stops the
        compiler, because only a mark is left of it; what was reported until then counts.
        """
        with tempfile.TemporaryDirectory(dir=self.guard.parent) as directory:
            remap = []
            if content is not None:
                other = Path(directory) / "content"
                other.write_text(content)
                remap = ["-Xclang", "-remap-file", "-Xclang", f"{replaced};{other}"]
            done = subprocess.run([*self.flags, *remap, "-include-pch", str(self.guard), "-I", str(source), "-x", "c++",
                                   "-fsyntax-only", str(unit)], capture_output=True, text=True)
        errors = "\n".join(line for line in done.stderr.splitlines() if "error:" in line)
        found = set()

        @lru_cache(maxsize=None)
        def lines(path):
            text = content if content is not None and Path(path) == Path(replaced) else Path(path).read_text()
            return text.split("\n")

        @lru_cache(maxsize=None)
        def code_lines(path):
            from check_structure import logical_code, without_strings
            return without_strings(logical_code("\n".join(lines(path)))).split("\n")

        for path, line, column, symbol, key, function, macro in re.findall(
                r"^(.+?):(\d+):(\d+): warning: (?:'([^']*)' is deprecated: )?multisim-library:(\w+)(?::(\w+))?[^\n]*"
                r"(\n[^\n]*: note: expanded from macro)?", done.stderr, re.M):
            if not Path(path).resolve().is_relative_to(source.resolve()):
                continue
            rest = lines(path)[int(line) - 1].encode()[int(column) - 1:].decode(errors="replace")
            # The text at the place says nothing about a name that stands in the body of a macro.
            # Without comments and strings, whose commas are no arguments. A place that moves with them counts as the file function.
            if symbol == "remove" and is_algorithm("\n".join(code_lines(path)[int(line) - 1:])[int(column) - 1:]):
                continue
            if function or macro or not HARMLESS_MEMBER.match(rest):
                name = Path(path).resolve().relative_to(source.resolve()).as_posix()
                found.add((name, int(line), function or re.sub(r"<.*", "", symbol), key))
        # Where only a type, a function or its address can stand, the compiler stops at the variable without a word about the mark.
        restricted_names = {**self.functions, **{name: key for names in HIDDEN.values() for name, key in names.items()}}
        for path, line, error in re.findall(r"^(.+?):(\d+):\d+: error: ([^\n]*)", done.stderr, re.M):
            if not Path(path).resolve().is_relative_to(source.resolve()):
                continue
            words = re.findall(r"'(\w+)'", error)
            if "multisim_function" in error:
                words += re.findall(r"\w+", lines(path)[int(line) - 1])
            if "multisim_remove_algorithm" in error:
                words.append("remove")
            symbols = [word for word in words if word in restricted_names]
            if symbols:
                name = Path(path).resolve().relative_to(source.resolve()).as_posix()
                found |= {(name, int(line), symbol, restricted_names[symbol]) for symbol in symbols}
        return errors or done.returncode and f"exit {done.returncode}", found


def words(compiler, text):
    """
    Returns (starts a line, spelling) of the words, numbers and signs that the compiler reads, without comments and strings.

    The first field tells a directive from any other use of its sign.
    """
    done = subprocess.run([compiler, "-std=c++17", "-x", "c++", "-fsyntax-only", "-Xclang", "-dump-raw-tokens", "-"], input=text,
                          capture_output=True)
    found, first = [], False
    for kind, spelling, flags in re.findall(r"^(\w+) '([\s\S]*?)'\t([^\n]*?)(?:\[UnClean='[\s\S]*?'\])?\tLoc=<[^\n]*>$",
                                            done.stderr.decode(), re.M):
        first |= "[StartOfLine]" in flags  # A blank or comment at the start of a line carries the mark for what follows.
        if kind.endswith("string_literal") or kind == "unknown" and spelling.lstrip("uUL8").startswith('"'):
            spelling = spelling.rpartition('"')[2] if kind != "unknown" else ""
        if kind != "comment" and spelling.strip(" \t\n\r\f\v\0"):
            found.append((first, spelling))
            first = False
    return found


@lru_cache(maxsize=None)  # The self-tests look at the same files many times.
def strange_characters(data):
    """Returns (line, character) of everything that looks like a blank or like nothing, except the usual blanks."""
    text = data.decode().removeprefix("\ufeff")
    strange = {char for char in set(text) if char not in " \n\t\f\v\0" and unicodedata.category(char)[0] in "CZ"}
    return [(number, char) for number, line in enumerate(text.split("\n"), 1) for char in sorted(strange & set(line))] if strange else []


def unreadable(name, data):
    """Refuses characters that compiler and text checks may take differently."""
    return [problem("LIB-TEXT", f"{name}:{line}", f"字符 U+{ord(char):04X} 不可见，编译器和检查工具对它的处理可能不同", BASIS,
                    "改用普通空格和 LF 换行") for line, char in strange_characters(data)]


def misread(compiler, name, data):
    """
    Finds a file that the text scans read differently from the compiler.

    The scans for includes, directives, card counts and key types work on text. Whatever a literal, a comment or a blank could
    hide from them shows here as a difference.
    """
    from check_structure import logical_code, without_strings
    mine, real = words(compiler, without_strings(logical_code(data.decode())).encode()), words(compiler, data)
    if mine == real:
        return []
    place = next((index for index, pair in enumerate(zip(mine, real)) if pair[0] != pair[1]), min(len(mine), len(real)))
    return [problem("LIB-TEXT", name, f"编译器读到的内容与文本检查不同，从“{' '.join(word for _, word in real[place:place + 6])}”附近开始，"
                    "其余规则可能漏检", BASIS, "把该处的注释、引号或续行改成普通写法")]


def builds(code, taken=frozenset()):
    """
    Returns (choice, text) of every way in which the conditions of a file can turn out; a choice is a set of (line, branch).

    One build takes one branch of every condition, and the checks have to see all of them, together with what a macro means in
    each. The texts replace the conditions by constants. The include guard of a header is no condition, unless its macro is
    taken: then another file or the library may have switched the whole content off.
    """
    from check_structure import DIRECTIVE, without_strings
    lines = code.split("\n")
    word = re.compile(DIRECTIVE + r"(ifdef|ifndef|if|elifdef|elifndef|elif|else|endif|define|error)\b[^\w\n]*(\w*)")
    marks = [(number, *match.groups()) for number, line in enumerate(without_strings(code).split("\n"))
             for match in [word.match(line)] if match]
    groups, around, complete = [], [], set()  # The lines of every condition, the open conditions, and those with an #else.
    for number, kind, _ in marks:
        if kind in ("if", "ifdef", "ifndef"):
            around.append(len(groups))
            groups.append([number])
        elif kind.startswith("el") and around:
            groups[around[-1]].append(number)
            complete |= {around[-1]} if kind == "else" else set()
        elif kind == "endif" and around:
            around.pop()
    if len(marks) > 2 and [marks[0][1], marks[1][1], marks[-1][1]] == ["ifndef", "define", "endif"] and \
            marks[0][2] == marks[1][2] and len(groups[0]) == 1 and marks[0][2] not in taken:
        groups, complete = groups[1:], {group - 1 for group in complete}
    options = [range(len(starts) + (group not in complete)) for group, starts in enumerate(groups)]
    if prod(map(len, options)) > MOST_BUILDS:
        raise ValueError(f"{len(groups)} 个条件编译有超过 {MOST_BUILDS} 种组合，无法逐一检查。拆分文件或减少条件")
    for choice in product(*options) if groups else ():
        text = list(lines)
        for number, kind, _ in marks:
            if kind == "error":
                text[number] = ""
        for starts, taken in zip(groups, choice):
            for index, number in enumerate(starts):
                text[number] = f"#{'elif' if index else 'if'} {int(index == taken)}"
        yield frozenset((starts[taken] + 1, taken) for starts, taken in zip(groups, choice) if taken < len(starts)), "\n".join(text)


def silencers(name, code, functions):
    """Finds directives and operators that would hide a use from the compiler report, rename it or move it to another place."""
    from check_structure import DIRECTIVE, without_strings
    text = without_strings(code)
    allowed = r"(?!(?:" + "|".join(sorted(DIRECTIVES)) + r")\b|pragma\s+once\s*$|$)"
    renamed = "|".join([HARMLESS_NAMES, *(entry.rpartition(":")[2] for entries in CLASSES.values() for entry in entries),
                        *(name for names in HIDDEN.values() for name in names), *functions])
    reserved = r"(?:define\s+(?:" + renamed + r")\b|[^\n]*\b(?:multisim_ignored|" + "|".join(SILENCING_ATTRIBUTES) + r")\b)"
    pattern = re.compile(DIRECTIVE + "(?:" + allowed + "|" + reserved + r")[^\n]*|\b_Pragma\b", re.M)
    return [problem("LIB-SUPPRESS", f"{name}:{text.count(chr(10), 0, match.start()) + 1}",
                    f"{' '.join(match[0].split())} 会让编译器不再报告受限能力，或报告到错误的位置", BASIS, "删除该指令，修正它所掩盖的警告")
            for match in pattern.finditer(text)]


def reserved_names(name, code):
    """Refuses names that belong to the compiler and to the inside of the library, and names put together so that no scan reads them."""
    from check_structure import without_strings
    text = without_strings(code)
    return [problem("LIB-RESERVED", f"{name}:{text.count(chr(10), 0, match.start()) + 1}",
                    f"{match[0]} 是保留给编译器和标准库内部的名字，或用 ## 拼接的名字。它会绕过公开接口上的检查", BASIS,
                    "使用标准库的公开接口，并直接写出名字")
            for match in re.finditer(r"(?<!\w)(?!(?:" + STANDARD_MACROS + r")\b)(?:__|_[A-Z])\w*|##|%:%:", text)]


def written_uses(name, code):
    """Finds what the marks cannot carry: assembly, and functions that a file declares for C itself."""
    from check_structure import without_strings
    text, found = without_strings(code), []
    for symbol, pattern, place in (("asm", r"\basm\b", text), ('extern "C"', r'\bextern[ \t]*(?="|\n|$)', code)):
        found += [(match.start(), symbol, "platform") for match in re.finditer(pattern, place)]
    return {(name, code.count("\n", 0, start) + 1, symbol, key) for start, symbol, key in found}


def compiled_units(codes):
    """Returns {file: files that are compiled along with it} of all source files and of the headers that none of them includes."""
    from check_structure import includes_of

    def reach(start):
        found, pending = set(), [start]
        while pending:
            name = pending.pop()
            if name in codes and name not in found:
                found.add(name)
                for _, operand in includes_of(codes[name]):
                    included = operand.strip(' "')
                    pending += [included, os.path.normpath(Path(name).parent / included)]
        return found

    units = {}
    for name in sorted(codes, key=lambda name: (name.endswith((".h", ".hpp")), name)):
        if not any(name in reached for reached in units.values()):
            units[name] = reach(name)
    return units


def check_library_use(source, files, analyzer, only=None):
    """
    Rejects restricted behavior in production files.

    files maps names relative to source to paths; only limits the check to some of them.
    """
    from check_structure import logical_code  # That module imports include_finding from this one.
    source, found = Path(source), []
    codes = {name: logical_code(files[name].read_text()) for name in sorted(only or files)}
    units = {name: {name} for name in only} if only else compiled_units(codes)
    jobs, branches = [(name, None, None, None) for name in units], set()
    defined = Counter(macro for code in codes.values() for macro in set(re.findall(r"\bdefine\s+(\w+)", code)))
    taken = analyzer.macros | {macro for macro, count in defined.items() if count > 1}
    for name, code in codes.items():
        try:
            for choice, text in builds(code, taken):
                branches |= {(name, *branch) for branch in choice}
                jobs += [(unit, name, choice, text) for unit in {name} | {unit for unit, reached in units.items() if name in reached}]
        except ValueError as error:
            found.append(problem("LIB-BRANCHES", name, str(error), BASIS, "用普通的有类型表达式代替条件编译"))
    with ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        results = list(pool.map(lambda job: analyzer.reports(source, files[job[0]], files.get(job[1]), job[3]), jobs))
        found += [row for rows in pool.map(lambda name: misread(analyzer.flags[0], name, files[name].read_bytes()), codes)
                  for row in rows]
    for name in codes:
        found += unreadable(name, files[name].read_bytes())
    seen = {use for _, uses in results for use in uses if (use[0], use[2]) not in APPROVED_USE}
    for (unit, name, choice, _), (errors, uses) in zip(jobs, results):
        if choice is None and errors and not seen & uses:
            found.append(problem("LIB-BUILD", unit, f"无法编译，行为检查没有结果\n{str(errors)[:2000]}", BASIS, "先让文件通过编译"))
        if unit == name and not errors:
            branches -= {(name, *branch) for branch in choice}
    seen |= set().union(*(written_uses(name, code) for name, code in codes.items()))
    found += [problem("LIB-BRANCHES", f"{name}:{line}", "这个条件分支在任何组合下都无法编译，没有检查到", BASIS,
                      "修正或删除该分支") for name, line, _ in sorted(branches)]
    for name, code in codes.items():
        found += silencers(name, code, analyzer.functions) + reserved_names(name, code)
    found += [restricted(f"{name}:{line}", symbol, key) for name, line, symbol, key in sorted(seen)]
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
