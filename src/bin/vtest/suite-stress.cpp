/*
 * The stress suite: pathological inputs must fail cleanly, never crash.  Every case is generated
 * into a directory of its own and compiled by v++ (v++/NAME)).  What a case expects:
 *   ok        valid input: exit 0
 *   error     invalid or unreasonable input: exit 1..127, a diagnostic and the case's pattern
 *   any       either, as long as nothing crashes
 *   batch     several files in one `v++ --batch -j 4`, some invalid: exit 1
 *   batch-ok  the same, all valid: exit 0
 * A signal, a timeout, vcc's internal-error status or a sanitizer report is a failure.  Cases compile in this process,
 * on the pool (a crash ends the run); --isolate runs each in a process of its own, as the batch, closed-stdout, budget
 * and address-space cases always are.
 */
#include "check.h"
#include "collector.h"
#include "collect.h"
#include "port/tree.h"
#include "regex.h"
#include <array>
#include <stdarg.h>
#include <host/posix.h>
#include "port/process.h"
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

namespace vtest_suite
{

namespace
{

enum class Expect { Ok, Error, Any, Batch, BatchOk };

struct StressCase {
    const char *name;
    Expect expect;
    const char *args; /* space separated */
    const char *pattern;
    int budget_seconds;
    bool closed_stdout;
    long address_space; /* bytes, or every_address_space */
    const char *main_file;
    int part; /* of every_limit_parts, of a case under every limit */
};

/* the case runs under many limits, from the least v++ starts under to 64 MB:
   16 KB apart where start-up runs out of space, then a megabyte */
constexpr long every_address_space = -1;
constexpr long megabyte = 1L << 20;
constexpr long fine_step = 16L << 10;
/* ... a case for each eighth of the limits: one after another they take longer than the rest of the suite */
constexpr int every_limit_parts = 8;

constexpr int internal_error_status = 70;
/* a sanitizer build (src-asan, src-tsan) is 2-20x slower */
int timeout_seconds = 60;
bool isolate_all = false; /* --isolate */

constexpr std::array<StressCase, 62> table = {{
    {.name = "pragma-words-1m",
     .expect = Expect::Ok,
     .args = "-w -fsyntax-only",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "paren-200k",
     .expect = Expect::Error,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "unary-minus-300k",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "ternary-100k",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "cast-chain-100k",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "block-nest-5000",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "pointer-10k",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "implicit-int-stars",
     .expect = Expect::Error,
     .args = "-std=c99 -fsyntax-only",
     .pattern = "type specifier missing",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "pointer-200k-diagnosed",
     .expect = Expect::Error,
     .args = "",
     .pattern = "nested too deeply",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "case-labels-100k-forward",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "case-labels-100k-reverse",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "case-labels-late-duplicate",
     .expect = Expect::Error,
     .args = "",
     .pattern = "duplicate case",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "record-nest-100k-x86_64",
     .expect = Expect::Error,
     .args = "--target=x86_64-linux-gnu -fsyntax-only",
     .pattern = "record nested too deeply",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "record-nest-100k-aarch64",
     .expect = Expect::Error,
     .args = "--target=aarch64-linux-gnu -fsyntax-only",
     .pattern = "record nested too deeply",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "pp-if-parens-200k",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "pp-if-parens-200k-preprocess",
     .expect = Expect::Error,
     .args = "-E",
     .pattern = "nested too deeply",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "pp-embed-limit-parens-200k",
     .expect = Expect::Error,
     .args = "-std=c23 -E",
     .pattern = "nested too deeply",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "pp-macro-nest-100k",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "pp-expansion-33M",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "fatal-missing-include",
     .expect = Expect::Error,
     .args = "-fsyntax-only",
     .pattern = "not found",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "pp-include-self",
     .expect = Expect::Error,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "idents-7M",
     .expect = Expect::Error,
     .args = "",
     .pattern = "identifier table full",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "expr-right-nest-250",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "bit-cast-memo-growth-x86_64",
     .expect = Expect::Ok,
     .args = "--target=x86_64-linux-gnu -std=c23 -fsyntax-only",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "bit-cast-memo-growth-aarch64",
     .expect = Expect::Ok,
     .args = "--target=aarch64-linux-gnu -std=c23 -fsyntax-only",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "expr-right-nest-10k",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "struct-10k-members",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "declarator-100-ptrs",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "anon-nest-20",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "call-300-args",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "include-dirs-5000",
     .expect = Expect::Ok,
     .args = "@INCLUDE_DIRS",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "write-error-closed-stdout",
     .expect = Expect::Error,
     .args = "--vcc-layout-checks -fsyntax-only",
     .pattern = "write error",
     .budget_seconds = 0,
     .closed_stdout = true,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "file-3g",
     .expect = Expect::Error,
     .args = "",
     .pattern = "too large",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "asm-rept-200M",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.S"},
    {.name = "asm-space-512G",
     .expect = Expect::Any,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.S"},
    {.name = "asm-x86-branches-1500k",
     .expect = Expect::Ok,
     .args = "--target=x86_64-linux-gnu",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.s"},
    {.name = "asm-macro-recursion",
     .expect = Expect::Error,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.S"},
    {.name = "asm-x86-high-byte-rex-reg",
     .expect = Expect::Error,
     .args = "--target=x86_64-linux-gnu",
     .pattern = "requiring a REX prefix",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.s"},
    {.name = "asm-x86-high-byte-rex-wide",
     .expect = Expect::Error,
     .args = "--target=x86_64-linux-gnu",
     .pattern = "requiring a REX prefix",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.s"},
    {.name = "asm-x86-high-byte-rex-base",
     .expect = Expect::Error,
     .args = "--target=x86_64-linux-gnu",
     .pattern = "requiring a REX prefix",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.s"},
    {.name = "parameters-30k",
     .expect = Expect::Ok,
     .args = "--target=x86_64-linux-gnu -std=c++20",
     .pattern = nullptr,
     .budget_seconds = 3,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.cpp"},
    {.name = "spill-slots-16k",
     .expect = Expect::Ok,
     .args = "--target=x86_64-linux-gnu -O0",
     .pattern = nullptr,
     .budget_seconds = 3,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "locals-120k",
     .expect = Expect::Ok,
     .args = "--target=x86_64-linux-gnu -O0",
     .pattern = nullptr,
     .budget_seconds = 3,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "errors-40k",
     .expect = Expect::Error,
     .args = "-ferror-limit=0",
     .pattern = nullptr,
     .budget_seconds = 3,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "vir-read-60k-blocks-down",
     .expect = Expect::Ok,
     .args = "-O2",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "vir-66k-loop-variables",
     .expect = Expect::Ok,
     .args = "-O2",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
    {.name = "decl-cache-error-after-restore",
     .expect = Expect::Batch,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "@GLOB"},
    {.name = "batch-stack",
     .expect = Expect::BatchOk,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "p.c f.c"},
    {.name = "cxx-constexpr-member-function-name",
     .expect = Expect::Error,
     .args = "-x c++ -std=c++17",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.cpp"},
    {.name = "cxx-address-space-64M",
     .expect = Expect::Ok,
     .args = "-x c++",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 64L << 20,
     .main_file = "a.cpp"},
    {.name = "c-address-space-64M",
     .expect = Expect::Ok,
     .args = "-O2",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 64L << 20,
     .main_file = "a.c"},
    {.name = "cxx-address-space-every-0",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = every_address_space,
     .main_file = "a.cpp",
     .part = 0},
    {.name = "cxx-address-space-every-1",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = every_address_space,
     .main_file = "a.cpp",
     .part = 1},
    {.name = "cxx-address-space-every-2",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = every_address_space,
     .main_file = "a.cpp",
     .part = 2},
    {.name = "cxx-address-space-every-3",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = every_address_space,
     .main_file = "a.cpp",
     .part = 3},
    {.name = "cxx-address-space-every-4",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = every_address_space,
     .main_file = "a.cpp",
     .part = 4},
    {.name = "cxx-address-space-every-5",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = every_address_space,
     .main_file = "a.cpp",
     .part = 5},
    {.name = "cxx-address-space-every-6",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = every_address_space,
     .main_file = "a.cpp",
     .part = 6},
    {.name = "cxx-address-space-every-7",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = every_address_space,
     .main_file = "a.cpp",
     .part = 7},
    {.name = "cxx-asm-clobber-x99-only",
     .expect = Expect::Error,
     .args = "-x c++ -O2",
     .pattern = "unknown register name 'x99' in asm",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.cpp"},
    {.name = "cxx-asm-clobber-v99-only",
     .expect = Expect::Error,
     .args = "-x c++ -O2",
     .pattern = "unknown register name 'v99' in asm",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.cpp"},
    {.name = "normal",
     .expect = Expect::Ok,
     .args = "",
     .pattern = nullptr,
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.c"},
}};

void repeat(common::Buffer *t, const char *s, long count)
{
    for (long i = 0; i < count; i++)
        common::buffer_string_append(t, s);
}

void file_write(const char *dir, const char *name, const char *text,
                size_t length)
{
    char *path = text_format("%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(text, 1, length, f);
        fclose(f);
    }
    free(path);
}

void file_text_write(const char *dir, const char *name, common::Buffer *t)
{
    file_write(dir, name, t->p, t->n);
}

void nest(common::Buffer *t, const char *open, const char *close, long n,
          const char *inner)
{
    repeat(t, open, n);
    common::buffer_string_append(t, inner);
    repeat(t, close, n);
}

/* the source of a right-nested expression of N levels over a volatile array */
void right_nest(common::Buffer *t, int n)
{
    common::buffer_string_append(
        t, "volatile long a[64];\nlong f(long x) { return ");
    char *e = text_dup("a[0]");
    for (int i = 0; i < n; i++) {
        char *next = text_format("a[%d] + x * (%s)", i % 64, e);
        free(e);
        e = next;
    }
    common::buffer_string_append(t, e);
    common::buffer_string_append(t, "; }\n");
}

/* write the case's files into dir; false for a case that needs none apart from what is named */
void generate(const StressCase &c, const char *dir, const char *root)
{
    const char *name = c.name;
    common::Buffer t = {};
    if (!strcmp(name, "paren-200k")) {
        common::buffer_string_append(&t, "int x = ");
        nest(&t, "(", ")", 200000, "1");
        common::buffer_string_append(&t, ";\n");
    } else if (!strcmp(name, "pragma-words-1m")) {
        common::buffer_string_append(&t, "#define K 2\n#pragma pack(");
        repeat(&t, "K ", 1000000);
        common::buffer_string_append(&t, ")\nint x;\n");
    } else if (!strcmp(name, "unary-minus-300k")) {
        common::buffer_string_append(&t, "int x = ");
        repeat(&t, "- ", 300000);
        common::buffer_string_append(&t, "1;\n");
    } else if (!strcmp(name, "ternary-100k")) {
        common::buffer_string_append(&t, "int x = ");
        repeat(&t, "1 ? ", 100000);
        common::buffer_string_append(&t, "1");
        repeat(&t, " : 0", 100000);
        common::buffer_string_append(&t, ";\n");
    } else if (!strcmp(name, "cast-chain-100k")) {
        common::buffer_string_append(&t, "long x = ");
        repeat(&t, "(long)", 100000);
        common::buffer_string_append(&t, "1;\n");
    } else if (!strcmp(name, "block-nest-5000")) {
        common::buffer_string_append(&t, "void f(void) ");
        nest(&t, "{", "}", 5000, "");
        common::buffer_string_append(&t, "\n");
    } else if (!strcmp(name, "pointer-10k")) {
        common::buffer_string_append(&t, "int ");
        repeat(&t, "* ", 10000);
        common::buffer_string_append(&t, "p;\n");
    } else if (!strcmp(name, "implicit-int-stars")) {
        common::buffer_string_append(&t, "static ");
        repeat(&t, "*", 50);
        common::buffer_string_append(&t, "x;\n");
    } else if (!strcmp(name, "pointer-200k-diagnosed")) {
        common::buffer_string_append(&t, "int ");
        repeat(&t, "*", 200000);
        common::buffer_string_append(&t, "p = 1.5;\n");
    } else if (!strncmp(name, "case-labels-100k-", 17)) {
        common::buffer_string_append(&t, "int f(int n) { switch(n) {");
        bool forward = !strcmp(name + 17, "forward");
        for (int i = 0; i < 100000; i++) {
            int value = i;
            if (!forward)
                value = 99999 - i;
            common::buffer_format_append(&t, "case %d:", value);
        }
        common::buffer_string_append(&t, "return 1; default:return 2;} }\n");
    } else if (!strcmp(name, "case-labels-late-duplicate")) {
        common::buffer_string_append(&t, "int f(int n) { switch(n) {");
        for (int i = 0; i < 1000; i++)
            common::buffer_format_append(&t, "case %d:", i);
        common::buffer_string_append(&t, "case 10:return 1;}return 0;}\n");
    } else if (!strncmp(name, "record-nest-100k-", 17)) {
        for (int i = 0; i < 100000; i++)
            common::buffer_format_append(&t, "struct s%d {", i);
        common::buffer_string_append(&t, "int x;");
        repeat(&t, "} x;", 100000);
        common::buffer_string_append(&t, "\n");
    } else if (!strcmp(name, "pp-embed-limit-parens-200k")) {
        common::buffer_string_append(&t, "int x[] = {\n#embed __FILE__ limit(");
        nest(&t, "(", ")", 200000, "1");
        common::buffer_string_append(&t, ")\n};\n");
    } else if (!strcmp(name, "pp-if-parens-200k") ||
               !strcmp(name, "pp-if-parens-200k-preprocess")) {
        common::buffer_string_append(&t, "#if ");
        nest(&t, "(", ")", 200000, "1");
        common::buffer_string_append(&t, "\nint x;\n#endif\n");
    } else if (!strcmp(name, "pp-macro-nest-100k")) {
        common::buffer_string_append(&t, "#define F(x) x\nint y = ");
        nest(&t, "F(", ")", 100000, "1");
        common::buffer_string_append(&t, ";\n");
    } else if (!strcmp(name, "pp-expansion-33M")) {
        common::buffer_string_append(&t, "#define D(x) x+x\nlong big = ");
        nest(&t, "D(", ")", 25, "1");
        common::buffer_string_append(&t, ";\n");
    } else if (!strcmp(name, "fatal-missing-include")) {
        common::buffer_string_append(&t, "int x;\n#include \"missing.h\"\n");
    } else if (!strcmp(name, "pp-include-self")) {
        common::buffer_string_append(&t, "#include \"a.c\"\n");
    } else if (!strcmp(name, "idents-7M")) {
        for (int i = 0; i < 7000000; i += 10) {
            common::buffer_string_append(&t, "int ");
            for (int j = i; j < i + 10; j++) {
                if (j > i)
                    common::buffer_string_append(&t, ",");
                common::buffer_format_append(&t, "v%d", j);
            }
            common::buffer_string_append(&t, ";\n");
        }
    } else if (!strcmp(name, "expr-right-nest-250")) {
        right_nest(&t, 250);
    } else if (!strcmp(name, "expr-right-nest-10k")) {
        right_nest(&t, 10000);
    } else if (!strncmp(name, "bit-cast-memo-growth-", 21)) {
        common::buffer_string_append(
            &t, "struct S { unsigned a[601]; };\nconstexpr struct S s = "
                "__builtin_bit_cast(struct S,(struct S){{");
        for (int i = 0; i < 600; i++)
            common::buffer_string_append(
                &t,
                "__builtin_bit_cast(unsigned,__builtin_bit_cast(float,1u)),");
        nest(&t, "__builtin_bit_cast(unsigned,", ")", 40, "1u");
        common::buffer_string_append(
            &t, "}});\nstatic_assert(s.a[0] == 1 && s.a[600] == 1);\n");
    } else if (!strcmp(name, "struct-10k-members")) {
        common::buffer_string_append(&t, "struct s {");
        for (int i = 0; i < 10000; i++)
            common::buffer_format_append(&t, " int m%d;", i);
        common::buffer_string_append(&t, " } v;\n");
    } else if (!strcmp(name, "declarator-100-ptrs")) {
        common::buffer_string_append(&t, "int ");
        repeat(&t, "*", 100);
        common::buffer_string_append(&t, "p;\n");
    } else if (!strcmp(name, "anon-nest-20")) {
        common::buffer_string_append(&t, "struct s { ");
        repeat(&t, "struct { ", 20);
        common::buffer_string_append(&t, "int x; ");
        repeat(&t, "}; ", 20);
        common::buffer_string_append(&t, "} v;\nint f(void) { return v.x; }\n");
    } else if (!strcmp(name, "call-300-args")) {
        common::buffer_string_append(&t, "void g(int");
        repeat(&t, ", int", 299);
        common::buffer_string_append(&t, ");\nvoid f(void) { g(1");
        repeat(&t, ", 1", 299);
        common::buffer_string_append(&t, "); }\n");
    } else if (!strcmp(name, "include-dirs-5000") ||
               !strcmp(name, "normal-c++")) {
        common::buffer_string_append(&t, "int x;\n");
    } else if (!strcmp(name, "write-error-closed-stdout")) {
        common::buffer_string_append(
            &t, "struct s { int a; long b; };\nstruct s v;\n");
    } else if (!strcmp(name, "file-3g")) {
        char *path = text_format("%s/a.c", dir);
        FILE *f = fopen(path, "wb");
        if (f) {
            if (ftruncate(fileno(f), 3L << 30))
                perror("ftruncate");
            fclose(f);
        }
        free(path);
        return;
    } else if (!strcmp(name, "asm-rept-200M")) {
        common::buffer_string_append(&t, ".rept 200000000\nnop\n.endr\n");
    } else if (!strcmp(name, "asm-space-512G")) {
        common::buffer_string_append(&t, ".space 0x7fffffffff\n");
    } else if (!strcmp(name, "asm-x86-branches-1500k")) {
        /* each branch closes a fragment: more than the object's old 1M */
        common::buffer_string_append(&t, ".rept 1500000\njmp 1f\n1:\n.endr\n");
    } else if (!strcmp(name, "asm-macro-recursion")) {
        common::buffer_string_append(&t, ".macro m\nm\n.endm\nm\n");
    } else if (!strcmp(name, "asm-x86-high-byte-rex-reg")) {
        common::buffer_string_append(&t, "movb %r10b,%ah\n");
    } else if (!strcmp(name, "asm-x86-high-byte-rex-wide")) {
        common::buffer_string_append(&t, "movzbq %ah,%rax\n");
    } else if (!strcmp(name, "asm-x86-high-byte-rex-base")) {
        common::buffer_string_append(&t, "addb %ch,(%r9)\n");
    } else if (!strcmp(name, "parameters-30k")) {
        /* (each one's place once found by going over those before it) */
        common::buffer_string_append(&t, "int f(int a");
        for (int i = 0; i < 30000; i++)
            common::buffer_format_append(&t, ", int a%d", i);
        common::buffer_string_append(&t, ") { return a29999; }\n");
    } else if (!strcmp(name, "spill-slots-16k")) {
        /* (parameters all live at once, each in a spill slot of its own) */
        common::buffer_string_append(&t, "int f(int a");
        for (int i = 0; i < 16383; i++)
            common::buffer_format_append(&t, ", int a%d", i);
        common::buffer_string_append(&t, ") { return a16382; }\n");
    } else if (!strcmp(name, "locals-120k")) {
        /* (each one's place in the frame once compared with all before it: 11 s, now 0.2 s) */
        common::buffer_string_append(&t, "int f(int n) {\n");
        for (int i = 0; i < 120000; i++)
            common::buffer_format_append(&t, "int a%d = n;\n", i);
        common::buffer_string_append(&t, "return a119999; }\n");
    } else if (!strcmp(name, "errors-40k")) {
        common::buffer_string_append(&t, "int counter;\n");
        for (int i = 0; i < 40000; i++)
            common::buffer_format_append(
                &t, "int v%d = countr + undeclared%d;\n", i, i);
    } else if (!strcmp(name, "vir-read-60k-blocks-down")) {
        common::buffer_string_append(
            &t, "int g(int); int f(int a){ int x = g(a); int s = 0;\n");
        for (int i = 0; i < 60000; i++)
            common::buffer_format_append(&t, " if (a & %d) s += %d;\n", i + 1,
                                         i);
        common::buffer_string_append(&t, " return s + x;}\n");
    } else if (!strcmp(name, "vir-66k-loop-variables")) {
        common::buffer_string_append(&t, "int g(int);\nlong f(int a){\n");
        for (int i = 0; i < 66000; i++)
            common::buffer_format_append(&t, " int v%d=a+%d;\n", i, i);
        common::buffer_string_append(&t, " while(g(a)){\n");
        for (int i = 0; i < 66000; i++)
            common::buffer_format_append(&t, " v%d+=a;\n", i);
        common::buffer_string_append(&t, " }\n long r=0;\n");
        for (int i = 0; i < 66000; i++)
            common::buffer_format_append(&t, " r+=v%d;\n", i);
        common::buffer_string_append(&t, " return r; }\n");
    } else if (!strcmp(name, "decl-cache-error-after-restore")) {
        common::Buffer header = {};
        for (int i = 0; i < 400; i++)
            common::buffer_format_append(
                &header,
                "struct s%d { int a; long b; };\nint f%d(struct s%d *p);\n", i,
                i, i);
        file_text_write(dir, "h.h", &header);
        for (int i = 0; i < 12; i++) {
            common::Buffer g = {};
            common::buffer_format_append(
                &g, "#include \"h.h\"\nint g%d(void) { return f%d(0); }\n", i,
                i);
            char *file = text_format("g%d.c", i);
            file_text_write(dir, file, &g);
        }
        for (int i = 0; i < 6; i++) {
            char *file = text_format("b%d.c", i);
            file_write(dir, file, "#include \"h.h\"\nint x = ;\n", 25);
        }
        return;
    } else if (!strcmp(name, "batch-stack")) {
        common::buffer_string_append(&t, "int x = ");
        nest(&t, "(", ")", 5000, "1");
        common::buffer_string_append(&t, ";\n");
        file_text_write(dir, "p.c", &t);
        char *flat_path =
            text_format("%s/src/test/vcc/flat_declarators_labels.c", root);
        size_t length = 0;
        char *flat = file_text(flat_path, &length);
        if (flat)
            file_write(dir, "f.c", flat, length);
        return;
    } else if (!strcmp(name, "cxx-constexpr-member-function-name")) {
        common::buffer_string_append(
            &t,
            "struct X { void f(); };\nconstexpr int g(X &x) { x.f; return 0; "
            "}\n");
    } else if (!strncmp(name, "cxx-address-space-", 18)) {
        common::buffer_string_append(
            &t, "struct A { int x; };\ntemplate <class T> T f(T t) { return t; "
                "}\nint g() { return f(A{0}).x; }\n");
    } else if (!strcmp(name, "c-address-space-64M")) {
        common::buffer_string_append(
            &t,
            "struct A { int x; };\nint g(struct A a) { return a.x * 2; }\n");
    } else if (!strncmp(name, "cxx-asm-clobber-", 16)) {
        common::buffer_format_append(
            &t, "void f() { asm(\"\" ::: \"%.3s\"); }\n", name + 16);
    } else if (!strcmp(name, "normal")) {
        common::buffer_string_append(&t,
                                     "int f(int a) { return a * 2 + 1; }\n");
    }
    common::buffer_reserve(&t, 0);
    file_text_write(dir, c.main_file, &t);
    free(t.p);
}

bool is_batch(const StressCase &c)
{
    return c.expect == Expect::Batch || c.expect == Expect::BatchOk;
}

struct RunResult {
    int status = 0; /* exit status; 128 + signal; -1 timeout */
    char *output = nullptr;
    /* its own, however busy the machine is */
    double cpu_seconds = 0;
};

double now()
{
    timespec ts = {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) +
           static_cast<double>(ts.tv_nsec) * 1e-9;
}

/* run argv in cwd, standard error and output captured; limits for the case.  It is spawned, not forked: a fork would copy
   the page tables of this process, which has the other cases' gigabytes.  What the process gets before it starts is a
   shell's to do, which then is the process. */
RunResult process_run(char **argv, const char *cwd, bool closed_stdout,
                      long address_space)
{
    RunResult result;
    std::array<int, 2> pipe_fds = {};
    if (pipe(pipe_fds.data()))
        return result;
    /* (or a process another case starts meanwhile keeps the pipe open) */
    for (int fd : pipe_fds)
        fcntl(fd, F_SETFD, FD_CLOEXEC);
    double started = now();
    common::vector<char *> command;
    if (address_space || closed_stdout) {
        const char *limit = "";
        if (address_space)
            limit = text_format("ulimit -v %ld && ", address_space / 1024);
        const char *close_stdout = "";
        if (closed_stdout)
            close_stdout = " >&-";
        command.push_back(text_dup("/bin/sh"));
        command.push_back(text_dup("-c"));
        command.push_back(text_format("%sexec \"$@\"%s", limit, close_stdout));
        command.push_back(text_dup("sh"));
    }
    for (char **argument = argv; *argument; argument++)
        command.push_back(*argument);
    command.push_back(nullptr);
    port::ChildProcess child = {};
    if (!port::process_start(command[0], command.data(), &child, cwd, -1,
                             pipe_fds[1], pipe_fds[1])) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        result.status = 127;
        result.output = text_dup("it did not start");
        return result;
    }
    const pid_t pid = child.pid;
    close(pipe_fds[1]);
    common::Buffer text = {};
    bool timed_out = false;
    for (;;) {
        pollfd p = {.fd = pipe_fds[0], .events = POLLIN, .revents = 0};
        double left = static_cast<double>(timeout_seconds) - (now() - started);
        if (left <= 0) {
            timed_out = true;
            kill(pid, SIGKILL);
            break;
        }
        int ready = poll(&p, 1, static_cast<int>(left * 1000));
        if (ready <= 0)
            continue;
        common::buffer_reserve(&text, 4096);
        ssize_t got = read(pipe_fds[0], text.p + text.n, text.cap - text.n - 1);
        if (got <= 0)
            break;
        text.n += static_cast<size_t>(got);
    }
    close(pipe_fds[0]);
    int status = 0;
    rusage used = {};
    wait4(pid, &status, 0, &used);
    common::buffer_append(&text, "", 0);
    result.output = text.p;
    /* (the system's part too: page faults are the program's) */
    result.cpu_seconds =
        static_cast<double>(used.ru_utime.tv_sec + used.ru_stime.tv_sec) +
        static_cast<double>(used.ru_utime.tv_usec + used.ru_stime.tv_usec) *
            1e-6;
    if (timed_out) {
        result.status = -1;
    } else if (WIFEXITED(status)) {
        result.status = WEXITSTATUS(status);
    } else {
        result.status = 128 + WTERMSIG(status);
    }
    return result;
}

/* the least address space, in steps above `from`, `program` starts in: less,
   and the kernel or the loader ends it before main */
long starting_space(char *program, const char *dir, long from, long step)
{
    std::array<char *, 3> argv = {program, const_cast<char *>("--version"),
                                  nullptr};
    long limit = from;
    for (int status = -1; status != 0 && limit < 64 * megabyte;) {
        limit += step;
        RunResult r = process_run(argv.data(), dir, false, limit);
        status = r.status;
        free(r.output);
    }
    return limit;
}

bool crashed(int status, const char *err)
{
    return status < 0 || status >= 128 || status == internal_error_status ||
           strstr(err, "Sanitizer");
}

char *first_line(const char *err)
{
    for (const char *at = err; *at;) {
        const char *end = strchr(at, '\n');
        size_t n = strlen(at);
        if (end)
            n = static_cast<size_t>(end - at);
        char *line = text_format("%.*s", static_cast<int>(n), at);
        if (strstr(line, "error"))
            return line;
        free(line);
        if (!end)
            break;
        at = end + 1;
    }
    return text_dup("");
}

/* the fixture: the checkout and the directory of v++ (the one this vtest is in) */
struct StressContext {
    char *root = nullptr, *build = nullptr;
};

Host suite_host;
FixtureRef<StressContext> workspace;

const char *workspace_up(FixtureFrame &, StressContext &c)
{
    c.root = text_dup(suite_host.source_root);
    std::array<char, PATH_MAX> self = {};
    ssize_t length = port::process_executable(self.data(), self.size());
    if (length > 0) {
        char *slash = strrchr(self.data(), '/');
        if (slash)
            *slash = 0;
    }
    c.build = text_dup(self.data());
    return nullptr;
}

/* the argv of one compile */
void arguments_build(const StressCase &c, const char *program, const char *dir,
                     common::vector<char *> *argv)
{
    argv->push_back(text_dup(program));
    argv->push_back(text_dup("--target=aarch64-linux-gnu"));
    argv->push_back(text_dup("-nostdinc"));
    argv->push_back(text_dup("-ffreestanding"));
    if (!strcmp(c.args, "@INCLUDE_DIRS")) {
        for (int i = 0; i < 5000; i++)
            argv->push_back(text_format("-I%s/nodir%d", dir, i));
    } else {
        char *copy = text_dup(c.args);
        char *rest = copy;
        for (char *w = nullptr; (w = strsep(&rest, " "));)
            if (*w)
                argv->push_back(text_dup(w));
    }
    bool syntax_only = strstr(c.args, "-fsyntax-only") != nullptr;
    if (syntax_only)
        argv->push_back(text_dup("-S"));
    else
        argv->push_back(text_dup("-c"));
    argv->push_back(text_dup("-o"));
    if (c.closed_stdout)
        argv->push_back(text_dup("-"));
    else
        argv->push_back(text_format("%s/out.o", dir));
    argv->push_back(text_dup(c.main_file));
}

/* what is wrong with how a run of the case ended; none: nullptr */
char *outcome_problem(const StressCase &c, int status, const char *err)
{
    char *problem = nullptr;
    if (status == -1)
        problem = text_format("timeout after %d s", timeout_seconds);
    else if (crashed(status, err))
        problem = text_format("crash: status %d: %s", status, err);
    else if (c.expect == Expect::Batch && status != 1)
        problem = text_format("status %d, want 1", status);
    else if (c.expect == Expect::BatchOk && status != 0)
        problem = text_format("status %d, want 0: %s", status, err);
    else if (c.expect == Expect::Ok && status != 0)
        problem = text_format("rejected valid input: status %d: %s", status,
                              first_line(err));
    else if (c.expect == Expect::Error || c.expect == Expect::Any) {
        if (status == 0 && c.expect == Expect::Error) {
            problem = text_dup("accepted, want an error");
        } else if (status != 0) {
            if (!strstr(err, "error"))
                problem = text_format("status %d without a diagnostic", status);
            else if (c.pattern) {
                const char *why = nullptr;
                Regex *r = regex_compile(c.pattern, &why);
                if (r && !regex_search(r, err, strlen(err)))
                    problem = text_format("diagnostic does not match /%s/: %s",
                                          c.pattern, first_line(err));
            }
        }
    }
    return problem;
}

/* the case under its part of the limits of every_address_space: a run compiles, or fails as
   the case expects; and some do fail */
char *every_limit_problem(const StressCase &c, char *program, char **argv,
                          const char *dir)
{
    long most = starting_space(program, dir, 0, megabyte);
    long limit =
        starting_space(program, dir, most - megabyte, fine_step) + fine_step;
    long fine_until = limit + 6 * megabyte;
    int failures = 0;
    char *problem = nullptr;
    for (int step = 0; limit <= 64 * megabyte && !problem; step++) {
        const long next = limit + (limit < fine_until ? fine_step : megabyte);
        if (step % every_limit_parts != c.part) {
            limit = next;
            continue;
        }
        RunResult r = process_run(argv, dir, c.closed_stdout, limit);
        if (r.status != 0) {
            failures++;
            problem = outcome_problem(c, r.status, r.output);
        }
        if (problem)
            fprintf(stderr, "stress: under a limit of %ld KB\n", limit / 1024);
        free(r.output);
        limit = next;
    }
    if (!problem && !failures)
        problem = text_dup("no limit was too small");
    return problem;
}

char *judge_stress(void *, const Instance &instance)
{
    const StressContext *ctx = &instance.get(workspace);
    char *full = text_dup(instance.test); /* MODE/NAME */
    char *slash = strchr(full, '/');
    *slash = 0;
    const StressCase *found = nullptr;
    for (const StressCase &c : table)
        if (!strcmp(c.name, slash + 1))
            found = &c;
    const StressCase &c = *found;
    if (!isatty(
            2)) /* (in a log: the case a hung run stopped at is the last one named) */
        fprintf(stderr, "stress: %s\n", slash + 1);
    std::array<char, PATH_MAX> directory = {};
    snprintf(directory.data(), directory.size(), "%s/build/vtest-stress-XXXXXX",
             ctx->root);
    if (!mkdtemp(directory.data())) {
        char *build = text_format("%s/build", ctx->root);
        mkdir(build, 0777);
        free(build);
        if (!mkdtemp(directory.data()))
            return text_dup("cannot make a temporary directory");
    }
    const char *dir = directory.data();
    generate(c, dir, ctx->root);
    /* (to v++ a .c is C++, as to clang++) */
    const bool is_c = std::string_view(c.main_file).ends_with(".c") &&
                      !strstr(c.args, "-x c++") && !is_batch(c);
    char *vxx = text_format("%s/%s", ctx->build, is_c ? "vcc" : "v++");
    char *problem = nullptr;
    int status = 0;
    char *err = nullptr;
    double seconds = 0;
    const char *main_file = c.main_file;
    const char *program = vxx;
    if (is_batch(c)) {
        std::array<char *, 24> mains = {};
        int count = 0;
        if (!strcmp(main_file, "@GLOB")) {
            for (int i = 0; i < 12; i++)
                mains[static_cast<size_t>(count++)] = text_format("g%d.c", i);
            for (int i = 0; i < 6; i++)
                mains[static_cast<size_t>(count++)] = text_format("b%d.c", i);
        } else {
            mains[0] = text_dup("p.c");
            mains[1] = text_dup("f.c");
            count = 2;
        }
        char *jobs = text_format("%s/jobs", dir);
        FILE *f = fopen(jobs, "wb");
        for (int i = 0; i < count; i++)
            fprintf(f,
                    "none.i\x1f--target=aarch64-linux-gnu\x1f-nostdinc\x1f-"
                    "ffreestanding\x1f-fsyntax-only\x1f%s\n",
                    mains[static_cast<size_t>(i)]);
        fclose(f);
        std::array<char *, 6> argv = {vxx,
                                      const_cast<char *>("--batch"),
                                      const_cast<char *>("jobs"),
                                      const_cast<char *>("-j"),
                                      const_cast<char *>("4"),
                                      nullptr};
        RunResult r = process_run(argv.data(), dir, false, 0);
        status = r.status;
        err = r.output;
        seconds = r.cpu_seconds;
    } else {
        common::vector<char *> argv;
        arguments_build(c, program, dir, &argv);
        if (c.closed_stdout || c.address_space || c.budget_seconds ||
            isolate_all || !strcmp(c.name, "idents-7M") ||
            !strcmp(c.args, "@INCLUDE_DIRS")) {
            /* (a closed descriptor or an address-space limit belongs to a process of its own, as do
               idents-7M, which fills the identifier table every job shares, and 5000 arguments; --isolate: every case does,
               so a crash is one failed case, not the run; a budget is of the case's own CPU time) */
            argv.push_back(nullptr);
            if (c.address_space == every_address_space) {
                problem = every_limit_problem(c, vxx, argv.data(), dir);
            } else {
                RunResult r = process_run(argv.data(), dir, c.closed_stdout,
                                          c.address_space);
                status = r.status;
                err = r.output;
                seconds = r.cpu_seconds;
            }
        } else {
            /* in this process, on the pool: a crash is a failure of the whole run */
            status = compile_capture(dir, argv.data() + 1,
                                     static_cast<int>(argv.size()) - 1, &err);
        }
    }
    if (c.address_space != every_address_space)
        problem = outcome_problem(c, status, err);
    if (!problem) {
        char **left = nullptr;
        if (directory_names(dir, ".tmp", &left) > 0)
            problem = text_dup("an output's temporary was left behind");
    }
    if (!problem && c.budget_seconds && timeout_seconds == 60 &&
        seconds > c.budget_seconds)
        problem = text_format("%.1f s of CPU, budget %d s", seconds,
                              c.budget_seconds);
    if (!port::tree_remove(dir))
        fprintf(stderr, "cannot remove %s\n", dir);
    return problem;
}

int run_stress(const Host &h, const Options &o)
{
    /* (on macOS a fault ended the run without a word of the case) */
    isolate_all = o.isolate || !strcmp(h.os, "darwin");
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<StressContext, workspace_up>(
        "workspace", FixtureSuite);
    std::array<char, PATH_MAX> self = {};
    ssize_t length = port::process_executable(self.data(), self.size());
    if (length > 0) {
        char *slash = strrchr(self.data(), '/');
        if (slash)
            *slash = 0;
    }
    bool sanitized = strstr(self.data(), "san") != nullptr;
    if (sanitized)
        timeout_seconds = 240;
    for (const StressCase &c : table) {
        /* a sanitizer reserves terabytes of address space: under RLIMIT_AS it dies at start-up */
        if (sanitized && c.address_space)
            continue;
        /* macOS does not enforce RLIMIT_AS */
        if (c.address_space && !strcmp(h.os, "darwin"))
            continue;
        /* the slowest cases (9 of the 11 s here; Linux CI runs them): macOS CI is where the suite has to be quick */
        if (!strcmp(h.os, "darwin") &&
            (!strcmp(c.name, "vir-66k-loop-variables") ||
             !strcmp(c.name, "pp-macro-nest-100k") ||
             !strcmp(c.name, "case-labels-100k-forward") ||
             !strcmp(c.name, "case-labels-100k-reverse") ||
             !strcmp(c.name, "pp-expansion-33M") || /* (1.2 GB) */
             !strcmp(c.name, "idents-7M")))         /* (0.8 GB) */
            continue;
        collector.test(text_format("v++/%s", c.name)).uses({workspace});
    }
    return collector_run("stress", collector, judge_stress, nullptr, o, false);
}

Suite stress_suite = {.name = "stress",
                      .covers = "src/test/vcc",
                      .about = "pathological inputs fail cleanly",
                      .run = run_stress};
SuiteRegistration stress_registration(&stress_suite);

} // namespace

} // namespace vtest_suite
