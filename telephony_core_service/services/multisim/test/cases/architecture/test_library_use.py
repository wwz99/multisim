#!/usr/bin/env python3
"""Shows that ordinary library use passes and that every restricted behavior is still found, however it is written."""

import sys as _sys
from pathlib import Path as _Path
_TEST_ROOT = next(p for p in _Path(__file__).resolve().parents if (p / "scripts/_paths.py").is_file())
_sys.path.insert(0, str(_TEST_ROOT / "scripts"))
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.dont_write_bytecode = True
import check_library_use as library
from check_structure import SOURCE

ALLOWED = {
    "timeout": """#include <chrono>
        using namespace std::chrono_literals;
        constexpr auto PIN_TIMEOUT = std::chrono::seconds(20);
        const auto timeout = std::chrono::milliseconds(500);
        auto Convert(std::chrono::microseconds value) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(value) + timeout + 5ms;
        }""",
    "deadline_from_a_port": """#include <chrono>
        struct Deadline { std::chrono::steady_clock::time_point end; std::chrono::steady_clock::duration left; };""",
    "containers": """#include <deque>
        #include <forward_list>
        #include <list>
        #include <numeric>
        #include <queue>
        #include <stack>
        #include <unordered_map>
        #include <unordered_set>
        int Sum(const std::unordered_map<int, int> &rows, std::queue<int> waiting) {
            std::deque<int> values;
            for (const auto &row : rows) { values.push_back(row.second + waiting.front()); }
            return std::accumulate(values.begin(), values.end(), 0);
        }""",
    "algorithms_and_text": """#include <algorithm>
        #include <cassert>
        #include <cctype>
        #include <cerrno>
        #include <charconv>
        #include <cmath>
        #include <cstdio>
        #include <cstdlib>
        #include <cstring>
        #include <iomanip>
        #include <list>
        #include <sstream>
        #include <string>
        #include <vector>
        std::string Hex(int value) {
            std::ostringstream text;
            text.imbue(std::locale::classic());
            text << std::hex << std::setw(2) << std::setfill('0') << value;
            return text.str();
        }
        void Clean(std::vector<int> &rows, char *text, std::size_t size) {
            rows.erase(std::remove(rows.begin(), rows.end(), std::abs(-1)), rows.end());
            rows.erase(std::remove(
                rows.begin(), rows.end(), std::pair<int, int>(1, 2).first), rows.end());
            std::list<int> chain; chain.remove(1);
            std::snprintf(text, size, "%d", static_cast<int>(std::strtol("7", nullptr, 10)));
            errno = 0; assert(size != 0); std::memset(text, 0, size); std::isdigit(text[0]); std::free(std::malloc(1));
        }""",
    "locks": """#include <atomic>
        #include <mutex>
        #include <shared_mutex>
        struct State {
            int Read() { std::shared_lock<std::shared_mutex> guard(rows); return count.load(); }
            void Write() { std::lock_guard<std::mutex> guard(one); std::unique_lock<std::shared_mutex> all(rows); ++count; }
            std::mutex one; std::shared_mutex rows; std::atomic<int> count {0};
        };""",
    "thread_identity": """#include <optional>
        #include <thread>
        std::optional<std::thread::id> owner;
        bool Reentrant() { return owner == std::this_thread::get_id(); }""",
    "branches": """#include <chrono>
        #ifdef OHOS_BUILD_ONLY
        // std::thread worker;
        const char *text = "std::thread"; std::chrono::steady_clock::time_point end;
        #endif""",
    "branch_that_refuses_a_build": """#include <vector>
        #if SIM_LEVEL == 1
        std::vector<int> rows;
        #elif SIM_LEVEL > 1
        #error unknown level
        #endif""",
    "comments_and_strings": """#include <string>
        // std::thread worker; std::this_thread::sleep_for(1s); pthread_create
        /* std::chrono::steady_clock::now() and std::system("reboot") */
        const std::string text = "std::condition_variable #pragma clang diagnostic";
        const char16_t marks[] = {u'"', u'/', '\\'', u'*'}; int n = 1'000'000; // don't
        const char *raw = R"(std::async(std::launch::async) " usleep(1))";""",
    "language_runtime": """#include <atomic>
        #include <cmath>
        #include <cstring>
        #include <functional>
        #include <memory>
        #include <new>
        #include <string>
        struct Base { virtual ~Base() = default; virtual int Get() = 0; };
        struct Row : Base { int Get() override { static const std::string text(3, 'x'); return static_cast<int>(text.size()); } };
        struct Wide { long part[4]; };
        thread_local std::string last;
        Wide Load(const std::atomic<Wide> &row) { return row.load(); }
        int Own(int value) { return value; }
        int (*const own)(int) = Own;
        std::size_t (*const length)(const char *) = std::strlen;
        double Round(double value) { return std::floor(value) + std::fmod(value, 2.0); }
        std::unique_ptr<Base> Make() { alignas(Row) char room[sizeof(Row)]; (new (room) Row())->~Row(); return std::make_unique<Row>(); }
        std::function<int(int)> Wrap() { return [](int value) { return own(value) + __LINE__; }; }""",
    "business_names": """#include <functional>
        namespace Business {
        struct Reply { int get(); bool wait(); void join(); void detach(); static void sleep_for(int); };
        struct Port { int system(int); void exit(); long time(long *); int open(int); void remove(int); int read(); };
        void yield(); int select(int); struct thread { int id; }; struct promise { int future; }; void async(int);
        int Use(Reply reply, Port port, promise next) {
            reply.wait(); reply.join(); reply.detach(); Reply::sleep_for(1); yield(); async(select(1));
            port.exit(); port.remove(port.open(port.system(1)));
            thread steady_clock {next.future};
            return reply.get() + port.read() + steady_clock.id + static_cast<int>(port.time(nullptr));
        }
        }""",
}
FORBIDDEN = {
    "thread": ("LIB-THREAD", "#include <thread>\nvoid F() { std::thread worker([] {}); worker.detach(); }"),
    "thread_alias": ("LIB-THREAD", "#include <thread>\nusing Worker = std::thread;"),
    "thread_namespace": ("LIB-THREAD", "#include <thread>\nnamespace lib = std; void F() { lib::thread([] {}).join(); }"),
    "thread_using": ("LIB-THREAD", "#include <thread>\nusing std::thread; void F() { thread([] {}).join(); }"),
    "thread_pool": ("LIB-THREAD", "#include <thread>\n#include <vector>\n\nstd::vector<std::thread> pool;"),
    "thread_split": ("LIB-THREAD", "#include <thread>\nvoid F() { std::\\\nthread([] {}).join(); }"),
    "thread_later": ("LIB-THREAD", "#include <thread>\nstruct A { std::jthread *worker; };"),
    "thread_posix": ("LIB-THREAD", "#include <mutex>\nvoid F(void *(*run)(void *)) { pthread_t id; "
                                   "pthread_create(&id, nullptr, run, nullptr); }"),
    "sleep": ("LIB-WAIT", "#include <thread>\nvoid F() { std::this_thread::sleep_for(std::chrono::seconds(1)); }"),
    "sleep_alias": ("LIB-WAIT", "#include <thread>\nnamespace me = std::this_thread; template <typename T> void F(T t) "
                                "{ me::sleep_until(t); }\n"
                                "void G(std::chrono::steady_clock::time_point t) { F(t); }"),
    "sleep_macro": ("LIB-WAIT", "#include <thread>\n#define NAP(x) std::this_thread::sleep_for(x)\n"
                                "void F() { NAP(std::chrono::seconds(1)); }"),
    "spin": ("LIB-WAIT", "#include <thread>\nvoid F(bool &go) { while (!go) { std::this_thread::yield(); } }"),
    "condition": ("LIB-WAIT", "#include <condition_variable>\nstruct A { std::condition_variable changed; };"),
    "condition_any": ("LIB-WAIT", "#include <condition_variable>\nstruct A { std::condition_variable_any changed; };"),
    "posix_sleep": ("LIB-WAIT", "#include <ctime>\nvoid F(timespec t) { nanosleep(&t, nullptr); }"),
    "clock": ("LIB-CLOCK", "#include <chrono>\nauto F() { return std::chrono::steady_clock::now(); }"),
    "clock_alias": ("LIB-CLOCK", "#include <chrono>\nusing Clock = std::chrono::high_resolution_clock;"),
    "clock_argument": ("LIB-CLOCK", "#include <chrono>\ntemplate <typename C> auto Now() { return C::now(); }\n"
                                    "auto start = Now<std::chrono::system_clock>();"),
    "clock_without_header": ("LIB-CLOCK", "#include <mutex>\nauto F() { return std::chrono::steady_clock::now(); }"),
    "clock_of_a_time": ("LIB-CLOCK", "#include <chrono>\nauto F(std::chrono::steady_clock::time_point t) "
                                     "{ return decltype(t)::clock::now(); }"),
    "own_declaration": ("LIB-WAIT", "extern \"C\" unsigned int sleep(unsigned int);\nvoid F() { sleep(1); }"),
    "clock_c": ("LIB-CLOCK", "#include <ctime>\nauto F() { return std::time(nullptr); }"),
    "process": ("LIB-PROCESS", "#include <cstdlib>\nvoid F() { std::system(\"reboot\"); }"),
    "process_exit": ("LIB-PROCESS", "#include <cstdlib>\nvoid F() { std::exit(1); }"),
    "process_end": ("LIB-PROCESS", "#include <exception>\nvoid F() { std::terminate(); }"),
    "environment": ("LIB-PROCESS", "#include <cstdlib>\nauto F() { return std::getenv(\"SIM\"); }"),
    "file": ("LIB-FILE", "#include <cstdio>\nauto F() { return std::fopen(\"/data/sim\", \"r\"); }"),
    "file_remove": ("LIB-FILE", "#include <cstdio>\nvoid F() { std::remove(\"/data/sim\"); }"),
    "console": ("LIB-CONSOLE", "#include <cstdio>\nvoid F() { std::printf(\"sim\"); }"),
    "console_character": ("LIB-CONSOLE", "#include <cstdio>\nvoid F() { std::fputc(65, stdout); }"),
    "console_block": ("LIB-CONSOLE", "#include <cstdio>\nvoid F() { std::fwrite(\"sim\", 1, 3, stdout); }"),
    "console_wide": ("LIB-CONSOLE", "#include <cwchar>\nvoid F() { std::wprintf(L\"sim\"); }"),
    "console_descriptor": ("LIB-CONSOLE", "#include <cstdio>\nvoid F() { dprintf(1, \"sim\"); }"),
    "directory": ("LIB-FILE", "#include <cstdlib>\nvoid F(char *name) { mkdtemp(name); }"),
    "platform_lock": ("LIB-PLATFORM", "#include <mutex>\nvoid F(pthread_mutex_t *rows) { pthread_mutex_lock(rows); }"),
    "platform_random": ("LIB-PLATFORM", "#include <cstdlib>\nlong F() { return random(); }"),
    "random_device": ("LIB-PLATFORM", "#include <random>\nunsigned F() { return std::random_device()(); }"),
    "process_handler": ("LIB-PROCESS", "#include <exception>\nvoid F() { std::set_terminate(nullptr); }"),
    "process_locale": ("LIB-PROCESS", "#include <locale>\nvoid F() { std::locale::global(std::locale::classic()); }"),
    "process_memory": ("LIB-PROCESS", "#include <memory_resource>\nvoid F() { std::pmr::set_default_resource(nullptr); }"),
    "hidden_by_undefinition": ("LIB-SUPPRESS", "#include <thread>\n#undef deprecated\n[[deprecated(\"old\")]] void F() "
                                               "{ std::thread([] {}).join(); }"),
    "hidden_by_definition": ("LIB-SUPPRESS", "#include <thread>\n#define __deprecated__ __deprecated__\nstd::thread *worker;"),
    "hidden_by_unavailable": ("LIB-THREAD", "#include <thread>\n__attribute__((unavailable)) void F() { std::thread([] {}).join(); }"),
    "hidden_by_line": ("LIB-SUPPRESS", "#include <condition_variable>\nint x;\n# 1 \"other.h\" 3\nstd::condition_variable changed;"),
    "hidden_by_place": ("LIB-SUPPRESS", "#include <condition_variable>\n#line 1 \"infrastructure/assembly/sim_module.h\"\nint x;"),
    # Only a build that takes the branch shows these; nothing in them can be recognized by its text alone.
    "branch_function": ("LIB-CONSOLE", "#include <cstdio>\n#if SIM_LEVEL == 2\nvoid F() { std::printf(\"sim\"); }\n#endif"),
    "branch_mixed": ("LIB-PROCESS", "#include <cstdlib>\n#if defined(SIM_A) && !defined(SIM_B)\nvoid F() { std::system(\"x\"); }\n#endif"),
    "branch_nested": ("LIB-PROCESS", "#include <cstdlib>\n#ifdef SIM_A\n#ifndef SIM_B\nint x;\n#else\nvoid F() { std::exit(1); }\n"
                                     "#endif\n#endif"),
    "branch_elif": ("LIB-PROCESS", "#include <exception>\n#if SIM_A\nint x;\n#elif SIM_B\nvoid F() { std::terminate(); }\n#else\n#endif"),
    "branch_else": ("LIB-THREAD", "#include <mutex>\n#if 1\n#else\nauto create = pthread_create;\n#endif"),
    "branch_alias": ("LIB-THREAD", "#include <thread>\nnamespace lib = std;\n#if SIM_LEVEL == 2\nusing namespace lib;\nthread *worker;"
                                   "\n#endif"),
    "branch_after_guard": ("LIB-THREAD", "#ifndef SIM_X\n#define SIM_X\n#else\n#include <thread>\nstd::thread *worker;\n#endif"),
    # Spellings of a silencing directive that the compiler accepts.
    "pragma_word_split": ("LIB-SUPPRESS", "#include <thread>\n#pragma clang diag\\\nnostic ignored \"-Wdeprecated-declarations\""),
    "pragma_split_blank": ("LIB-SUPPRESS", "#include <thread>\n#pragma clang diag\\  \nnostic ignored \"-Wdeprecated-declarations\""),
    "pragma_form_feed": ("LIB-SUPPRESS", "#include <thread>\n\f#\fpragma clang diagnostic ignored \"-Wdeprecated-declarations\""),
    "pragma_digraph": ("LIB-SUPPRESS", "#include <thread>\n%:pragma clang diagnostic ignored \"-Wdeprecated-declarations\""),
    "pragma_alias": ("LIB-SUPPRESS", "#include <thread>\n#define Q _Pragma\nQ(\"clang diagnostic ignored \\\"-Weverything\\\"\")"),
    "pragma_operator_split": ("LIB-SUPPRESS", "#include <thread>\n_Pra\\\ngma(\"clang diagnostic ignored \\\"-Weverything\\\"\")"),
    "pragma_operator_pasted": ("LIB-THREAD", "#include <thread>\n#define P(a, b) a##b\n"
                                             "P(_Pra, gma)(\"clang diagnostic ignored \\\"-Wdeprecated-declarations\\\"\")\n"
                                             "std::thread *worker;"),
    "attribute_pasted": ("LIB-THREAD", "#include <thread>\n#define P(a, b) a##b\n"
                                       "[[P(depre, cated)]] void F() { std::thread([] {}).join(); }"),
    "undefinition_split": ("LIB-SUPPRESS", "#include <thread>\n#undef depre\\\ncated\n[[deprecated]] void F();"),
    "marker_split": ("LIB-SUPPRESS", "#include <thread>\n#\\\n1 \"other.h\" 3\nstd::thread *worker;"),
    # Literals that a careless reader would take for the start of a string or comment.
    "after_raw_string": ("LIB-SUPPRESS", "#include <thread>\nconst char *raw = R\"(\")\";\n"
                                         "#pragma clang diagnostic ignored \"-Wdeprecated-declarations\"\nconst char *end = \"\";"),
    "after_digit_separator": ("LIB-SUPPRESS", "#include <thread>\nint n = 1'0; int c = '/*';\n"
                                              "#pragma clang diagnostic ignored \"-Wdeprecated-declarations\"\nint e = '*/';"),
    "after_open_quote": ("LIB-SUPPRESS", "#include <thread>\n#define SIM_A don't /*\n"
                                         "#pragma clang diagnostic ignored \"-Wdeprecated-declarations\"\n#define SIM_B don't */"),
    "after_open_double_quote": ("LIB-SUPPRESS", "#include <thread>\n#define SIM_A \" /*\n#undef deprecated\n#define SIM_B \" */"),
    "comment_in_pragma": ("LIB-SUPPRESS", "#include <thread>\n# /* a\n */ pragma clang diagnostic ignored \"-Wdeprecated-declarations\""),
    "comment_behind_pragma": ("LIB-SUPPRESS", "#include <thread>\n#pragma clang /* a\n */ diagnostic ignored \"-Weverything\""),
    "comment_in_undefinition": ("LIB-SUPPRESS", "#include <thread>\n#undef /* a\n */ deprecated\n[[deprecated]] void F();"),
    "comment_in_marker": ("LIB-SUPPRESS", "#include <thread>\n# /* a\n */ 1 \"other.h\" 3\nstd::thread *worker;"),
    "comment_in_condition": ("LIB-PROCESS", "#include <cstdlib>\n# /* a\n */ if SIM_LEVEL == 2\nvoid F() { std::system(\"x\"); }\n#endif"),
    "comment_in_definition_test": ("LIB-THREAD", "#include <thread>\n# /* a\n */ ifdef SIM_A\nstd::thread *worker;\n#endif"),
    "marker_renamed": ("LIB-SUPPRESS", "#include <thread>\n#define P(a, b) a##b\n#define multisim_ignored P(depre, cated)\n"
                                       "[[deprecated(\"x\")]] void F() { std::thread([] {}).join(); }"),
    "other_directive": ("LIB-SUPPRESS", "#include <thread>\n#pragma STDC FENV_ACCESS ON"),
    "guard_of_the_compiler": ("LIB-THREAD", "#ifndef __GLIBC__\n#define __GLIBC__ 2\n#include <thread>\nstd::thread *worker;\n#endif"),
    "guard_of_the_platform": ("LIB-THREAD", "#ifndef __x86_64__\n#define __x86_64__\n#include <thread>\nstd::thread *worker;\n#endif"),
    "macro_body": ("LIB-THREAD", "#include <thread>\n#define SIM_W std::thread([] {}).join(); std::thread\nvoid F() { SIM_W::id x; (void)x; }"),
    "macro_body_clock": ("LIB-CLOCK", "#include <chrono>\n#define SIM_W std::chrono::steady_clock::now(); std::chrono::steady_clock\n"
                                      "auto F() { SIM_W::duration x; return x; }"),
    "harmless_name_renamed": ("LIB-SUPPRESS", "#include <chrono>\n#define rep now\nauto x = std::chrono::steady_clock::rep();"),
    "clock_behind_a_time": ("LIB-CLOCK", "#include <chrono>\nauto x = std::chrono::steady_clock::time_point::clock::now();"),
    "message_catalog": ("LIB-PLATFORM", "#include <locale>\nvoid F() { bindtextdomain(\"a\", \"/data\"); }"),
    "message_facet": ("LIB-FILE", "#include <locale>\nvoid F() { std::use_facet<std::messages<char>>(std::locale::classic()); }"),
    "facet_of_a_name": ("LIB-PROCESS", "#include <locale>\nstruct A : std::ctype_byname<char> { A() : std::ctype_byname<char>(\"de\") {} };"),
    "locale_of_an_object": ("LIB-PROCESS", "#include <locale>\nvoid F() { std::locale::classic().global(std::locale::classic()); }"),
    "locale_of_a_stream": ("LIB-PROCESS", "#include <sstream>\nvoid F(std::ostream &s) { s.getloc().global(s.getloc()); }"),
    "stream_switch": ("LIB-CONSOLE", "#include <ios>\nvoid F() { std::ios_base::sync_with_stdio(false); }"),
    "notice_at_thread_exit": ("LIB-WAIT", "#include <condition_variable>\nauto notice = &std::notify_all_at_thread_exit;"),
    "unexpected": ("LIB-PROCESS", "#include <exception>\nvoid F() { std::unexpected(); }"),
    "unexpected_handler": ("LIB-PROCESS", "#include <exception>\nvoid F() { std::set_unexpected(nullptr); }"),
    "allocation_handler": ("LIB-PROCESS", "#include <new>\nvoid F() { std::set_new_handler(nullptr); }"),
    # An overloaded function, reached in ways that name no overload.
    "sleep_as_element": ("LIB-WAIT",
                          "#include <chrono>\n"
                          "#include <thread>\n"
                          "#include <vector>\n"
                          "using D = std::chrono::seconds;\n"
                          "void F(std::vector<void (*)(const D &)> &v) { v.push_back(std::this_thread::sleep_for); }"),
    "sleep_as_reference": ("LIB-WAIT",
                            "#include <chrono>\n"
                            "#include <thread>\n"
                            "#include <vector>\n"
                            "using D = std::chrono::seconds;\n"
                            "void G(void (*const &nap)(const D &)); void F() { G(std::this_thread::sleep_for); }"),
    "sleep_in_unused_function": ("LIB-WAIT",
                                 "#include <chrono>\n#include <thread>\nusing D = std::chrono::seconds;\n"
                                 "static void F() { void (&&nap)(const D &) = std::this_thread::sleep_for; nap(D(1)); }"),
    "sleep_until_bound": ("LIB-WAIT",
                           "#include <chrono>\n"
                           "#include <thread>\n"
                           "#include <vector>\n"
                           "using D = std::chrono::seconds;\n"
                           "using T = std::chrono::steady_clock::time_point; void F(T t) { void (&&nap)(const T &) = std::this_thread::sleep_until; nap(t); }"),
    "sleep_without_debug_data": ("LIB-WAIT",
                                 "#include <chrono>\n"
                                 "#include <thread>\n"
                                 "using D = std::chrono::seconds;\n"
                                 "[[gnu::nodebug]] static void F() { void (&&nap)(const D &) = std::this_thread::sleep_for; nap(D(1)); }"),
    "sleep_in_specialized_hash": ("LIB-WAIT",
                                  "#include <chrono>\n"
                                  "#include <thread>\n"
                                  "using D = std::chrono::seconds; struct X {}; struct S { void (&nap)(const D &); };\n"
                                  "template <> struct std::hash<X> { static inline S s {std::this_thread::sleep_for}; };"),
    "sleep_in_platform_branch": ("LIB-WAIT",
                                 "#include <chrono>\n"
                                 "#include <thread>\n"
                                 "#include <type_traits>\n"
                                 "template <typename T> void F(T t) { if constexpr (std::is_unsigned_v<char>) { std::this_thread::sleep_for(t); } }\n"
                                 "void G() { F(std::chrono::seconds(1)); }"),
    "sleep_in_unused_template": ("LIB-WAIT",
                                 "#include <chrono>\n"
                                 "#include <thread>\n"
                                 "template <typename T> void F(T t) { std::this_thread::sleep_for(t); }"),
    "sleep_in_unused_member": ("LIB-WAIT",
                               "#include <chrono>\n"
                               "#include <thread>\n"
                               "template <typename T> struct S { void F(T t) { using namespace std::this_thread; sleep_for(t); } };"),
    "sleep_in_generic_lambda": ("LIB-WAIT",
                                "#include <chrono>\n"
                                "#include <thread>\n"
                                "auto nap = [](auto t) { std::this_thread::sleep_for(t); };"),
    "system_in_unused_template": ("LIB-PROCESS",
                                  "#include <cstdlib>\n"
                                  "template <typename T> void F(T t) { system(t); }"),
    "remove_in_unused_template": ("LIB-FILE",
                                  "#include <cstdio>\n"
                                  "template <typename T> void F(T t) { std::remove(t); }"),
    "remove_by_using": ("LIB-FILE",
                        "#include <cstdio>\n"
                        "template <typename T> void F(T t) { using std::remove; remove(t); }"),
    "catalog_by_inheritance": ("LIB-FILE",
                               "#include <locale>\n"
                               "struct M : std::messages_byname<char> { using std::messages_byname<char>::messages_byname; };"),
    "catalog_by_reference": ("LIB-FILE",
                             "#include <locale>\n"
                             "int F(const std::messages<char> &m) { return m.open(\"sim\", std::locale::classic()); }"),
    "facet_by_name": ("LIB-PROCESS",
                      "#include <locale>\n"
                      "struct M : std::ctype_byname<char> { using std::ctype_byname<char>::ctype_byname; };"),
    "system_as_default_argument": ("LIB-PROCESS", "#include <cstdlib>\nvoid F(int (*run)(const char *) = std::system);"),
    "system_by_cast": ("LIB-PROCESS", "#include <cstdlib>\nauto run = static_cast<int (*)(const char *)>(std::system);"),
    "function_renamed": ("LIB-SUPPRESS",
                         "#define sleep_for multisim_sleep_for\n"
                         "#include <thread>\n"
                         "void F() { std::this_thread::sleep_for(std::chrono::seconds(1)); }"),
    "remove_address": ("LIB-FILE", "#include <cstdio>\nint (*drop)(const char *) = std::remove;"),
    "remove_as_template_argument": ("LIB-FILE",
                                    "#include <cstdio>\ntemplate <int (*P)(const char *)> struct B {}; B<std::remove> drop;"),
    "remove_argument": ("LIB-FILE", "#include <cstdio>\nint G(int (*)(const char *)); int F() { return G(std::remove); }"),
    "remove_owner": ("LIB-FILE",
                      "#include <cstdio>\n"
                      "#include <memory>\n"
                      "std::unique_ptr<const char, int (*)(const char *)> file(\"/data/sim\", std::remove);"),
    "remove_by_macro": ("LIB-FILE", "#include <cstdio>\n#define DROP remove\nint F() { return std::DROP(\"/data/sim\"); }"),
    "remove_by_alias": ("LIB-FILE",
                        "#include <cstdio>\n#include <type_traits>\nnamespace lib = std;\n"
                        "template <typename T> void F(T t) { if constexpr (std::is_unsigned_v<char>) { lib::remove(t); } }"),
    "remove_by_macro_of_std": ("LIB-FILE",
                               "#include <cstdio>\n#include <type_traits>\n#define LIB std\n"
                               "template <typename T> void F(T t) { if constexpr (std::is_unsigned_v<char>) { LIB::remove(t); } }"),
    "remove_by_nested_namespace": ("LIB-FILE",
                                   "#include <cstdio>\n#include <type_traits>\nnamespace sim { using namespace std; }\n"
                                   "template <typename T> void F(T t) { if constexpr (std::is_unsigned_v<char>) { sim::remove(t); } }"),
    "remove_with_commas_in_brackets": ("LIB-FILE",
                                       "#include <cstdio>\ntemplate <typename A, typename, typename> using First = A;\n"
                                       "template <typename T> void F(T t) { std::remove(static_cast<First<T, int, int>>(t)); }"),
    "remove_with_commas_in_a_comment": ("LIB-FILE", "#include <cstdio>\ntemplate <typename T> void F(T t) { std::remove(t /* , , */); }"),
    "remove_with_commas_in_a_string": ("LIB-FILE", "#include <cstdio>\ntemplate <typename T> void F(T t) { std::remove(t + \",,\"); }"),
    "c_function_renamed": ("LIB-SUPPRESS", "#define putchar multisim_putchar\n#include <stdio.h>\nvoid F() { putchar(65); }"),
    "remove_cast": ("LIB-FILE", "#include <cstdio>\nint F() { return static_cast<int (*)(const char *)>(std::remove)(\"/data/sim\"); }"),
    "own_overload": ("LIB-PROCESS",
                      "#include <cstdlib>\n"
                      "namespace sim { using ::system; void system(int); }\n"
                      "int (*run)(const char *) = sim::system;"),
    "compiler_builtin": ("LIB-RESERVED", "void F() { __builtin_printf(\"%d\", 1); }"),
    "declared_by_the_source": ("LIB-PLATFORM",
                                "extern \"C\" int epoll_wait(int, void *, int, int);\n"
                                "int F() { return epoll_wait(1, nullptr, 1, -1); }"),
    "declared_under_another_name": ("LIB-RESERVED", "int Run(const char *) __asm__(\"system\");\nint F() { return Run(\"x\"); }"),
    "assembly": ("LIB-PLATFORM", "void F() { asm volatile(\"syscall\"); }"),
    "assembly_by_reserved_name": ("LIB-RESERVED", "void F() { __asm__ volatile(\"syscall\"); }"),
    "environment_table": ("LIB-PLATFORM", "extern \"C\" char **environ;\nchar *F() { return environ[0]; }"),
    "inside_header_only": ("LIB-FILE",
                            "#include <cstdio>\n"
                            "struct A { int (*drop)(const char *) = std::remove; }; inline A Make() { return A{}; }"),
    "internal_yield": ("LIB-RESERVED", "#include <mutex>\nvoid F() { __gthread_yield(); }"),
    "internal_name_by_pasting": ("LIB-RESERVED", "#include <mutex>\n#define P(a, b) a##b\nvoid F() { P(_, _gthread_yield)(); }"),
    "internal_wait": ("LIB-RESERVED",
                      "#include <mutex>\n"
                      "void F(__gthread_cond_t *changed, __gthread_mutex_t *rows) { __gthread_cond_wait(changed, rows); }"),
    "class_renamed": ("LIB-SUPPRESS",
                       "#define condition_variable_any multisim_condition_variable_any\n"
                       "#include <condition_variable>\n"
                       "std::condition_variable_any *changed;"),
    "class_renamed_by_pasting": ("LIB-SUPPRESS",
                                  "#define P(a, b) a##b\n"
                                  "#define shared_timed_mutex P(multisim_, shared_timed_mutex)\n"
                                  "#include <shared_mutex>\n"
                                  "std::shared_timed_mutex *rows;"),
    # A function that repeats or specializes one of the library takes over its attributes.
    "inside_obsolete_function": ("LIB-THREAD", "#include <memory>\n#include <thread>\nstruct S {};\ntemplate <> std::pair<S *, std::ptrdiff_t> "
                                 "std::get_temporary_buffer<S>(std::ptrdiff_t) noexcept { std::thread([] {}).join(); return {nullptr, 0}; }"),
    "inside_obsolete_query": ("LIB-THREAD", "#include <thread>\nbool std::uncaught_exception() noexcept { std::thread([] {}).join(); return false; }"),
    "inside_restricted_function": ("LIB-THREAD", "#include <thread>\nvoid std::terminate() noexcept { std::thread([] {}).join(); }"),
    "inside_restricted_template": ("LIB-THREAD", "#include <thread>\nusing D = std::chrono::duration<int, std::ratio<7>>;\n"
                                   "template <> void std::this_thread::sleep_for(const D &) { std::thread([] {}).join(); }"),
    "inside_platform_function": ("LIB-THREAD", "#include <thread>\nint pause(void);\nextern \"C\" __attribute__((constructor)) int pause(void) "
                                 "{ std::thread([] {}).join(); return 0; }"),
    "inside_locale": ("LIB-THREAD", "#include <locale>\n#include <thread>\ndecltype(std::locale::classic()) std::locale::classic() "
                      "{ std::thread([] {}).join(); return *static_cast<std::locale *>(nullptr); }"),
    "inside_clock": ("LIB-THREAD", "#include <chrono>\n#include <thread>\nusing T = std::chrono::steady_clock::time_point;\n"
                     "T T::clock::now() noexcept { std::thread([] {}).join(); return {}; }"),
    "clock_deduced": ("LIB-CLOCK", "#include <chrono>\ntemplate <class C, class D> auto Now(std::chrono::time_point<C, D>) { return C::now(); }\n"
                      "auto x = Now(std::chrono::steady_clock::time_point{});"),
    "named_locale": ("LIB-PROCESS", "#include <locale>\nstd::locale F() { return std::locale(\"\"); }"),
    "named_locale_unnamed_type": ("LIB-PROCESS", "#include <sstream>\nvoid F(std::ostream &s) { decltype(s.getloc()) l(\"de\"); }"),
    "hidden_by_attribute": ("LIB-THREAD", "#include <thread>\n[[deprecated(\"old\")]] void F() { std::thread([] {}).join(); }"),
    "hidden_by_gnu_attribute": ("LIB-THREAD", "#include <thread>\n__attribute__((__deprecated__)) void F() "
                                              "{ std::thread([] {}).join(); }"),
    "hidden_by_pragma": ("LIB-SUPPRESS", "#include <thread>\n#pragma clang diagnostic ignored \"-Wdeprecated-declarations\"\n"
                                         "void F() { std::thread([] {}).join(); }"),
    "hidden_by_split_pragma": ("LIB-SUPPRESS", "#include <thread>\n#pragma GCC \\\n  system_header\nstd::thread *worker;"),
    "hidden_by_operator": ("LIB-SUPPRESS", "#include <thread>\n_Pragma(\"clang diagnostic ignored \\\"-Weverything\\\"\")\n"
                                           "std::thread *worker;"),
    "other_platform": ("LIB-THREAD", "#include <thread>\n#ifdef OHOS_BUILD_ONLY\nstd::thread *worker;\n#endif"),
    "other_value": ("LIB-CLOCK", "#include <chrono>\n#if OHOS_BUILD_LEVEL == 2\nauto now = std::chrono::steady_clock::now();\n#endif"),
    "other_system": ("LIB-THREAD", "#include <thread>\n#ifndef __linux__\nstd::thread *worker;\n#endif"),
    "timed_lock": ("LIB-WAIT", "#include <mutex>\nstruct A { std::timed_mutex rows; };"),
    "timed_shared_lock": ("LIB-WAIT", "#include <shared_mutex>\nusing Lock = std::shared_timed_mutex;"),
    "other_branch": ("LIB-CLOCK", "#include <chrono>\n#if !defined(OHOS_BUILD_ONLY)\nauto now = std::chrono::steady_clock::now();"
                                  "\n#else\nint now;\n#endif"),
}


class LibraryUse(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="multisim-library-negative-")
        cls.root = Path(cls.temporary.name)
        cls.analyzer = library.Analyzer("clang++", cls.root)

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def check(self, contents):
        """Returns ({name: {(rule, line)}}, message) of the given files, written as business sources of one tree."""
        with tempfile.TemporaryDirectory(dir=self.root) as directory:
            files = {name: Path(directory) / name for name in contents}
            for name, path in files.items():
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(contents[name] + "\n")
            try:
                library.check_library_use(Path(directory), files, self.analyzer)
                message = ""
            except ValueError as error:
                message = str(error)
        found = {}
        for rule, name, line in re.findall(r"^\[(LIB-\w+)\] (\S+?):(\d+)：", message, re.M):
            found.setdefault(name, set()).add((rule, int(line)))
        self.assertEqual(bool(message), bool(found), message)
        return found, message

    def test_ordinary_use_passes(self):
        found, message = self.check({f"card/{name}.cpp": text for name, text in ALLOWED.items()})
        self.assertEqual({}, found, message)

    def test_restricted_behavior_is_found_in_every_spelling(self):
        found, message = self.check({f"card/{name}.cpp": text for name, (_, text) in FORBIDDEN.items()})
        for name, (rule, _) in FORBIDDEN.items():
            with self.subTest(case=name):
                self.assertIn(rule, {row[0] for row in found.get(f"card/{name}.cpp", ())}, message)

    def test_every_function_of_the_c_library_is_harmless_or_reported(self):
        """Compares with the C library itself, so that a function nobody has thought of cannot be missing."""
        functions = self.analyzer.functions
        self.assertGreater(len(functions), 300)
        self.assertFalse(library.HARMLESS_FUNCTIONS & set(functions))
        # The names that the C++ headers offer in namespace std as well; std::remove is overloaded and has a case of its own.
        text = "".join(f"#include <{name}>\n" for name in ("cstdio", "cstdlib", "ctime", "cwchar", "clocale"))
        done = subprocess.run(["clang++", *library.FLAGS, "-E", "-P", "-x", "c++", "-"], input=text, text=True,
                              capture_output=True, check=True)
        standard = set(re.findall(r"\busing ::(\w+);", done.stdout)) & set(functions) - {"remove"}
        self.assertLessEqual({"fputc", "fwrite", "wprintf", "time", "system"}, standard)
        rows = [(functions[name], f"::{name}") for name in functions] + [(functions[name], f"std::{name}") for name in standard]
        # Taking the address needs no arguments.
        lines = [f"auto use{index} = &{name};" for index, (_, name) in enumerate(rows)]
        found, message = self.check({"card/all.cpp": text + "#include <mutex>\n" + "\n".join(lines)})
        reported = found.get("card/all.cpp", set())
        self.assertEqual([], [name for index, (key, name) in enumerate(rows)
                              if (f"LIB-{key.upper()}", index + 7) not in reported], message[:300])

    def test_no_allowed_header_brings_a_function_that_nobody_judged(self):
        """Takes the names from the declarations of all allowed headers, not from the headers that the check looks at."""
        done = subprocess.run(["clang++", *library.FLAGS, "-x", "c++", "-fsyntax-only", "-Xclang", "-ast-list", "-"],
                              input=library.allowed_headers(), text=True, capture_output=True, check=True)
        harmless = library.HARMLESS_FUNCTIONS
        names = {name for name in done.stdout.split("\n") if re.fullmatch(r"[A-Za-z]\w*", name)}
        self.assertLessEqual({"bindtextdomain", "pthread_create", "snprintf"}, names)
        names = sorted(names - set(self.analyzer.functions))
        lines = "".join(f"static_assert(!std::is_function_v<decltype(::{name})>);\n" for name in names)
        done = subprocess.run(["clang++", *library.FLAGS, "-ferror-limit=0", "-fno-spell-checking", "-x", "c++", "-fsyntax-only", "-"],
                              input=library.allowed_headers() + "#line 1 \"names\"\n" + lines, text=True, capture_output=True)
        left = {names[int(line) - 1] for line in re.findall(
            r"^names:(\d+):\d+: error: (?:static assertion failed|reference to overloaded function)", done.stderr, re.M)}
        judged = subprocess.run(["clang++", *library.FLAGS, "-x", "c++", "-fsyntax-only", "-Xclang", "-ast-list", "-"], text=True,
                                input="".join(f"#include <{name}>\n" for name in library.HARMLESS_C_HEADERS), capture_output=True,
                                check=True)
        self.assertLessEqual({"strlen", "abs"}, left)  # The comparison itself works, also for overloaded names.
        self.assertEqual(set(), left - harmless - set(judged.stdout.split("\n")))

    def test_text_that_the_scans_read_differently_is_refused(self):
        import check_structure
        text = b"#define SIM_A don't /*\n#include \"x.h\"\n#define SIM_B don't */\nint n = 1'0;\n"
        self.assertEqual([], library.misread("clang++", "card/a.cpp", text))
        with mock.patch.object(check_structure, "logical_code", lambda text: re.sub(r"/\*[\s\S]*?\*/", "", text)):
            self.assertEqual(["LIB-TEXT"], [row["rule"] for row in library.misread("clang++", "card/a.cpp", text)])
        # The words are the same here, but only the compiler sees one directive.
        text = b"# /* a\n */ include \"x.h\"\n"
        self.assertEqual([], library.misread("clang++", "card/a.cpp", text))
        with mock.patch.object(check_structure, "logical_code", lambda text: text.replace("/* a", "").replace("*/", "")):
            self.assertEqual(["LIB-TEXT"], [row["rule"] for row in library.misread("clang++", "card/a.cpp", text)])

    def test_characters_that_are_read_in_two_ways_are_refused(self):
        silence = "#pragma clang diagnostic ignored \"-Wdeprecated-declarations\"\nstd::thread *worker;"
        for text, line in (("#include <thread>\n\u180e" + silence, 2), ("int a;\n\u00a0int b;", 2), ("int a; // \u200b", 1),
                           ("#include <thread>\n#pragma clang diag\\\n\rnostic ignored \"-Weverything\"\nstd::thread *worker;", 3)):
            with self.subTest(text=text):
                path = self.root / "strange.cpp"
                path.write_bytes(text.encode())
                self.assertIn(f"[LIB-TEXT] strange.cpp:{line}：", self.refused({"strange.cpp": path}))
        path.write_bytes("\ufeff#pragma once\n// 中文注释，全角标点。\n#define SIM_A /* a\n b */ 1\n#undef SIM_A\n".encode())
        library.check_library_use(self.root, {"strange.cpp": path}, self.analyzer)

    def test_library_class_with_a_restriction_cannot_be_reopened(self):
        """What a source defines for such a class would otherwise be a place that the compiler treats as part of the library."""
        for text in ("template <> std::condition_variable_any::condition_variable_any() { std::thread([] {}).join(); }",
                     "struct S {}; template <> std::thread::thread(S &&) { std::thread([] {}).join(); }",
                     "struct F {}; using L = std::decay_t<decltype(std::locale::classic())>; "
                     "template <> L::locale(const L &, F *) { std::thread([] {}).join(); }",
                     "struct M { void lock(); void unlock(); }; "
                     "template <> void std::condition_variable_any::wait(M &) { std::thread([] {}).join(); }"):
            with self.subTest(text=text):
                path = self.root / "reopened.cpp"
                path.write_text("#include <condition_variable>\n#include <locale>\n#include <thread>\n" + text + "\n")
                self.refused({"reopened.cpp": path})

    def refused(self, files):
        with self.assertRaises(ValueError) as caught:
            library.check_library_use(self.root, files, self.analyzer)
        return str(caught.exception)

    def test_place_reason_and_mechanism_are_stated(self):
        found, message = self.check({"card/late.cpp": "#include <chrono>\n\nauto F() { return std::chrono::steady_clock::now(); }"})
        self.assertEqual({"card/late.cpp": {("LIB-CLOCK", 3)}}, found)
        for part in ("steady_clock", "时间来源无法由测试控制", "依据：docs/MultiSIM_CPP_Coding_Standard.md#standard-library", "宿主端口"):
            self.assertIn(part, message)

    def test_restricted_headers_do_not_arrive_with_an_allowed_one(self):
        # Their content is not marked, so using it without the refused include has to fail as unknown.
        for text in ("std::async([] {});", "std::promise<int> *p;", "std::ofstream file(\"sim\");", "std::cout << 1;",
                     "std::filesystem::path *path;", "std::longjmp(*(std::jmp_buf *)nullptr, 1);"):
            with self.subTest(text=text), self.assertRaisesRegex(ValueError, "无法编译"):
                source = self.root / "transitive.cpp"
                source.write_text("#include <algorithm>\nvoid F() { " + text + " }\n")
                library.check_library_use(self.root, {"transitive.cpp": source}, self.analyzer)

    def test_header_that_no_source_includes_is_checked(self):
        found, message = self.check({"card/alone.h": "#include <thread>\ninline void F() { std::thread([] {}).join(); }",
                                     "card/used.h": "#include <thread>\ninline std::thread *worker;",
                                     "card/user.cpp": '#include "used.h"'})
        self.assertEqual({"card/alone.h": {("LIB-THREAD", 2)}, "card/used.h": {("LIB-THREAD", 2)}}, found, message)

    def test_header_of_a_branch_that_no_build_takes_is_checked(self):
        found, message = self.check({"card/hidden.h": "#include <thread>\ninline void F() { std::thread([] {}).join(); }",
                                     "card/user.cpp": '#if SIM_LEVEL == 2\n#include "hidden.h"\n#endif'})
        self.assertEqual({"card/hidden.h": {("LIB-THREAD", 2)}}, found, message)

    def test_macro_of_another_file_is_seen_in_every_meaning(self):
        kind = "#include <thread>\n#if SIM_LEVEL == 2\n#define SIM_KIND std::thread\n#else\n#define SIM_KIND int\n#endif"
        found, message = self.check({"card/kind.h": kind, "card/user.cpp": '#include "kind.h"\nSIM_KIND *value;'})
        self.assertEqual({"card/user.cpp": {("LIB-THREAD", 2)}}, found, message)
        # The same within one file, where the use stands in a condition of its own.
        found, message = self.check({"card/one.cpp": kind + "\n#if SIM_USE == 1\nint x;\n#else\nSIM_KIND *value;\n#endif"})
        self.assertEqual({"card/one.cpp": {("LIB-THREAD", 10)}}, found, message)

    def test_guard_that_two_files_share_does_not_hide_the_second(self):
        text = "#ifndef SIM_KIND_H\n#define SIM_KIND_H\n%s\n#endif"
        found, message = self.check({"card/a.h": text % "int a;", "card/b.h": text % "#include <thread>\nstd::thread *b;",
                                     "card/user.cpp": '#include "a.h"\n#include "b.h"'})
        self.assertEqual({"card/b.h": {("LIB-THREAD", 4)}}, found, message)

    def test_reports_of_a_build_that_fails_count(self):
        kind = "#include <thread>\n#if SIM_LEVEL == 2\n#define SIM_KIND std::thread\n#define SIM_SIZE SIM_LEVEL\n#else\n" \
               "#define SIM_KIND int\n#define SIM_SIZE 1\n#endif"
        found, message = self.check({"card/kind.h": kind, "card/user.cpp": '#include "kind.h"\nSIM_KIND *value;\nint n = SIM_SIZE;'})
        self.assertEqual({"card/user.cpp": {("LIB-THREAD", 2)}}, found, message)

    def test_builds_that_cannot_exist_are_no_error_but_every_branch_is_needed(self):
        found, message = self.check({"card/a.cpp": "#ifdef SIM_A\nint x;\n#endif\n#ifndef SIM_A\nint x;\n#endif"})
        self.assertEqual({}, found, message)
        found, message = self.check({"card/a.cpp": "#ifdef SIM_A\nUnknown x;\n#endif"})
        self.assertEqual({"card/a.cpp": {("LIB-BRANCHES", 1)}}, found, message)
        with self.assertRaisesRegex(ValueError, "LIB-BRANCHES.*超过"):
            path = self.root / "many.cpp"
            path.write_text("".join(f"#ifdef SIM_{index}\n#endif\n" for index in range(7)))
            library.check_library_use(self.root, {"many.cpp": path}, self.analyzer)

    def test_builds_cover_all_combinations_except_the_include_guard(self):
        self.assertEqual([], list(library.builds("#ifndef SIM_X_H\n#define SIM_X_H\nint a;\n#endif")))
        texts = [text.split("\n") for _, text in library.builds("#if A\n#if B\n#else\n#endif\n#elif C\n#endif")]
        self.assertEqual({(a, b) for a in ("10", "01", "00") for b in ("10", "01")},
                         {(text[0][-1] + text[4][-1], text[1][-1] + text[2][-1]) for text in texts})
        self.assertEqual({6}, {len(text) for text in texts})

    def test_source_that_cannot_be_read_does_not_pass(self):
        broken = self.root / "broken.cpp"
        broken.write_text("int F( {\n")
        with self.assertRaisesRegex(ValueError, "无法编译"):
            library.check_library_use(self.root, {"broken.cpp": broken}, self.analyzer)

    def real(self, additions):
        """Checks files of the real tree together with an addition, compiled at their own place in a copy."""
        texts = {path.relative_to(SOURCE).as_posix(): path.read_text() for folder in
                 ("account", "card", "device", "infrastructure", "role_assignment")
                 for path in (SOURCE / folder).rglob("*") if path.suffix in (".h", ".cpp")}
        with tempfile.TemporaryDirectory(dir=self.root) as directory:
            files = {name: Path(directory) / name for name in texts}
            for name, path in files.items():
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(texts[name] + additions.get(name, ""))
            try:
                return library.check_library_use(Path(directory), files, self.analyzer, only=sorted(additions))
            except ValueError as error:
                return str(error)

    def test_primary_admission_keeps_its_approved_wait_and_nothing_more(self):
        header, source = "infrastructure/assembly/sim_module.h", "infrastructure/assembly/sim_module_factory.cpp"
        self.assertIsInstance(self.real({header: "", source: ""}), dict)
        self.assertIn("LIB-THREAD", self.real({header: "\ninline std::thread *simWorker = nullptr;\n"}))
        self.assertIn("LIB-WAIT", self.real({source: "\nvoid Nap() { std::this_thread::sleep_for(std::chrono::seconds(1)); }\n"}))
        # The approval belongs to the file and the type, not to the module or the directory.
        self.assertIn("LIB-CLOCK", self.real({header: "\ninline auto simStart = std::chrono::steady_clock::now();\n"}))
        self.assertIn("LIB-WAIT", self.real({"card/runtime/card_runtime.cpp": "\nstd::condition_variable changed;\n",
                                             "card/runtime/card_runtime.h": "\n#include <condition_variable>\n"}))

    def test_header_list_is_the_one_of_the_standard(self):
        # The unrestricted headers are compiled by the analyzer; here the rest exists as well.
        text = "".join(f"#if !__has_include(<{name}>)\n#error {name}\n#endif\n" for name in sorted(library.CPP17_HEADERS))
        done = subprocess.run(["clang++", *library.FLAGS, "-x", "c++", "-fsyntax-only", "-"], input=text, text=True,
                              capture_output=True)
        self.assertEqual(0, done.returncode, done.stderr)
        self.assertFalse(library.CPP17_HEADERS & library.LATER_HEADERS)
        self.assertLessEqual(set(library.RESTRICTED_HEADERS), library.CPP17_HEADERS)

    def test_headers_are_judged_by_origin_and_purpose(self):
        rule = lambda header: (library.include_finding("card/a.cpp:1", header) or {"rule": None})["rule"]
        for header in ("chrono", "unordered_map", "queue", "deque", "numeric", "list", "mutex", "atomic", "shared_mutex", "thread",
                       "condition_variable", "cstdio", "ctime", "random", "regex", "stdint.h", "string.h"):
            self.assertIsNone(rule(header), header)
        for header, expected in {
                "future": "LIB-ASYNC", "execution": "LIB-ASYNC", "filesystem": "LIB-FILE", "fstream": "LIB-FILE",
                "iostream": "LIB-CONSOLE", "csignal": "LIB-PROCESS", "signal.h": "LIB-PROCESS", "setjmp.h": "LIB-PROCESS",
                "span": "LIB-VERSION", "semaphore": "LIB-VERSION", "stop_token": "LIB-VERSION",
                "pthread.h": "LIB-PLATFORM", "unistd.h": "LIB-PLATFORM", "semaphore.h": "LIB-PLATFORM", "sys/socket.h": "LIB-PLATFORM",
                "linux/futex.h": "LIB-PLATFORM", "ffrt.h": "LIB-PLATFORM", "hilog/log.h": "LIB-PLATFORM", "event_handler.h": "LIB-PLATFORM",
                "openssl/evp.h": "LIB-PLATFORM", "boost/asio.hpp": "LIB-PLATFORM", "bits/stdc++.h": "LIB-PLATFORM",
                "experimental/filesystem": "LIB-PLATFORM", "Chrono": "LIB-PLATFORM", "vector.h": "LIB-PLATFORM",
                "chrono.h": "LIB-PLATFORM"}.items():
            self.assertEqual(expected, rule(header), header)


if __name__ == "__main__":
    unittest.main()
