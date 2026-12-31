/*
 * link-time-test.cpp: programs of objects that v++ -flto made (doc/PLAN-lto.md), linked by vlink in this process, in
 * the directory it is given, and run: alone, with native objects, from an archive, whatever the number of threads;
 * and what the link must refuse.
 */
#include <array>
#include <initializer_list>
#include <stdio.h>
#include <string.h>
#include <string_view>

#include "common/vector.h"
#include "ld/ld.h"
#include "port/fd.h"
#include "port/path.h"
#include "port/process.h"
#include "port/task.h"
#include "vroom/link-time.h"
#include "../../bin/v++/in-process.h"
#include "../common/check.h"

namespace
{

const char *directory;

FILE *open_here(const char *name, const char *mode)
{
    std::array<char, 4096> path{};

    snprintf(path.data(), path.size(), "%s/%s", directory, name);
    return fopen(path.data(), mode);
}

void write_bytes(const char *name, const char *bytes, size_t size)
{
    FILE *f = open_here(name, "wb");

    if (!f) {
        CHECK(!"the test's directory can be written");
        return;
    }
    fwrite(bytes, 1, size, f);
    fclose(f);
}

using Bytes = common::Owned<common::vector<char>>;

void read_bytes(const char *name, Bytes *out)
{
    out->clear();
    FILE *f = open_here(name, "rb");
    if (!f)
        return;
    std::array<char, 4096> part{};
    while (size_t n = fread(part.data(), 1, part.size(), f))
        for (size_t i = 0; i < n; i++)
            out->push_back(part[i]);
    fclose(f);
}

bool same_bytes(const char *a, const char *b)
{
    Bytes x, y;
    read_bytes(a, &x);
    read_bytes(b, &y);
    return !x.empty() && x.size() == y.size() && !memcmp(x.data(), y.data(), x.size());
}

using Words = std::initializer_list<const char *>;

void arguments(common::vector<char *> *argv, const char *program, Words words)
{
    argv->push_back(const_cast<char *>(program));
    for (const char *word : words)
        argv->push_back(const_cast<char *>(word)); // const_cast: the tools only read their arguments
    argv->push_back(nullptr);
}

int compile(Words words)
{
    common::Owned<common::vector<char *>> argv;
    const char *program = "v++";
    for (const char *word : words)
        if (std::string_view(word).ends_with(".c")) /* (C++ to v++) */
            program = "vcc";
    arguments(&argv, program, words);
    return vxx::words_run(static_cast<int>(argv.size()) - 1, argv.data(), {.directory = directory});
}

/* the link's status; what it says goes to the file `messages` */
int link_here(Words words)
{
    common::Owned<common::vector<char *>> argv;
    arguments(&argv, "vlink", words);
    const port::Directory here(directory);
    FILE *messages = open_here("messages", "wb");
    const int status = ld::ld_main(static_cast<int>(argv.size()) - 1, argv.data(), here.dir(), messages, stdout);
    fclose(messages);
    return status;
}

bool said(const char *text)
{
    Bytes messages;
    read_bytes("messages", &messages);
    messages.push_back(0);
    return strstr(messages.data(), text) != nullptr;
}

/* the program's exit status */
int run(const char *name)
{
    std::array<char, 4096> path{};
    snprintf(path.data(), path.size(), "%s/%s", directory, name);
    std::array<char *, 2> argv = {path.data(), nullptr};
    return port::process_run(path.data(), argv.data());
}

constexpr const char *start_source = R"(
#ifdef __x86_64__
asm(".globl _start\n_start:\n\tcall run\n\tmov %eax, %edi\n\tmov $60, %eax\n\tsyscall\n");
#else
asm(".globl _start\n_start:\n\tbl run\n\tmov x8, #93\n\tsvc #0\n");
#endif
)";

/* a virtual call, an inline function with a static in both files, a constant table and a weak function */
constexpr const char *main_source = R"(
struct Shape { virtual int area() const; int side = 3; };
struct Square : Shape { int area() const override; };
extern const int table[4];
extern int counter;
int twice(int);
int plain(int);
[[gnu::weak]] int replaced() { return 1; }
inline int count() { static int n; return ++n; }
int count_there();
static int hidden(int x) { return x + 1; }
int visible(int x) { return hidden(x); }
extern "C" int run()
{
    Square s;
    const Shape *shape = &s;
    int sum = shape->area() + table[2] + counter; /* 9 + 30 + 5 */
    sum += twice(4) + plain(2);                   /* 8 + 3 */
    sum += replaced();                            /* 2 */
    count();
    count_there();
    return sum + count() + visible(0); /* 3 + 1 */
}
)";
constexpr const char *other_source = R"(
struct Shape { virtual int area() const; int side = 3; };
struct Square : Shape { int area() const override; };
int Shape::area() const { return 0; }
int Square::area() const { return side * side; }
extern const int table[4];
const int table[4] = {10, 20, 30, 40};
int counter = 5;
static int hidden(int x) { return 2 * x; }
int twice(int x) { return hidden(x); }
int replaced() { return 2; }
inline int count() { static int n; return ++n; }
int count_there() { return count(); }
)";
constexpr const char *plain_source = "int plain(int x) { return x + 1; }\n";
constexpr int expected = 61;

void programs(const char *level)
{
    CHECK(compile({"-c", level, "-fno-pic", "-fno-rtti", "-g", "-ffunction-sections", "-fdata-sections", "main.cpp",
                   "-o", "main.native.o"}) == 0);
    CHECK(compile({"-c", level, "-fno-pic", "-fno-rtti", "-g", "-ffunction-sections", "-fdata-sections", "other.cpp",
                   "-o", "other.native.o"}) == 0);
    /* (a unit's functions and variables have sections of their own, and the link drops those that nothing reaches) */
    CHECK(link_here({"--gc-sections", "start.o", "main.native.o", "other.native.o", "plain.o", "-o", "native"}) == 0);
    CHECK(run("native") == expected);
    CHECK(compile({"-c", level, "-fno-pic", "-fno-rtti", "-g", "-flto", "main.cpp", "-o", "main.o"}) == 0);
    CHECK(compile({"-c", level, "-fno-pic", "-fno-rtti", "-g", "-flto=thin", "other.cpp", "-o", "other.o"}) == 0);
    /* each file compiled as if at once: one unit alone has nothing to take from another */
    CHECK(link_here({"--gc-sections", "start.o", "main.o", "other.native.o", "plain.o", "-o", "mixed"}) == 0);
    CHECK(run("mixed") == expected);
    CHECK(link_here({"--gc-sections", "start.o", "main.native.o", "other.o", "plain.o", "-o", "mixed2"}) == 0);
    CHECK(run("mixed2") == expected);
    CHECK(same_bytes("mixed", "native") && same_bytes("mixed2", "native"));

    CHECK(link_here({"start.o", "main.o", "other.o", "plain.o", "-o", "all"}) == 0);
    CHECK(run("all") == expected);
    /* the same bytes from any number of threads */
    port::task_budget_set(1);
    CHECK(link_here({"start.o", "main.o", "other.o", "plain.o", "-o", "all1"}) == 0);
    port::task_budget_set(0);
    CHECK(same_bytes("all", "all1"));
    /* ... and by the compiler's own link, whose linker has them from the library */
    CHECK(compile({"-flto", "-nostdlib", "-static", "start.o", "main.o", "other.o", "plain.o", "-o", "by-driver"}) == 0);
    CHECK(run("by-driver") == expected);
    /* and -ld -r */
    CHECK(link_here({"-r", "main.o", "other.o", "-o", "both.o"}) == 0);
    CHECK(link_here({"start.o", "both.o", "plain.o", "-o", "relinked"}) == 0);
    CHECK(run("relinked") == expected);
}

/* an archive of one member, as ar writes it, without an index */
void archive_write(const char *name, const char *member)
{
    Bytes object, archive;
    read_bytes(member, &object);
    std::array<char, 80> header{};
    snprintf(header.data(), header.size(), "!<arch>\n%-16s%-12s%-6s%-6s%-8s%-10u`\n", "m.o/", "0", "0", "0", "644",
             object.size());
    for (size_t i = 0; i < 68; i++)
        archive.push_back(header[i]);
    for (char byte : object)
        archive.push_back(byte);
    if (object.size() & 1)
        archive.push_back('\n');
    write_bytes(name, archive.data(), archive.size());
}

/* functions taken across files: what they name of their own file is still one object, in the program's */
constexpr const char *taker_source = R"(
struct Pair { int a, b; };
int product(const Pair &p);
int next();
int element(int i);
int once();
const char *word(int i);
int through_shared();
int far(int x);
int largest(int a, int b, int c);
void fail(int code);
void not_there();
static int shared() { return 100; }   /* the other's is another function */
int next_there();
extern "C" int run()
{
    Pair p{3, 4};
    if (product(p) != 12)
        return 1;
    if (next() != 1 || next_there() != 2 || next() != 3)
        return 2;
    for (int i = 0; i < 4; i++)
        if (element(i) != 10 * i + 1)
            return 3;
    if (once() != 1 || once() != 2)
        return 4;
    if (word(1)[0] != 'o' || word(0)[0] != 'z')
        return 5;
    if (through_shared() + shared() != 107)
        return 6;
    if (far(5) != 16)
        return 7;
    if (largest(3, 9, 4) != 9)
        return 8;
#ifdef INLINED
    /* the calls are gone only when the bodies are known here: the program has no not_there */
    if (product(p) != 12 || far(5) != 16)
        not_there();
#endif
    fail(expected);
    return 9;
}
)";
constexpr const char *given_source = R"(
struct Pair { int a, b; };
int product(const Pair &p) { return p.a * p.b; }
static int counter;
int next() { return ++counter; }
int next_there() { return next(); }
static const int table[4] = {1, 11, 21, 31};
static int entry(int i) { return table[i]; }
int element(int i) { return entry(i); }
int once() { static int n; return ++n; }
const char *word(int i) { return i ? "one" : "zero"; }
int shared() { return 7; }
int through_shared() { return shared(); }
int farther(int x);
int far(int x) { return farther(x) + 1; }
template <class T> [[gnu::noinline]] T larger(T a, T b) { return a < b ? b : a; }
int largest(int a, int b, int c) { return larger(a, larger(b, c)); }
void fail(int code) { throw code; }
)";
constexpr const char *third_source = R"(
int farther(int x) { return 3 * x; }
/* what a throw needs of the runtime: it ends the program with what was thrown */
extern "C" {
void __cxa_throw(void *what, void *, void (*)(void *))
{
#ifdef __x86_64__
    __asm__ volatile("syscall" : : "a"(60), "D"(*(int *)what) : "rcx", "r11", "memory");
#else
    register long number __asm__("x8") = 93;
    register long status __asm__("x0") = *(int *)what;
    __asm__ volatile("svc #0" : : "r"(number), "r"(status));
#endif
    __builtin_unreachable();
}
void *__cxa_allocate_exception(unsigned long) { static long room[4]; return room; }
void __gxx_personality_v0() {}
void _Unwind_Resume(void *) {}
long _ZTIi[2];
}
)";
void sources()
{
    write_bytes("start.cpp", start_source, strlen(start_source));
    write_bytes("main.cpp", main_source, strlen(main_source));
    write_bytes("other.cpp", other_source, strlen(other_source));
    write_bytes("plain.cpp", plain_source, strlen(plain_source));
    write_bytes("taker.cpp", taker_source, strlen(taker_source));
    write_bytes("given.cpp", given_source, strlen(given_source));
    write_bytes("third.cpp", third_source, strlen(third_source));
    CHECK(compile({"-c", "start.cpp", "-o", "start.o"}) == 0);
    CHECK(compile({"-c", "-O2", "plain.cpp", "-o", "plain.o"}) == 0);
}

constexpr int thrown = 77;

void across(const char *level)
{
    const auto unit = [level](const char *source, const char *object, const char *mode, const char *define) {
        return compile({"-c", level, "-fno-pic", mode, define, "-Dexpected=77", source, "-o", object}) == 0;
    };
    CHECK(unit("taker.cpp", "taker.n.o", "-fno-lto", "-DPLAIN"));
    CHECK(unit("given.cpp", "given.n.o", "-fno-lto", "-DPLAIN"));
    CHECK(unit("third.cpp", "third.n.o", "-fno-lto", "-DPLAIN"));
    CHECK(link_here({"start.o", "taker.n.o", "given.n.o", "third.n.o", "-o", "apart"}) == 0);
    CHECK(run("apart") == thrown);
    CHECK(unit("taker.cpp", "taker.o", "-flto", "-DPLAIN"));
    CHECK(unit("given.cpp", "given.o", "-flto", "-DPLAIN"));
    CHECK(unit("third.cpp", "third.o", "-flto", "-DPLAIN"));
    CHECK(link_here({"start.o", "taker.o", "given.o", "third.o", "-o", "across"}) == 0);
    CHECK(run("across") == thrown);
    CHECK(link_here({"start.o", "third.o", "given.o", "taker.o", "-o", "across"}) == 0);
    CHECK(run("across") == thrown);
    CHECK(link_here({"start.o", "taker.n.o", "given.o", "third.o", "-o", "across"}) == 0);
    CHECK(run("across") == thrown);
    /* a member from which everything was taken stays, for what the copies name in it */
    archive_write("given.a", "given.o");
    CHECK(link_here({"start.o", "taker.o", "third.o", "given.a", "-o", "across"}) == 0);
    CHECK(run("across") == thrown);
    /* units compiled in different ways take nothing from each other */
    CHECK(compile({"-c", "-Os", "-fno-pic", "-flto", "given.cpp", "-o", "given.s.o"}) == 0);
    CHECK(link_here({"start.o", "taker.o", "given.s.o", "third.o", "-o", "across"}) == 0);
    CHECK(run("across") == thrown);
    if (!strcmp(level, "-O0"))
        return;
    /* the shape: a call that is only gone if the functions of two other files were inlined */
    CHECK(unit("taker.cpp", "taker.i.o", "-flto", "-DINLINED"));
    CHECK(link_here({"start.o", "taker.i.o", "given.o", "third.o", "-o", "across"}) == 0);
    CHECK(run("across") == thrown);
    port::task_budget_set(1);
    CHECK(link_here({"start.o", "taker.i.o", "given.o", "third.o", "-o", "across1"}) == 0);
    port::task_budget_set(0);
    CHECK(same_bytes("across", "across1"));
    CHECK(unit("taker.cpp", "taker.n.o", "-fno-lto", "-DINLINED"));
    CHECK(link_here({"start.o", "taker.n.o", "given.n.o", "third.n.o", "-o", "none"}) != 0);
    CHECK(said("not_there"));
}

/* C's functions and C++'s, each taken by the other: a store of one and a load of the other of the same double are of
   one alias tag (`last` and `old` are the same object, which neither file can see) */
constexpr const char *cxx_source = R"(
extern "C" {
double exchange(double *p, double v);
int sum(const int *p, int n);
int next(void);
const char *name(int k);
int narrow(int);
extern int (*const table[2])(int);
double from_cxx(double *p) { double was = *p; *p = was + 1; return was; }
int c_side(double *p, double *q);
void not_there();
double object = 1;
double *volatile last = &object, *volatile old = &object;
int run()
{
    double *p = last, *q = old;
    const double before = *p;
    if (exchange(q, 5) != before || *p != 5)
        return 1;
    const int values[] = {1, 2, 3, 4};
    if (sum(values, 4) != 10)
        return 2;
    if (next() != 1 || next() != 2)
        return 3;
    if (name(1)[0] != 'o' || table[1](4) != 8)
        return 4;
    if (narrow(257) != 1)
        return 5;
#ifdef INLINED
    /* gone only when C's functions are inlined here, the one that narrows its argument too */
    if (sum(values, 0) != 0 || narrow(256) != 0)
        not_there();
#endif
    return c_side(p, q) ? expected : 6;
}
}
)";
constexpr const char *c_source = R"(
double exchange(double *p, double v) { double was = *p; *p = v; return was; }
int sum(const int *p, int n) { int s = 0; for (int i = 0; i < n; i++) s += p[i]; return s; }
static int calls;
int next(void) { return ++calls; }
const char *name(int k) { static const char *const names[] = {"zero", "one"}; return names[k]; }
static int same(int x) { return x; }
static int twice(int x) { return 2 * x; }
extern int (*const table[2])(int);
int (*const table[2])(int) = {same, twice};
int narrow(c) unsigned char c; { return c; }
double from_cxx(double *p);
int c_side(double *p, double *q)
{
    const double before = *p;
    return from_cxx(q) == before && *p == before + 1;
}
)";

void languages(const char *level)
{
    write_bytes("cxx.cpp", cxx_source, strlen(cxx_source));
    write_bytes("c.c", c_source, strlen(c_source));
    const auto unit = [level](const char *source, const char *object, const char *mode, const char *define) {
        /* (what the language is does not make two units different) */
        const char *edition = source[1] == '.' ? "-std=gnu17" : "-std=c++20";
        return compile({"-c", level, "-fno-pic", "-w", edition, mode, define, "-Dexpected=77", source, "-o",
                        object}) == 0;
    };
    CHECK(unit("cxx.cpp", "cxx.n.o", "-fno-lto", "-DPLAIN"));
    CHECK(unit("c.c", "c.n.o", "-fno-lto", "-DPLAIN"));
    CHECK(unit("cxx.cpp", "cxx.o", "-flto", "-DPLAIN"));
    CHECK(unit("c.c", "c.o", "-flto", "-DPLAIN"));
    for (const char *a : {"cxx.n.o", "cxx.o"})
        for (const char *b : {"c.n.o", "c.o"}) {
            CHECK(link_here({"start.o", a, b, "-o", "languages"}) == 0);
            CHECK(run("languages") == thrown);
        }
    if (!strcmp(level, "-O0"))
        return;
    CHECK(unit("cxx.cpp", "cxx.i.o", "-flto", "-DINLINED"));
    CHECK(link_here({"start.o", "cxx.i.o", "c.o", "-o", "languages"}) == 0);
    CHECK(run("languages") == thrown);
}

/* a static inline function that another file's copy calls: named there, it is no inline definition that C leaves to
   others ([C11 6.7.4p7]) */
constexpr const char *static_inline_source = R"(
int sink(int);
static inline int large(int x)
{
    for (int i = 0; i < 4; i++) {
        x += sink(i) * 3; x ^= sink(x + 1); x += sink(x * 7); x ^= sink(x - 5);
        x += sink(i ^ 9); x ^= sink(x + 11); x += sink(x * 17); x ^= sink(x - 15);
        x += sink(i ^ 19); x ^= sink(x + 21); x += sink(x * 27); x ^= sink(x - 25);
    }
    return x;
}
__attribute__((gnu_inline)) static inline int large_gnu(int x)
{
    for (int i = 0; i < 4; i++) {
        x -= sink(i) * 3; x ^= sink(x + 2); x -= sink(x * 7); x ^= sink(x - 6);
        x -= sink(i ^ 9); x ^= sink(x + 12); x -= sink(x * 17); x ^= sink(x - 16);
        x -= sink(i ^ 19); x ^= sink(x + 22); x -= sink(x * 27); x ^= sink(x - 26);
    }
    return x;
}
int first(int x) { return large(x) + large_gnu(x); }
int second(int x) { return large(x + 3) - large_gnu(x + 3); }
)";

void static_inline(const char *level)
{
    write_bytes("inline.c", static_inline_source, strlen(static_inline_source));
    constexpr const char *caller = "int first(int), second(int);\n"
                                   "int sink(int x) { return x & 1; }\n"
                                   "int run(void) { return (first(0) * 5 + second(-3)) & 127; }\n";
    write_bytes("caller.c", caller, strlen(caller));
    int status[2] = {-1, -1};
    for (int i = 0; i < 2; i++) {
        const char *mode = i ? "-flto" : "-fno-lto";
        CHECK(compile({"-c", level, "-fno-pic", mode, "inline.c", "-o", "inline.o"}) == 0);
        CHECK(compile({"-c", level, "-fno-pic", mode, "caller.c", "-o", "caller.o"}) == 0);
        CHECK(link_here({"start.o", "caller.o", "inline.o", "-o", "inline"}) == 0);
        status[i] = run("inline");
    }
    CHECK(status[0] == status[1]);
}

#ifdef __x86_64__
/* what another file of the program defines is read where it is: a variable off the instruction pointer, a
   thread-local as one operand in %fs, neither through a register with its address */
constexpr const char *image_source = R"(
extern __thread long counter; extern __thread int small; extern __thread long several[3];
extern struct { long first, second, third; } shared;
long room[64];
int run(void)
{
    long *base = room + 32, status;
    __asm__ volatile("syscall" : "=a"(status) : "0"(158L), "D"(0x1002L), "S"(base) : "rcx", "r11", "memory");
    *base = (long)base;
    counter += 40;
    small++;
    several[2] = counter * small;
    shared.third += several[2];
    return (int)(shared.third + shared.second + counter - 7);
}
)";
constexpr const char *image_other = R"(
__thread long counter; __thread int small; __thread long several[3];
struct { long first, second, third; } shared = {1, 2, 2};
)";

int occurrences(const Bytes &bytes, std::string_view pattern)
{
    int n = 0;
    for (size_t i = 0; i + pattern.size() <= bytes.size(); i++)
        n += std::string_view(&bytes[i], pattern.size()) == pattern;
    return n;
}

void in_image(const char *level)
{
    write_bytes("image.c", image_source, strlen(image_source));
    write_bytes("defines.c", image_other, strlen(image_other));
    for (const char *mode : {"-fno-lto", "-flto"})
        for (const char *position : {"-fPIC", "-fPIE", "-fno-pic"}) {
            CHECK(compile({"-c", level, position, mode, "image.c", "-o", "image.o"}) == 0);
            CHECK(compile({"-c", level, position, mode, "defines.c", "-o", "defines.o"}) == 0);
            CHECK(link_here({"start.o", "image.o", "defines.o", "-o", "image"}) == 0);
            CHECK(run("image") == thrown);
            if (strcmp(mode, "-flto") != 0 || !strcmp(level, "-O0"))
                continue;
            /* movq %fs:0, REG is where an address is made; movl REG, %fs:small one of the operands */
            Bytes program;
            read_bytes("image", &program);
            using std::operator""sv;
            CHECK(occurrences(program, "\x64\x48\x8b\x04\x25\x00\x00\x00\x00"sv) == 0);
            CHECK(occurrences(program, "\x64\x89"sv) > 0);
        }
    /* a shared object asks for what another object may define in its place */
    CHECK(compile({"-c", level, "-fPIC", "-flto", "defines.c", "-o", "defines.o"}) == 0);
    CHECK(compile({"-c", level, "-fPIC", "-flto", "image.c", "-o", "image.o"}) == 0);
    CHECK(link_here({"-shared", "image.o", "defines.o", "-o", "image.so"}) == 0);
}
#endif

/* what nothing reaches is not in the program: functions, their data, and what only they refer to */
constexpr const char *dropped_source = R"(
int missing_function(int);
int small_taken(int x) { return x * 3; }
int dead_variable[100] = {1};
const int dead_table[4] = {5, 6, 7, 8};
[[gnu::noinline]] int dead_leaf(int x) { return dead_table[x & 3] + dead_variable[x]; }
int dead_caller(int x) { return dead_leaf(x) + missing_function(x); }
int dead_switch(int x)
{
    switch (x) {
    case 0: return dead_leaf(3);
    case 1: return dead_leaf(9);
    case 2: return dead_leaf(27);
    case 3: return dead_leaf(1);
    case 4: return dead_leaf(8);
    case 5: return dead_leaf(5);
    }
    return 0;
}
[[gnu::used]] static int kept_used(int x) { return x + 11; }
[[gnu::used]] static int kept_variable = 4;
[[gnu::section("table_entries")]] int kept_in_section = 9;
int kept_for_native(int x) { return x + 1; }
int kept_for_asm() { return 2; }
[[gnu::visibility("hidden")]] int hidden_unreached(int x) { return x - 1; }
int (*volatile kept_pointer)(int) = kept_for_native;
)";
constexpr const char *native_source = R"(
int kept_for_native(int);
int native_dead(int x) { return x + 2; }
int through_native(int x) { return kept_for_native(x); }
)";
constexpr const char *reaching_source = R"(
int small_taken(int);
int through_native(int);
__asm__(".data\n.quad _Z12kept_for_asmv\n.text\n");
extern "C" int run()
{
    return small_taken(3) == 9 && through_native(4) == 5 ? expected : 1;
}
)";
constexpr const char *exported_source = R"(
int exported(int x) { return x * x; }
[[gnu::visibility("hidden")]] int hidden_unreached(int x) { return x - 1; }
)";
/* whether a program's symbol table, or anything else in it, has the name */
bool names(const char *program, std::string_view name)
{
    Bytes bytes;
    read_bytes(program, &bytes);
    return std::string_view(bytes.data(), bytes.size()).find(name) != std::string_view::npos;
}

void unreached(const char *level)
{
    write_bytes("dropped.cpp", dropped_source, strlen(dropped_source));
    write_bytes("native.cpp", native_source, strlen(native_source));
    write_bytes("reaching.cpp", reaching_source, strlen(reaching_source));
    CHECK(compile({level, "-c", "native.cpp", "-o", "native.o"}) == 0);
    for (const char *extra : {"-fno-pic", "-g", "-fPIC"}) {
        CHECK(compile({level, "-flto", extra, "-c", "dropped.cpp", "-o", "dropped.o"}) == 0);
        CHECK(compile({level, "-flto", extra, "-Dexpected=42", "-c", "reaching.cpp", "-o", "reaching.o"}) == 0);
        CHECK(link_here({"start.o", "reaching.o", "dropped.o", "native.o", "-o", "reached"}) == 0);
        CHECK(run("reached") == 42);
        if (std::string_view(extra) != "-g") /* (the debug information names all) */
            for (const char *name : {"dead_leaf", "dead_caller", "dead_switch", "dead_variable", "dead_table",
                                     "small_taken", "hidden_unreached", "missing_function", "kept_pointer"})
                CHECK(!names("reached", name));
        for (const char *name :
             {"kept_used", "kept_variable", "kept_in_section", "kept_for_native", "kept_for_asm", "native_dead"})
            CHECK(names("reached", name));
    }
    /* a shared object keeps what it exports */
    write_bytes("exported.cpp", exported_source, strlen(exported_source));
    CHECK(compile({level, "-flto", "-fPIC", "-c", "exported.cpp", "-o", "exported.o"}) == 0);
    CHECK(link_here({"-shared", "exported.o", "-o", "exported.so"}) == 0);
    CHECK(names("exported.so", "_Z8exportedi"));
    CHECK(!names("exported.so", "hidden_unreached"));
}

void archives()
{
    archive_write("other.a", "other.o");
    CHECK(link_here({"start.o", "main.o", "plain.o", "other.a", "-o", "archived"}) == 0);
    CHECK(run("archived") == expected);
    CHECK(link_here({"start.o", "main.native.o", "plain.o", "other.a", "-o", "archived"}) == 0);
    CHECK(run("archived") == expected);
    /* a member that only the made code asks for (memcpy, which no symbol table named) is a unit too */
    constexpr const char *copy = "struct Big { long at[400]; };\n"
                                 "void copy(Big *to, const Big *from) { *to = *from; }\n"
                                 "Big a, b;\n"
                                 "extern \"C\" int run() { b.at[399] = 7; copy(&a, &b); return (int)a.at[399]; }\n";
    constexpr const char *memory = "extern \"C\" void *memcpy(void *to, const void *from, unsigned long n)\n"
                                   "{ for (unsigned long i = 0; i < n; i++)\n"
                                   "      ((volatile char *)to)[i] = ((const char *)from)[i];\n"
                                   "  return to; }\n";
    write_bytes("copy.cpp", copy, strlen(copy));
    write_bytes("memory.cpp", memory, strlen(memory));
    CHECK(compile({"-c", "-Os", "-fno-pic", "-flto", "copy.cpp", "-o", "copy.o"}) == 0);
    CHECK(compile({"-c", "-O1", "-fno-pic", "-flto", "-fno-builtin", "memory.cpp", "-o", "memory.o"}) == 0);
    archive_write("memory.a", "memory.o");
    CHECK(link_here({"start.o", "copy.o", "memory.a", "-o", "copied"}) == 0);
    CHECK(run("copied") == 7);
}

/* a file that an asm includes is read at the link: the object has its symbols, not its bytes */
void included_bytes()
{
    Bytes data;
    for (int i = 0; i < 100000; i++)
        data.push_back(33);
    write_bytes("included.bin", data.data(), data.size());
    std::array<char, 8192> source{};
    snprintf(source.data(), source.size(),
             "asm(\".data\\n.globl included\\nincluded:\\n.incbin \\\"%s/included.bin\\\"\\n.text\\n\");\n"
             "extern \"C\" const char included[];\n"
             "extern \"C\" int run() { return included[99999]; }\n",
             directory);
    write_bytes("included.cpp", source.data(), strlen(source.data()));
    CHECK(compile({"-c", "-O2", "-fno-pic", "-flto", "included.cpp", "-o", "included.o"}) == 0);
    Bytes object;
    read_bytes("included.o", &object);
    CHECK(!object.empty() && object.size() < 20000);
    CHECK(link_here({"start.o", "included.o", "-o", "including"}) == 0);
    CHECK(run("including") == 33);
}

void refused()
{
    CHECK(link_here({"start.o", "main.o", "plain.o", "-o", "none"}) != 0);
    CHECK(said("undefined symbol: twice(int)") || said("undefined symbol: _Z5twicei"));
    CHECK(link_here({"start.o", "main.o", "other.o", "other.native.o", "plain.o", "-o", "none"}) != 0);
    CHECK(said("duplicate symbol"));

    /* the unit's header begins with its magic: behind it the format, then the hash of the compiler's tables */
    Bytes object;
    read_bytes("other.o", &object);
    size_t at = 0;
    while (at + 4 < object.size() && memcmp(&object[at], "ORUL", 4) != 0)
        at++;
    CHECK(at + 200 < object.size());
    for (size_t offset : {size_t{8}, size_t{150}}) {
        const char kept = object[at + offset];
        object[at + offset] = static_cast<char>(kept ^ 0x40);
        write_bytes("bad.o", object.data(), object.size());
        object[at + offset] = kept;
        fflush(stderr);
        CHECK(link_here({"start.o", "main.o", "bad.o", "plain.o", "-o", "none"}) != 0);
        CHECK(said(offset == 8 ? "from another version of the compiler" : "a damaged object of -flto"));
    }
    /* a program without the compiler */
    const ld::UnitsCompiler compiler = ld::units_compiler;
    ld::units_compiler = {};
    CHECK(link_here({"start.o", "main.o", "other.o", "plain.o", "-o", "none"}) != 0);
    CHECK(said("this linker has no compiler"));
    ld::units_compiler = compiler;
}

} // namespace

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    directory = argv[1];
    port::path_make_directory(directory); /* (it may be there) */
    ld::units_compiler.compile = vroom::link_units_compile;
    sources();
    for (const char *level : {"-O0", "-O1", "-O2", "-O3"}) {
        programs(level);
        across(level);
        languages(level);
        static_inline(level);
#ifdef __x86_64__
        in_image(level);
#endif
    }
    for (const char *level : {"-O1", "-O2", "-O3"})
        unreached(level);
    archives();
    included_bytes();
    refused();
    return check_failures != 0;
}
