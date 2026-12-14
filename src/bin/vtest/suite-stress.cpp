/*
 * The stress suite: pathological inputs must fail cleanly, never crash (TODO.md).  Every case is generated
 * into a directory of its own and compiled by vpp (vpp/NAME) or sent through the vcc shim to a private vccd
 * (vccd/NAME: one bad TU must not take the server with it, and the server must still compile a normal TU
 * after it).  What a case expects:
 *   ok        valid input: exit 0
 *   error     invalid or unreasonable input: exit 1..127, a diagnostic and the case's pattern
 *   any       either, as long as nothing crashes
 *   batch     several files in one `vpp --batch -j 4` (vccd: concurrent clients), some invalid: exit 1
 *   batch-ok  the same, all valid: exit 0
 * A signal, a timeout, vcc's internal-error status or a sanitizer report is a failure.
 */
#include "check.h"
#include "regex.h"
#include <array>
#include <stdarg.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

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
    long address_space;
    const char *main_file;
};

constexpr int internal_error_status = 70;
/* a sanitizer build (src-asan, src-tsan) is 2-20x slower */
int timeout_seconds = 60;

constexpr std::array<StressCase, 50> table = {{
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
    {.name = "cxx-address-space-25M",
     .expect = Expect::Error,
     .args = "-x c++",
     .pattern = "out of (memory|address space)|Cannot allocate memory",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 25L << 20,
     .main_file = "a.cpp"},
    {.name = "cxx-asm-clobber-x99-off",
     .expect = Expect::Error,
     .args = "-x c++ -O2 -fvir-cxx=off",
     .pattern = "clobber",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.cpp"},
    {.name = "cxx-asm-clobber-x99-only",
     .expect = Expect::Error,
     .args = "-x c++ -O2 -fvir-cxx=only",
     .pattern = "clobber",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.cpp"},
    {.name = "cxx-asm-clobber-v99-off",
     .expect = Expect::Error,
     .args = "-x c++ -O2 -fvir-cxx=off",
     .pattern = "clobber",
     .budget_seconds = 0,
     .closed_stdout = false,
     .address_space = 0,
     .main_file = "a.cpp"},
    {.name = "cxx-asm-clobber-v99-only",
     .expect = Expect::Error,
     .args = "-x c++ -O2 -fvir-cxx=only",
     .pattern = "clobber",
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

struct Text {
    char *v = nullptr;
    size_t n = 0, cap = 0;
    void reserve(size_t more)
    {
        if (n + more + 1 > cap) {
            cap = (n + more + 1) * 2;
            v = static_cast<char *>(realloc(v, cap));
        }
    }
    void add(const char *s)
    {
        size_t k = strlen(s);
        reserve(k);
        memcpy(v + n, s, k);
        n += k;
        v[n] = 0;
    }
    void repeat(const char *s, long count)
    {
        size_t k = strlen(s);
        reserve(k * static_cast<size_t>(count));
        for (long i = 0; i < count; i++) {
            memcpy(v + n, s, k);
            n += k;
        }
        v[n] = 0;
    }
    VFORMAT(2, 3) void addf(const char *format, ...)
    {
        std::array<char, 512> line = {};
        va_list ap;
        va_start(ap, format);
        vsnprintf(line.data(), line.size(), format, ap);
        va_end(ap);
        add(line.data());
    }
};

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

void file_text_write(const char *dir, const char *name, Text &t)
{
    file_write(dir, name, t.v, t.n);
}

void nest(Text &t, const char *open, const char *close, long n,
          const char *inner)
{
    t.repeat(open, n);
    t.add(inner);
    t.repeat(close, n);
}

/* the source of a right-nested expression of N levels over a volatile array */
void right_nest(Text &t, int n)
{
    t.add("volatile long a[64];\nlong f(long x) { return ");
    char *e = text_dup("a[0]");
    for (int i = 0; i < n; i++) {
        char *next = text_format("a[%d] + x * (%s)", i % 64, e);
        free(e);
        e = next;
    }
    t.add(e);
    t.add("; }\n");
}

/* write the case's files into dir; false for a case that needs none apart from what is named */
void generate(const StressCase &c, const char *dir, const char *root)
{
    const char *name = c.name;
    Text t;
    if (!strcmp(name, "paren-200k")) {
        t.add("int x = ");
        nest(t, "(", ")", 200000, "1");
        t.add(";\n");
    } else if (!strcmp(name, "unary-minus-300k")) {
        t.add("int x = ");
        t.repeat("- ", 300000);
        t.add("1;\n");
    } else if (!strcmp(name, "ternary-100k")) {
        t.add("int x = ");
        t.repeat("1 ? ", 100000);
        t.add("1");
        t.repeat(" : 0", 100000);
        t.add(";\n");
    } else if (!strcmp(name, "cast-chain-100k")) {
        t.add("long x = ");
        t.repeat("(long)", 100000);
        t.add("1;\n");
    } else if (!strcmp(name, "block-nest-5000")) {
        t.add("void f(void) ");
        nest(t, "{", "}", 5000, "");
        t.add("\n");
    } else if (!strcmp(name, "pointer-10k")) {
        t.add("int ");
        t.repeat("* ", 10000);
        t.add("p;\n");
    } else if (!strcmp(name, "implicit-int-stars")) {
        t.add("static ");
        t.repeat("*", 50);
        t.add("x;\n");
    } else if (!strcmp(name, "pointer-200k-diagnosed")) {
        t.add("int ");
        t.repeat("*", 200000);
        t.add("p = 1.5;\n");
    } else if (!strncmp(name, "case-labels-100k-", 17)) {
        t.add("int f(int n) { switch(n) {");
        bool forward = !strcmp(name + 17, "forward");
        for (int i = 0; i < 100000; i++) {
            int value = i;
            if (!forward)
                value = 99999 - i;
            t.addf("case %d:", value);
        }
        t.add("return 1; default:return 2;} }\n");
    } else if (!strcmp(name, "case-labels-late-duplicate")) {
        t.add("int f(int n) { switch(n) {");
        for (int i = 0; i < 1000; i++)
            t.addf("case %d:", i);
        t.add("case 10:return 1;}return 0;}\n");
    } else if (!strncmp(name, "record-nest-100k-", 17)) {
        for (int i = 0; i < 100000; i++)
            t.addf("struct s%d {", i);
        t.add("int x;");
        t.repeat("} x;", 100000);
        t.add("\n");
    } else if (!strcmp(name, "pp-if-parens-200k")) {
        t.add("#if ");
        nest(t, "(", ")", 200000, "1");
        t.add("\nint x;\n#endif\n");
    } else if (!strcmp(name, "pp-macro-nest-100k")) {
        t.add("#define F(x) x\nint y = ");
        nest(t, "F(", ")", 100000, "1");
        t.add(";\n");
    } else if (!strcmp(name, "pp-expansion-33M")) {
        t.add("#define D(x) x+x\nlong big = ");
        nest(t, "D(", ")", 25, "1");
        t.add(";\n");
    } else if (!strcmp(name, "fatal-missing-include")) {
        t.add("int x;\n#include \"missing.h\"\n");
    } else if (!strcmp(name, "pp-include-self")) {
        t.add("#include \"a.c\"\n");
    } else if (!strcmp(name, "idents-7M")) {
        for (int i = 0; i < 7000000; i += 10) {
            t.add("int ");
            for (int j = i; j < i + 10; j++) {
                if (j > i)
                    t.add(",");
                t.addf("v%d", j);
            }
            t.add(";\n");
        }
    } else if (!strcmp(name, "expr-right-nest-250")) {
        right_nest(t, 250);
    } else if (!strcmp(name, "expr-right-nest-10k")) {
        right_nest(t, 10000);
    } else if (!strncmp(name, "bit-cast-memo-growth-", 21)) {
        t.add("struct S { unsigned a[601]; };\nconstexpr struct S s = "
              "__builtin_bit_cast(struct S,(struct S){{");
        for (int i = 0; i < 600; i++)
            t.add("__builtin_bit_cast(unsigned,__builtin_bit_cast(float,1u)),");
        nest(t, "__builtin_bit_cast(unsigned,", ")", 40, "1u");
        t.add("}});\nstatic_assert(s.a[0] == 1 && s.a[600] == 1);\n");
    } else if (!strcmp(name, "struct-10k-members")) {
        t.add("struct s {");
        for (int i = 0; i < 10000; i++)
            t.addf(" int m%d;", i);
        t.add(" } v;\n");
    } else if (!strcmp(name, "declarator-100-ptrs")) {
        t.add("int ");
        t.repeat("*", 100);
        t.add("p;\n");
    } else if (!strcmp(name, "anon-nest-20")) {
        t.add("struct s { ");
        t.repeat("struct { ", 20);
        t.add("int x; ");
        t.repeat("}; ", 20);
        t.add("} v;\nint f(void) { return v.x; }\n");
    } else if (!strcmp(name, "call-300-args")) {
        t.add("void g(int");
        t.repeat(", int", 299);
        t.add(");\nvoid f(void) { g(1");
        t.repeat(", 1", 299);
        t.add("); }\n");
    } else if (!strcmp(name, "include-dirs-5000") ||
               !strcmp(name, "normal-c++")) {
        t.add("int x;\n");
    } else if (!strcmp(name, "write-error-closed-stdout")) {
        t.add("struct s { int a; long b; };\nstruct s v;\n");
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
        t.add(".rept 200000000\nnop\n.endr\n");
    } else if (!strcmp(name, "asm-space-512G")) {
        t.add(".space 0x7fffffffff\n");
    } else if (!strcmp(name, "asm-macro-recursion")) {
        t.add(".macro m\nm\n.endm\nm\n");
    } else if (!strcmp(name, "asm-x86-high-byte-rex-reg")) {
        t.add("movb %r10b,%ah\n");
    } else if (!strcmp(name, "asm-x86-high-byte-rex-wide")) {
        t.add("movzbq %ah,%rax\n");
    } else if (!strcmp(name, "asm-x86-high-byte-rex-base")) {
        t.add("addb %ch,(%r9)\n");
    } else if (!strcmp(name, "errors-40k")) {
        t.add("int counter;\n");
        for (int i = 0; i < 40000; i++)
            t.addf("int v%d = countr + undeclared%d;\n", i, i);
    } else if (!strcmp(name, "vir-read-60k-blocks-down")) {
        t.add("int g(int); int f(int a){ int x = g(a); int s = 0;\n");
        for (int i = 0; i < 60000; i++)
            t.addf(" if (a & %d) s += %d;\n", i + 1, i);
        t.add(" return s + x;}\n");
    } else if (!strcmp(name, "vir-66k-loop-variables")) {
        t.add("int g(int);\nlong f(int a){\n");
        for (int i = 0; i < 66000; i++)
            t.addf(" int v%d=a+%d;\n", i, i);
        t.add(" while(g(a)){\n");
        for (int i = 0; i < 66000; i++)
            t.addf(" v%d+=a;\n", i);
        t.add(" }\n long r=0;\n");
        for (int i = 0; i < 66000; i++)
            t.addf(" r+=v%d;\n", i);
        t.add(" return r; }\n");
    } else if (!strcmp(name, "decl-cache-error-after-restore")) {
        Text header;
        for (int i = 0; i < 400; i++)
            header.addf(
                "struct s%d { int a; long b; };\nint f%d(struct s%d *p);\n", i,
                i, i);
        file_text_write(dir, "h.h", header);
        for (int i = 0; i < 12; i++) {
            Text g;
            g.addf("#include \"h.h\"\nint g%d(void) { return f%d(0); }\n", i,
                   i);
            char *file = text_format("g%d.c", i);
            file_text_write(dir, file, g);
        }
        for (int i = 0; i < 6; i++) {
            char *file = text_format("b%d.c", i);
            file_write(dir, file, "#include \"h.h\"\nint x = ;\n", 27);
        }
        return;
    } else if (!strcmp(name, "batch-stack")) {
        t.add("int x = ");
        nest(t, "(", ")", 5000, "1");
        t.add(";\n");
        file_text_write(dir, "p.c", t);
        char *flat_path =
            text_format("%s/src/test/vcc/flat_declarators_labels.c", root);
        size_t length = 0;
        char *flat = file_text(flat_path, &length);
        if (flat)
            file_write(dir, "f.c", flat, length);
        return;
    } else if (!strcmp(name, "cxx-constexpr-member-function-name")) {
        t.add("struct X { void f(); };\nconstexpr int g(X &x) { x.f; return 0; "
              "}\n");
    } else if (!strncmp(name, "cxx-address-space-", 18)) {
        t.add("struct A { int x; };\ntemplate <class T> T f(T t) { return t; "
              "}\nint g() { return f(A{0}).x; }\n");
    } else if (!strcmp(name, "c-address-space-64M")) {
        t.add("struct A { int x; };\nint g(struct A a) { return a.x * 2; }\n");
    } else if (!strncmp(name, "cxx-asm-clobber-", 16)) {
        t.addf("void f() { asm(\"\" ::: \"%.3s\"); }\n", name + 16);
    } else if (!strcmp(name, "normal")) {
        t.add("int f(int a) { return a * 2 + 1; }\n");
    }
    if (!t.v)
        t.add("");
    file_text_write(dir, c.main_file, t);
    free(t.v);
}

bool is_batch(const StressCase &c)
{
    return c.expect == Expect::Batch || c.expect == Expect::BatchOk;
}

struct RunResult {
    int status = 0; /* exit status; 128 + signal; -1 timeout */
    char *output = nullptr;
    double seconds = 0;
};

double now()
{
    timespec ts = {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) +
           static_cast<double>(ts.tv_nsec) * 1e-9;
}

/* run argv in cwd with the extra environment, standard error and output captured; limits for the case */
RunResult process_run(char **argv, const char *cwd,
                      const char *environment_name,
                      const char *environment_value, bool closed_stdout,
                      long address_space)
{
    RunResult result;
    std::array<int, 2> pipe_fds = {};
    if (pipe(pipe_fds.data()))
        return result;
    double started = now();
    pid_t pid = fork();
    if (pid == 0) {
        if (chdir(cwd))
            _exit(126);
        dup2(pipe_fds[1], 2);
        if (closed_stdout) {
            close(1);
        } else {
            dup2(pipe_fds[1], 1);
        }
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        if (environment_name)
            setenv(environment_name, environment_value, 1);
        if (address_space) {
            rlimit limit = {.rlim_cur = static_cast<rlim_t>(address_space),
                            .rlim_max = static_cast<rlim_t>(address_space)};
            setrlimit(RLIMIT_AS, &limit);
        }
        execv(argv[0], argv);
        _exit(127);
    }
    close(pipe_fds[1]);
    size_t capacity = 65536, length = 0;
    char *text = static_cast<char *>(malloc(capacity));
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
        if (capacity - length < 4096) {
            capacity *= 2;
            text = static_cast<char *>(realloc(text, capacity));
        }
        ssize_t got = read(pipe_fds[0], text + length, capacity - length - 1);
        if (got <= 0)
            break;
        length += static_cast<size_t>(got);
    }
    close(pipe_fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    text[length] = 0;
    result.output = text;
    result.seconds = now() - started;
    if (timed_out) {
        result.status = -1;
    } else if (WIFEXITED(status)) {
        result.status = WEXITSTATUS(status);
    } else {
        result.status = 128 + WTERMSIG(status);
    }
    return result;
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

struct StressContext {
    char *root = nullptr, *build = nullptr;
    CheckCases cases = {};
};

StressContext stress_context;

/* the argv of one compile */
void arguments_build(const StressCase &c, const char *program, const char *dir,
                     Array<char *> *argv)
{
    argv->add() = text_dup(program);
    argv->add() = text_dup("--target=aarch64-linux-gnu");
    argv->add() = text_dup("-nostdinc");
    argv->add() = text_dup("-ffreestanding");
    if (!strcmp(c.args, "@INCLUDE_DIRS")) {
        for (int i = 0; i < 5000; i++)
            argv->add() = text_format("-I%s/nodir%d", dir, i);
    } else {
        char *copy = text_dup(c.args);
        char *rest = copy;
        for (char *w = nullptr; (w = strsep(&rest, " "));)
            if (*w)
                argv->add() = text_dup(w);
    }
    bool syntax_only = strstr(c.args, "-fsyntax-only") != nullptr;
    if (syntax_only)
        argv->add() = text_dup("-S");
    else
        argv->add() = text_dup("-c");
    argv->add() = text_dup("-o");
    if (c.closed_stdout)
        argv->add() = text_dup("-");
    else
        argv->add() = text_format("%s/out.o", dir);
    argv->add() = text_dup(c.main_file);
}

char *judge_stress(void *context, int index)
{
    auto *ctx = static_cast<StressContext *>(context);
    char *full = text_dup(ctx->cases.names[index]); /* MODE/NAME */
    char *slash = strchr(full, '/');
    *slash = 0;
    bool use_vccd = !strcmp(full, "vccd");
    const StressCase *found = nullptr;
    for (const StressCase &c : table)
        if (!strcmp(c.name, slash + 1))
            found = &c;
    const StressCase &c = *found;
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
    char *vpp = text_format("%s/vpp", ctx->build);
    char *vcc = text_format("%s/vcc", ctx->build);
    pid_t server = 0;
    char *socket_path = text_format("%s/vccd.sock", dir);
    if (use_vccd) {
        server = fork();
        if (server == 0) {
            int null = open("/dev/null", O_WRONLY);
            dup2(null, 1);
            dup2(null, 2);
            char *vccd = text_format("%s/vccd", ctx->build);
            execl(vccd, vccd, "--sock", socket_path, "-j", "4",
                  static_cast<char *>(nullptr));
            _exit(127);
        }
        for (int i = 0; i < 500 && access(socket_path, F_OK); i++)
            usleep(20000);
    }
    char *problem = nullptr;
    int status = 0;
    char *err = nullptr;
    double seconds = 0;
    const char *main_file = c.main_file;
    bool x86_assembly =
        strstr(main_file, ".s") && strstr(c.args, "--target=x86_64-linux-gnu");
    bool cpp = strstr(main_file, ".cpp") != nullptr;
    const char *program = vpp;
    if (use_vccd && !x86_assembly && !cpp)
        program = vcc;
    const char *environment_name = nullptr;
    if (use_vccd && program == vcc)
        environment_name = "VCC_SOCK";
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
        if (use_vccd) {
            std::array<pid_t, 24> pids = {};
            for (int i = 0; i < count; i++) {
                char *errpath = text_format("%s/err%d", dir, i);
                pids[static_cast<size_t>(i)] = fork();
                if (pids[static_cast<size_t>(i)] == 0) {
                    if (chdir(dir))
                        _exit(126);
                    int e = open(errpath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
                    dup2(e, 2);
                    int null = open("/dev/null", O_WRONLY);
                    dup2(null, 1);
                    setenv("VCC_SOCK", socket_path, 1);
                    char *output =
                        text_format("%s.s", mains[static_cast<size_t>(i)]);
                    execl(vcc, vcc, "--target=aarch64-linux-gnu", "-nostdinc",
                          "-ffreestanding", "-fsyntax-only", "-S", "-o", output,
                          mains[static_cast<size_t>(i)],
                          static_cast<char *>(nullptr));
                    _exit(127);
                }
            }
            status = 0;
            double started = now();
            for (int i = 0; i < count; i++) {
                int st = 0;
                waitpid(pids[static_cast<size_t>(i)], &st, 0);
                int rc = 128 + 1;
                if (WIFEXITED(st))
                    rc = WEXITSTATUS(st);
                else
                    rc = 128 + WTERMSIG(st);
                if (status < 128 && (rc >= 128 || rc > status))
                    status = rc;
            }
            seconds = now() - started;
            err = text_dup("");
        } else {
            char *jobs = text_format("%s/jobs", dir);
            FILE *f = fopen(jobs, "wb");
            for (int i = 0; i < count; i++)
                fprintf(f,
                        "none.i\x1f--target=aarch64-linux-gnu\x1f-nostdinc\x1f-"
                        "ffreestanding\x1f-fsyntax-only\x1f%s\n",
                        mains[static_cast<size_t>(i)]);
            fclose(f);
            std::array<char *, 6> argv = {vpp,
                                          const_cast<char *>("--batch"),
                                          const_cast<char *>("jobs"),
                                          const_cast<char *>("-j"),
                                          const_cast<char *>("4"),
                                          nullptr};
            RunResult r =
                process_run(argv.data(), dir, nullptr, nullptr, false, 0);
            status = r.status;
            err = r.output;
            seconds = r.seconds;
        }
    } else {
        Array<char *> argv;
        arguments_build(c, program, dir, &argv);
        argv.add() = nullptr;
        RunResult r = process_run(argv.v, dir, environment_name, socket_path,
                                  c.closed_stdout, c.address_space);
        status = r.status;
        err = r.output;
        seconds = r.seconds;
    }
    bool server_ok = true;
    if (server) {
        int st = 0;
        server_ok = waitpid(server, &st, WNOHANG) == 0;
    }
    if (status == -1)
        problem = text_format("timeout after %d s", timeout_seconds);
    else if (!server_ok)
        problem = text_format("vccd died (client status %d)", status);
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
    if (!problem) {
        char *list = text_format("ls '%s' | grep -q '\\.tmp$'", dir);
        if (!system(list))
            problem = text_dup("an output's temporary was left behind");
        free(list);
    }
    if (!problem && c.budget_seconds && timeout_seconds == 60 &&
        seconds > c.budget_seconds)
        problem = text_format("%.1f s, budget %d s", seconds, c.budget_seconds);
    /* the server that survived the case still compiles a normal file */
    if (!problem && use_vccd) {
        file_write(dir, "n.c", "int f(int a) { return a * 2 + 1; }\n", 34);
        std::array<char *, 9> argv = {
            vcc,
            const_cast<char *>("--target=aarch64-linux-gnu"),
            const_cast<char *>("-nostdinc"),
            const_cast<char *>("-ffreestanding"),
            const_cast<char *>("-c"),
            const_cast<char *>("-o"),
            const_cast<char *>("n.o"),
            const_cast<char *>("n.c"),
            nullptr};
        RunResult r =
            process_run(argv.data(), dir, "VCC_SOCK", socket_path, false, 0);
        if (r.status)
            problem = text_format("vccd no longer serves: status %d %s",
                                  r.status, r.output);
    }
    if (server) {
        kill(server, SIGTERM);
        int st = 0;
        waitpid(server, &st, 0);
    }
    char *clean = text_format("rm -rf '%s'", dir);
    if (system(clean))
        fprintf(stderr, "cannot remove %s\n", dir);
    return problem;
}

int run_stress(const Host &h, const Options &o)
{
    stress_context.cases.suite = "stress";
    stress_context.root = text_dup(h.source_root);
    std::array<char, PATH_MAX> self = {};
    ssize_t length = readlink("/proc/self/exe", self.data(), self.size() - 1);
    if (length > 0) {
        char *slash = strrchr(self.data(), '/');
        if (slash)
            *slash = 0;
    }
    stress_context.build = text_dup(self.data());
    if (strstr(self.data(), "san"))
        timeout_seconds = 240;
    char *vccd = text_format("%s/vccd", self.data());
    bool have_vccd = file_exists(vccd);
    for (const StressCase &c : table) {
        stress_context.cases.names.add() = text_format("vpp/%s", c.name);
        if (c.closed_stdout || c.address_space)
            continue;
        if (have_vccd)
            stress_context.cases.names.add() = text_format("vccd/%s", c.name);
    }
    stress_context.cases.judge = judge_stress;
    stress_context.cases.context = &stress_context;
    stress_context.cases.forked = true;
    return check_run(&stress_context.cases, o);
}

Suite stress_suite = {
    .name = "stress",
    .about = "pathological inputs fail cleanly, vpp and vccd survive",
    .run = run_stress};
SuiteRegistration stress_registration(&stress_suite);

} // namespace

} // namespace vtest_suite
