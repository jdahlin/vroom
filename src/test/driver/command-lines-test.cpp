/*
 * command-lines-test.cpp: command lines whose result was wrong without a message: several inputs, a target
 * vcc has no code for, and a program for a target v++ cannot link for.  Runs the driver in this process, for
 * the directory it is given.
 */
#include <array>
#include <atomic>
#include <stdio.h>
#include <string.h>

#include "../../bin/v++/in-process.h"
#include "frontend/lex/lex.h"
#include "port/fd.h"
#include "port/path.h"
#include "port/task.h"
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

int create_here(const char *name)
{
    std::array<char, 4096> path{};

    snprintf(path.data(), path.size(), "%s/%s", directory, name);
    return port::file_create(path.data());
}

void remove_here(const char *name)
{
    std::array<char, 4096> path{};

    snprintf(path.data(), path.size(), "%s/%s", directory, name);
    port::path_remove(path.data());
}

/* the ELF header's machine, 0 when there is no such object */
int object_machine(const char *path)
{
    std::array<unsigned char, 20> header{};
    FILE *f = open_here(path, "rb");

    if (!f)
        return 0;
    size_t n = fread(header.data(), 1, header.size(), f);
    fclose(f);
    if (n != header.size() || memcmp(header.data(), "\177ELF", 4) != 0)
        return 0;
    return header[18] | header[19] << 8;
}

bool contains(const char *path, const char *text)
{
    static std::array<char, 1 << 20> contents;
    size_t length = strlen(text);
    FILE *f = open_here(path, "rb");

    if (!f)
        return false;
    size_t n = fread(contents.data(), 1, contents.size(), f);
    fclose(f);
    for (size_t i = 0; i + length <= n; i++)
        if (!memcmp(contents.data() + i, text, length))
            return true;
    return false;
}

void write_text(const char *path, const char *text)
{
    FILE *f = open_here(path, "wb");

    if (!f) {
        CHECK(!"the test's directory can be written");
        return;
    }
    fputs(text, f);
    fclose(f);
}

/* COUNT words, the first the program's name; the output and the messages are in "out" and "messages" */
int words_run(size_t count, const char *const *words)
{
    const vxx::TestPlace place = {.directory = directory,
                                  .output = create_here("out"),
                                  .error = create_here("messages"),
                                  .is_alone = true};
    const int status = vxx::words_run(static_cast<int>(count), words, place);

    port::file_close(place.output);
    port::file_close(place.error);
    return status;
}

/* vcc on WORDS */
template <size_t N> int run(const char *const (&words)[N])
{
    std::array<const char *, N + 1> argv{"vcc"};

    for (const char *old : {"a.o", "b.o", "c.o", "r.o", "x.o", "x.d", "out", "messages"})
        remove_here(old);
    for (size_t i = 0; i < N; i++)
        argv[i + 1] = words[i];
    return words_run(argv.size(), argv.data());
}

constexpr int machine_x64 = 62, machine_arm64 = 183;
#define LINUX "--target=x86_64-linux-gnu"

/* what a build asks a compiler for before it compiles (src/cmake/host.cmake) */
void resource_directory()
{
    CHECK(run({"-print-resource-dir", "-resource-dir=/some/where"}) == 0);
    CHECK(contains("out", "/some/where\n"));
    CHECK(run({"-print-resource-dir"}) == 0);
    CHECK(contains("out", "\n"));
    CHECK(!contains("out", "/include\n"));
    CHECK(!contains("messages", "error"));
}

/* arm64 Linux has our <arm_neon.h>, not an installed clang's, which is written for clang's own builtins */
void arm_headers()
{
    FILE *source = open_here("neon.c", "w");
    CHECK(source != nullptr);
    if (!source)
        return;
    fputs("#include <arm_acle.h>\n", source);
    fclose(source);
    CHECK(run({"--target=aarch64-linux-gnu", "--sysroot=.", "-ffreestanding",
               "-M", "neon.c"}) == 0);
    CHECK(contains("out", "headers/arm_acle.h"));
    remove_here("neon.c");
}

void several_inputs()
{
    CHECK(run({LINUX, "-c", "a.c", "b.c"}) == 0);
    CHECK(contains("a.o", "in_a"));
    CHECK(contains("b.o", "in_b"));

    /* an error in one does not stop the others, and is not forgotten */
    CHECK(run({LINUX, "-c", "wrong.c", "b.c"}) != 0);
    CHECK(object_machine("b.o") == machine_x64);
    CHECK(run({LINUX, "-c", "b.c", "wrong.c"}) != 0);
    CHECK(run({LINUX, "-fsyntax-only", "wrong.c", "b.c"}) != 0);

    CHECK(run({LINUX, "-c", "a.c", "b.c", "-o", "x.o"}) != 0);
    CHECK(contains("messages", "cannot specify -o when generating multiple"));
    CHECK(object_machine("x.o") == 0);
    CHECK(run({LINUX, "-S", "a.c", "b.c", "-o", "x.o"}) != 0);
    CHECK(contains("messages", "cannot specify -o when generating multiple"));
    CHECK(run({LINUX, "-fsyntax-only", "a.c", "b.c", "-o", "x.o"}) == 0);
    /* -fsyntax-only wins over -c and -S */
    CHECK(run({LINUX, "-c", "-fsyntax-only", "a.c", "b.c", "-o", "x.o"}) == 0);
    CHECK(run({LINUX, "-S", "-fsyntax-only", "a.c", "-o", "x.o"}) == 0);
    /* -S over -c, in either order */
    CHECK(run({LINUX, "-c", "-S", "a.c", "-o", "both.s"}) == 0);
    CHECK(!object_machine("both.s") && contains("both.s", ".globl"));
    remove_here("both.s");
    CHECK(!contains("x.o", "in_"));
    CHECK(run({LINUX, "-c", "-fsyntax-only", "-MD", "-MF", "x.d", "a.c"}) == 0);
    CHECK(contains("x.d", "a.c"));
    CHECK(run({LINUX, "-x", "c++", "-fsyntax-only", "-MD", "-MF", "x.d",
               "a.c"}) == 0);
    CHECK(contains("x.d", "a.c"));
    CHECK(run({LINUX, "-c", "-fsyntax-only", "c.s"}) == 0);
    CHECK(object_machine("c.o") == 0);

    /* -x is for the inputs after it */
    CHECK(run({LINUX, "-c", "-x", "c++", "a.c", "-x", "c", "b.c"}) == 0);
    CHECK(contains("a.o", "_Z4in_av"));
    CHECK(object_machine("b.o") == machine_x64 && !contains("b.o", "_Z4in_bv"));
    CHECK(run({LINUX, "-c", "-x", "c++", "a.c", "-x", "none", "b.c"}) == 0);
    CHECK(contains("a.o", "_Z4in_av"));
    CHECK(object_machine("b.o") == machine_x64 && !contains("b.o", "_Z4in_bv"));

    CHECK(run({LINUX, "-c", "-xc++", "a.c", "-xc", "b.c"}) == 0);
    CHECK(contains("a.o", "_Z4in_av"));
    CHECK(object_machine("b.o") == machine_x64 && !contains("b.o", "_Z4in_bv"));
    CHECK(run({LINUX, "-c", "-xc++", "a.c"}) == 0);
    CHECK(contains("a.o", "_Z4in_av"));

    /* ... and an -x with none after it does nothing */
    CHECK(run({LINUX, "-c", "a.c", "-xc++"}) == 0);
    CHECK(object_machine("a.o") == machine_x64 && !contains("a.o", "_Z4in_av"));
    CHECK(contains("messages", "'-x c++' after last input file"));
    CHECK(run({LINUX, "-c", "-x", "c", "a.c", "-x", "none", "c.s"}) == 0);
    CHECK(contains("c.o", "in_c"));
    CHECK(run({LINUX, "-c", "-x", "c++", "-x", "none", "a.c"}) == 0);
    CHECK(object_machine("a.o") == machine_x64 && !contains("a.o", "_Z4in_av"));
    CHECK(run({LINUX, "-c", "-x", "rust", "r.txt", "-x", "none", "a.c"}) == 0);
    CHECK(contains("r.o", "in_r") && contains("a.o", "in_a"));
    CHECK(run({LINUX, "-c", "r.rs"}) == 0 && contains("r.o", "in_r"));
    CHECK(run({LINUX, "-c", "-xfoo", "a.c"}) != 0);
    CHECK(contains("messages", "language not recognized: 'foo'"));
    CHECK(object_machine("a.o") == 0);

    CHECK(run({LINUX, "-E", "a.c", "b.c"}) == 0);
    CHECK(contains("out", "in_a") && contains("out", "in_b"));

    /* an object is no input of a compile, and an option's value is none */
    write_text("other.o", "");
    CHECK(run({LINUX, "-c", "a.c", "other.o"}) == 0);
    CHECK(object_machine("a.o") == machine_x64);
    CHECK(run({LINUX, "-c", "-include", "b.c", "a.c", "-o", "x.o"}) == 0);
    CHECK(contains("x.o", "in_a") && contains("x.o", "in_b"));
    /* ... after -x too, where any word may be an input, and with an option
       that vcc ignores */
    for (const char *option :
         {"-iframework", "-F", "-MJ", "-ivfsoverlay", "-T", "-isysroot", "-L",
          "--serialize-diagnostics", "-framework"}) {
        CHECK(run({LINUX, "-x", "c", option, "value", "-c", "a.c", "-o",
                   "x.o"}) == 0);
        CHECK(contains("x.o", "in_a"));
        CHECK(run({LINUX, "-x", "c", "-c", "a.c", "-o", "x.o", option,
                   "value"}) == 0);
        CHECK(contains("x.o", "in_a"));
    }
}

void targets()
{
    for (const char *target : {"--target=amd64", "--target=amd64-linux-gnu"}) {
        CHECK(run({target, "-c", "a.c"}) == 0);
        CHECK(object_machine("a.o") == machine_x64);
    }
    CHECK(run({"--target=aarch64-linux-gnu", "-c", "a.c"}) == 0);
    CHECK(object_machine("a.o") == machine_arm64);
    for (const char *target :
         {"--target=riscv64-linux-gnu", "--target=i386-linux-gnu",
          "--target=x86_64-apple-macos", "--target=x86_64-linux-gnux32",
 "--target=x86_64-linux-muslx32", "--target=x86_64-pc-cygwin", "--target=x86_64-unknown-uefi",
          "--target=aarch64_be-linux-gnu", "--target=aarch64-w64-mingw32"}) {
        CHECK(run({target, "-c", "a.c"}) != 0);
        CHECK(contains("messages", "target"));
        CHECK(object_machine("a.o") == 0);
        CHECK(run({target, "-S", "a.c", "-o", "x.o"}) != 0);
        CHECK(run({target, "-fsyntax-only", "a.c"}) != 0);
    }
}

/* an option whose value is not there is an error, also for one that a handler reads */
void missing_values()
{
    for (const char *option : {"-MT", "-MQ", "-MF", "-o", "-target", "-I", "-isystem", "-iquote", "-D",
          "-include", "-x", "--sysroot", "-Xclang", "-L", "-l", "-T", "-arch", "-framework"}) {
        std::array<char, 64> message{};

        snprintf(message.data(), message.size(), "argument to '%s' is missing",
                 option);
        CHECK(run({LINUX, "-c", "a.c", option}) == 1);
        CHECK(contains("messages", message.data()));
        CHECK(object_machine("a.o") == 0);
    }
}

void make_directory(const char *name)
{
    std::array<char, 4096> path{};

    snprintf(path.data(), path.size(), "%s/%s", directory, name);
    port::path_make_directory(path.data());
}

/* clang: a directory both -I and -isystem name is searched where -isystem
   puts it, and its headers are a system's (-I/usr/include, which LibreOffice's
   configure adds, hid the C headers from the C++ library's) */
void user_directory_that_is_systems()
{
    make_directory("first");
    make_directory("second");
    write_text("first/which.h", "#define WHICH 1\n");
    write_text("second/which.h", "#define WHICH 2\n");
    write_text("one.c", "#include <which.h>\n_Static_assert(WHICH == 1, \"\");\n");
    write_text("two.c", "#include <which.h>\n_Static_assert(WHICH == 2, \"\");\n");
    CHECK(run({LINUX, "-fsyntax-only", "-Isecond", "-isystem", "first", "two.c"}) == 0);
    CHECK(run({LINUX, "-fsyntax-only", "-Isecond", "-isystem", "first", "-isystem", "second", "one.c"}) == 0);
    CHECK(run({LINUX, "-fsyntax-only", "-Isecond/", "-isystem", "first", "-isystem", "second", "one.c"}) == 0);
    CHECK(run({LINUX, "-fsyntax-only", "-Isecond", "-Ifirst", "-Isecond", "two.c"}) == 0);
}

/* clang's other spellings of -E and -H, and with -H the files a guard skips, as deep as one read there */
void included_files()
{
    write_text("inner.h", "#ifndef INNER\n#define INNER\n#endif\n");
    write_text("outer.h", "#pragma once\n#include \"inner.h\"\n#include \"inner.h\"\n");
    write_text("tree.cc", "#include \"outer.h\"\n#include \"outer.h\"\n#include \"inner.h\"\n");
    CHECK(run({LINUX, "--preprocess", "--trace-includes", "tree.cc"}) == 0);
    CHECK(contains("out", "# 1 \"tree.cc\""));
    CHECK(contains("messages", ". ./outer.h\n.. ./inner.h\n") ||
          contains("messages", ". outer.h\n.. inner.h\n"));
    CHECK(!contains("messages", "inner.h\n."));
    CHECK(run({LINUX, "-E", "-H", "-fshow-skipped-includes", "tree.cc"}) == 0);
    CHECK(contains("messages",
                   ". ./outer.h\n.. ./inner.h\n.. ./inner.h\n. ./outer.h\n. ./inner.h\n") ||
          contains("messages",
                   ". outer.h\n.. inner.h\n.. inner.h\n. outer.h\n. inner.h\n"));
}

/* clang's options among the front end's own -fcxx- ones, and what vcc refuses so that a build system's
   probe of it gets a true answer */
void clang_front_end_options()
{
    CHECK(run({LINUX, "-x", "c++", "-c", "-fmodules", "-fcxx-modules", "-fcxx-exceptions", "a.c"}) == 0);
    CHECK(run({LINUX, "-x", "c++", "-c", "-fcxx-not-an-option", "a.c"}) != 0);
    CHECK(run({LINUX, "-x", "c++", "-c", "-Wno-deprecated", "-fno-sized-deallocation", "-fno-aligned-allocation", "a.c"}) == 0);
    CHECK(!contains("messages", "warning"));
    CHECK(run({LINUX, "-x", "objective-c", "-c", "a.c"}) != 0);
    CHECK(contains("messages", "Objective-C is not supported"));
}

/* an option clang has not is an error, as a configure script's probe of one asks; one that vcc does
   nothing for is taken, with its value where that is joined to it */
void unknown_options()
{
    for (const char *option : {"-this_is_not_a_flag_any_compiler_has", "-fnot-an-option", "-print-nothing", "--nonsense"}) {
        CHECK(run({LINUX, "-c", option, "a.c"}) == 1);
        CHECK(contains("messages", "unknown argument"));
    }
    for (const char *option : {"-fno-plt", "-lm", "-Wl,--as-needed,-O1", "-ftemplate-backtrace-limit=0",
          "-fmacro-backtrace-limit=3", "-falign-loops=8", "-Qunused-arguments", "-fcheck-new"})
        CHECK(run({LINUX, "-c", option, "a.c"}) == 0);
    CHECK(run({LINUX, "-c", "-Wnot-a-warning", "a.c"}) == 0);
    CHECK(contains("messages", "warning: unknown warning option '-Wnot-a-warning'"));
    CHECK(run({LINUX, "-c", "-Wno-unknown-warning-option", "-Wnot-a-warning", "a.c"}) == 0);
    CHECK(!contains("messages", "unknown"));
    CHECK(run({LINUX, "-c", "-Werror", "-Wnot-a-warning", "a.c"}) == 1);
}

/* Objective-C++ is C++ with clang's macros of it; what is written with '@' is an error */
void objective_cxx()
{
    write_text("block.mm", "using Block = void (^)(void);\n#ifdef __OBJC__\nint in_block(Block b) { return !b; }\n#endif\n");
    CHECK(run({LINUX, "-c", "-fblocks", "block.mm"}) == 0);
    CHECK(contains("block.o", "in_block"));
    remove_here("block.o");
    CHECK(run({LINUX, "-x", "objective-c++", "-c", "a.c"}) == 0);
    write_text("class.mm", "@interface A\n@end\nvoid f(id, A *, Class, SEL) {}\n");
    CHECK(run({LINUX, "-c", "class.mm"}) == 0);
    CHECK(contains("class.o", "_Z1fP11objc_objectP1AP10objc_classP13objc_selector"));
    write_text("method.mm", "@interface A\n- (void)m;\n@end\n");
    CHECK(run({LINUX, "-c", "method.mm"}) != 0);
    /* (C++ has none of it) */
    write_text("class.cpp", "@interface A\n@end\n");
    CHECK(run({LINUX, "-c", "class.cpp"}) != 0);
    write_text("id.cpp", "int id, Class, SEL;\n");
    CHECK(run({LINUX, "-c", "id.cpp"}) == 0);
}

/* TEXT as verify.cpp, checked by -verify with OPTIONS: the exit status */
int verify(const char *text, const char *option = "-Xclang", const char *value = "-verify")
{
    write_text("verify.cpp", text);
    return run({LINUX, "-fsyntax-only", "-Xclang", "-verify", option, value, "verify.cpp"});
}

/* -verify: directives, their places, counts and patterns; every message is clang's (recorded from clang 23) */
void verify_mode()
{
    /* what is expected and nothing else: success, whatever the errors */
    CHECK(verify("#error abc // expected-error {{abc}}\n") == 0);
    CHECK(verify("// expected-error@+1 {{abc}}\n#error abc\n// expected-error@-1 0+ {{abc}}\n") == 0);
    CHECK(verify("// expected-no-diagnostics\nint x;\n") == 0);
    CHECK(verify("#error abc // #here\n#error abc\n// expected-error@#here {{abc}} expected-error@2 {{a}}\n") == 0);
    CHECK(verify("#error a(b)c\n// expected-error-re@* {{a(b){{[a-c]|x}}}}\n") == 0);
    CHECK(verify("#error a{{b}}\n// expected-error@*:* {{{a{{b}}}}}\n") == 0);
    CHECK(verify("/* expected-error@+2\\\n {{abc}} */\n#error abc\n") == 0);
    CHECK(verify("#warning w // expected-warning 1-2 {{w}}\n") == 0);
    /* a skipped group says nothing */
    CHECK(verify("#if 0\n// expected-error {{a}}\n#elif 1\n// expected-no-diagnostics\n#else\n"
                 "// expected-error {{a}}\n#endif\n") == 0);
    write_text("verify.cpp", "#error abc // chk-error {{abc}} expected-error {{x}}\n");
    CHECK(run({LINUX, "-fsyntax-only", "-Xclang", "-verify=chk", "verify.cpp"}) == 0);

    CHECK(verify("int x;\n") == 1);
    CHECK(contains("messages",
                   "error: no expected directives found: consider use of 'expected-no-diagnostics'\n"
                   "1 error generated.\n"));
    CHECK(verify("#error abc // expected-error {{abd}}\n") == 1);
    CHECK(contains("messages",
                   "error: 'expected-error' diagnostics expected but not seen: \n  File verify.cpp Line 1: abd\n"
                   "error: 'expected-error' diagnostics seen but not expected: \n  File verify.cpp Line 1: abc\n"
                   "2 errors generated.\n"));
    CHECK(verify("// expected-warning@+3 2 {{abc}}\n") == 1);
    CHECK(contains("messages", "\n  File verify.cpp Line 1 (directive at verify.cpp:1): abc\n") ||
          contains("messages", "\n  File verify.cpp Line 2 (directive at verify.cpp:1): abc\n"));
    CHECK(verify("// expected-no-diagnostics\n// expected-error {{a}}\n") == 1);
    CHECK(contains("messages",
                   "Line 2: 'expected-error' directive cannot follow 'expected-no-diagnostics' directive\n"));
    CHECK(verify("// expected-error@ {{z}} expected-error 3-2 {{z}} expected-error@#m {{q}} expected-error {{z\n") ==
          1);
    CHECK(contains("messages", "missing or invalid line number following '@' in expected string"));
    CHECK(contains("messages", "invalid range following '-' in expected string"));
    CHECK(contains("messages", "cannot find end ('}}') of expected string"));
    CHECK(contains("messages", "use of undefined marker '#m'"));
    CHECK(verify("// expected-error-re {{abc}}\n") == 1);
    CHECK(contains("messages", "cannot find start of regex ('{{') in abc"));

    /* an unexpected one is ignored, a missing one is not */
    CHECK(verify("#warning w\n// expected-no-diagnostics\n", "-Xclang", "-verify-ignore-unexpected=warning") == 0);
    CHECK(verify("#error w\n// expected-no-diagnostics\n", "-Xclang", "-verify-ignore-unexpected=warning,note") ==
          1);
    CHECK(verify("#error w\n// expected-error {{x}}\n", "-Xclang", "-verify-ignore-unexpected") == 1);
    CHECK(verify("int x;", "-Xclang", "-verify=1x") != 0);
    CHECK(contains("messages", "error: invalid value '1x' in '-verify=': a prefix begins with a letter"));
    CHECK(verify("int x;", "-Xclang", "-verify-ignore-unexpected=foo") != 0);
}

/* a failure on a thread that helps with the code is the job's: its message in the job's messages,
   no object, and this process goes on */
void failure_on_helper()
{
    FILE *f = open_here("many.c", "wb");

    CHECK(f != nullptr);
    if (!f)
        return;
    for (int i = 0; i < 400; i++)
        fprintf(f, "int many%d(int a) { return a * %d; }\n", i, i + 3);
    fclose(f);
    port::task_budget_set(4);
    for (int i = 0; i < 20; i++) {
        CHECK(run({LINUX, "-O2", "-fvcc-threads=4", "-fvir-passes=nonsense",
                   "-c", "many.c", "-o", "x.o"}) == 1);
        CHECK(contains("messages", "-fvir-passes: unknown item nonsense"));
        CHECK(object_machine("x.o") == 0);
        CHECK(port::task_stats_get().running == 0);
    }
    CHECK(run({LINUX, "-O2", "-fvcc-threads=4", "-c", "many.c", "-o",
               "x.o"}) == 0);
    CHECK(contains("x.o", "many399"));
    port::task_budget_set(0);
}

/* ... also when the others wait for the function it was walking: every function calls that one */
void failure_in_walk()
{
    FILE *f = open_here("calls.c", "wb");

    CHECK(f != nullptr);
    if (!f)
        return;
    fprintf(f, "static int shared(int a) { return a * 3 + 1; }\n");
    for (int i = 0; i < 400; i++)
        fprintf(f, "int calls%d(int a) { return shared(a) ^ %d; }\n", i, i);
    fclose(f);
    port::task_budget_set(4);
    for (const char *level : {"-O0", "-O1", "-O2"})
        for (const char *threads : {"-fvcc-threads=1", "-fvcc-threads=4"})
            for (int i = 0; i < 10; i++) {
                CHECK(run({LINUX, level, threads, "-fvcc-fail-walk=shared", "-c",
                           "calls.c", "-o", "x.o"}) == 1);
                CHECK(contains("messages", "out of memory"));
                CHECK(object_machine("x.o") == 0);
                CHECK(port::task_stats_get().running == 0);
            }
    CHECK(run({LINUX, "-O2", "-fvcc-threads=4", "-c", "calls.c", "-o", "x.o"}) ==
          0);
    CHECK(contains("x.o", "calls399"));
    port::task_budget_set(0);
}

/* a header made between two jobs of one process is found by the second, after a new cache epoch */
void header_made_later()
{
    std::array<char, 4096> made{};

    snprintf(made.data(), made.size(), "%s/made", directory);
    port::path_make_directory(made.data());
    remove_here("made/later.h");
    write_text("later.c", "#include <later.h>\n#if __has_include(<made.h>)\n"
                          "int has_made;\n#endif\n");
    write_text("later.h", "int in_first;\n");
    remove_here("made/made.h");
    CHECK(run({LINUX, "-c", "-Imade", "-I.", "later.c", "-o", "x.o"}) == 0);
    CHECK(contains("x.o", "in_first") && !contains("x.o", "has_made"));
    write_text("made/later.h", "int in_second;\n");
    write_text("made/made.h", "\n");
    lex::cache_epoch_advance(); /* (its files are the process's) */
    CHECK(run({LINUX, "-c", "-Imade", "-I.", "later.c", "-o", "x.o"}) == 0);
    CHECK(contains("x.o", "in_second") && contains("x.o", "has_made"));
}

/* a WebAssembly target: its sysroot's headers, clang's order, and an
   assembly file read as LLVM's syntax for it */
void webassembly()
{
    /* (emcc asks for the targets, vcpkg and CMake read the version from -v's
       messages) */
    CHECK(run({"-print-targets"}) == 0 && contains("out", "wasm32") &&
          contains("out", "wasm64"));
    CHECK(run({"-v"}) == 0 && contains("messages", "clang version "));
    /* (compiler-rt's and libc++'s CMake ask which target an option means) */
    for (const char *option : {"-print-target-triple", "-dumpmachine"}) {
        CHECK(run({"--target=x86_64-unknown-linux-gnu", option}) == 0 &&
              contains("out", "x86_64-unknown-linux-gnu\n"));
        CHECK(run({"--target=aarch64-linux-gnu", option}) == 0 &&
              contains("out", "aarch64"));
    }
    std::array<char, 4096> path{}, option{};

    for (const char *part : {"w", "w/include", "w/include/c++", "w/include/c++/v1",
                             "w/include/compat"}) {
        snprintf(path.data(), path.size(), "%s/%s", directory, part);
        port::path_make_directory(path.data());
    }
    write_text("w/include/c++/v1/vector", "#include_next <vector>\n#include <xlocale.h>\n");
    write_text("w/include/vector", "int vector_below;\n");
    write_text("w/include/compat/xlocale.h", "int locale_below;\n#include_next <xlocale.h>\n");
    write_text("w/include/xlocale.h", "int plain_below;\n");
    write_text("w.cpp", "#include <vector>\n");
    write_text("w.s", "\t.functype\tin_w () -> ()\n\t.section\t.text.in_w,\"\",@\n"
                      "\t.globl\tin_w\n\t.type\tin_w,@function\nin_w:\n"
                      "\t.functype\tin_w () -> ()\n\tend_function\n");
    snprintf(option.data(), option.size(), "--sysroot=%s/w", directory);
    for (const char *target : {"--target=wasm32-unknown-emscripten", "--target=wasm64-unknown-emscripten"}) {
        CHECK(run({target, option.data(), "-c", "w.cpp", "-o", "x.o"}) == 0);
        CHECK(contains("x.o", "vector_below") && contains("x.o", "locale_below") && contains("x.o", "plain_below"));
        CHECK(run({target, "-c", "w.s", "-o", "x.o"}) == 0);
        CHECK(contains("x.o", "asm") && contains("x.o", "in_w"));
    }
    /* what contradicts itself or is another target's is an error, as clang's */
    const char *wasm32 = "--target=wasm32-unknown-emscripten";
    for (const auto &[given, against] : std::to_array<std::array<const char *, 2>>({
             {"-pthread", "-mno-atomics"},
             {"-pthread", "-mno-bulk-memory"},
             {"-fwasm-exceptions", "-mno-exception-handling"},
             {"-fPIC", "-mno-mutable-globals"},
             {"-O1", "-mabi=multivalue"},
             {"-O1", "-mexec-model=foo"},
         })) {
        CHECK(run({wasm32, given, against, "-c", "w.s", "-o", "x.o"}) != 0);
        CHECK(run({wasm32, given, "-c", "w.s", "-o", "x.o"}) == 0);
    }
}

/* a --sysroot has the C library's headers and libstdc++'s, never the host's */
void sysroot_headers()
{
    std::array<char, 4096> path{}, option{};

    for (const char *part :
         {"sys", "sys/usr", "sys/usr/include", "sys/usr/include/x86_64-linux-gnu", "sys/usr/include/c++",
          "sys/usr/include/c++/12", "sys/usr/lib", "sys/usr/lib/gcc", "sys/usr/lib/gcc/x86_64-linux-gnu",
          "sys/usr/lib/gcc/x86_64-linux-gnu/12"}) {
        snprintf(path.data(), path.size(), "%s/%s", directory, part);
        port::path_make_directory(path.data());
    }
    write_text("sys/usr/lib/gcc/x86_64-linux-gnu/12/crtbegin.o", "");
    write_text("sys/usr/include/stdlib.h", "int stdlib_below;\n");
    write_text("sys/usr/include/x86_64-linux-gnu/multi.h", "int multi_below;\n");
    write_text("sys/usr/include/c++/12/vector", "int vector_below;\n");
    write_text("sys.cpp", "#include <stdlib.h>\n#include <multi.h>\n#include <vector>\n");
    write_text("host.cpp", "#include <stdio.h>\n");
    snprintf(option.data(), option.size(), "--sysroot=%s/sys", directory);
    CHECK(run({LINUX, option.data(), "-c", "sys.cpp", "-o", "x.o"}) == 0);
    CHECK(contains("x.o", "stdlib_below") && contains("x.o", "multi_below") && contains("x.o", "vector_below"));
    CHECK(run({LINUX, option.data(), "-c", "host.cpp", "-o", "x.o"}) != 0);
    CHECK(contains("messages", "'stdio.h' file not found"));
}

/* a --sysroot with Rust's library is looked past for the C one only where a
   Rust crate is linked */
void rust_sysroot()
{
    std::array<char, 4096> path{}, option{};

    for (const char *part : {"rust", "rust/lib", "rust/lib/rustlib"}) {
        snprintf(path.data(), path.size(), "%s/%s", directory, part);
        port::path_make_directory(path.data());
    }
    snprintf(option.data(), option.size(), "--sysroot=%s/rust", directory);
    write_text("a.o", "");
    for (const char *source : {"a.c", "a.o"}) {
        std::array<const char *, 5> words = {"vcc", option.data(), source, "-o",
                                             "x"};

        CHECK(words_run(words.size(), words.data()) != 0);
        CHECK(contains("messages", "no GCC installation"));
    }
}

/* -fsanitize=array-bounds where nothing is checked says so */
void unchecked_bounds()
{
    const char *said = "warning: -fsanitize=array-bounds is not implemented yet";

    CHECK(run({LINUX, "-x", "c++", "-c", "-fsanitize=array-bounds", "a.c"}) == 0);
    CHECK(contains("messages", said));
    CHECK(run({LINUX, "-c", "-fsanitize=bounds", "-fsanitize-trap=undefined",
               "a.c"}) == 0);
    CHECK(contains("messages", said));
    /* it is an ordinary warning */
    CHECK(run({LINUX, "-c", "-fsanitize=bounds", "-w", "a.c"}) == 0);
    CHECK(!contains("messages", said));
    CHECK(run({LINUX, "-c", "-fsanitize=bounds", "-Werror", "a.c"}) != 0);
    CHECK(run({LINUX, "-x", "c++", "-c", "-fsanitize=undefined", "-Werror",
               "a.c"}) != 0);
    CHECK(run({LINUX, "-c", "-fsanitize=undefined", "-Werror",
               "-Wno-unused-command-line-argument", "a.c"}) == 0);
    for (const char *trap :
         {"-fsanitize-trap", "-fsanitize-trap=all",
          "-fsanitize-trap=array-bounds", "-fsanitize-undefined-trap-on-error"}) {
        CHECK(run({LINUX, "-x", "c++", "-c", "-fsanitize=array-bounds", trap,
                   "a.c"}) == 0);
        CHECK(!contains("messages", "warning"));
    }
    CHECK(run({LINUX, "-c", "-fsanitize=bounds", "-fno-sanitize=array-bounds",
               "a.c"}) == 0);
    CHECK(!contains("messages", "warning"));
}

/* an option of clang's that is not implemented, and changes what one gets, says so */
void unimplemented_options()
{
    struct Case {
        const char *option, *off, *said;
    };
    static const auto cases = std::to_array<Case>({
        {"-fsanitize=address", "-fno-sanitize=address",
         "warning: -fsanitize=address is not implemented yet: nothing is checked"},
        {"-fsanitize=leak,thread", "-fno-sanitize=all",
         "warning: -fsanitize=thread is not implemented yet: nothing is checked"},
        {"-fsanitize=undefined", "-fno-sanitize=undefined,bounds",
         "warning: -fsanitize=undefined is not implemented yet: nothing is checked"},
        {"-flto=thin", "-fno-lto", "warning: -flto=thin is not implemented yet"},
        {"-fopenmp", "-fno-openmp", "warning: -fopenmp is not implemented yet"},
        {"-ftrapv", "-fno-trapv", "warning: -ftrapv is not implemented yet"},
        {"-fprofile-use=x", "-fno-profile-use",
         "warning: -fprofile-use=x is not implemented yet"},
        {"-ftrivial-auto-var-init=pattern", "-ftrivial-auto-var-init=zero",
         "warning: -ftrivial-auto-var-init=pattern is not implemented yet"},
        {"--coverage", "-w", "warning: --coverage is not implemented yet"},
        {"-gsplit-dwarf", "-gno-split-dwarf",
         "warning: -gsplit-dwarf is not implemented yet"},
        {"-fsanitize-coverage=trace-pc", "-fno-sanitize-coverage=trace-pc",
         "warning: -fsanitize-coverage=trace-pc is not implemented yet"},
        {"-fsanitize=alloc-token", "-fno-sanitize=alloc-token",
         "warning: -fsanitize=alloc-token is not implemented yet"},
    });

    for (const Case &c : cases) {
        for (const char *language : {"c", "c++"}) {
            CHECK(run({LINUX, "-x", language, "-c", c.option, "a.c"}) == 0);
            CHECK(contains("messages", c.said));
            CHECK(run({LINUX, "-x", language, "-c", c.option, c.off, "a.c"}) == 0);
            CHECK(!contains("messages", "warning"));
        }
    }
    /* once, and not with array-bounds' own warning */
    CHECK(run({LINUX, "-c", "-fsanitize=undefined", "a.c"}) == 0);
    CHECK(!contains("messages", "array-bounds"));
    CHECK(run({LINUX, "-x", "c++", "-c", "-fsanitize=undefined",
               "-fsanitize-trap", "a.c"}) == 0);
    CHECK(contains("messages", "only array bounds are checked"));

    CHECK(run({LINUX, "-c", "-flto", "-Werror", "a.c"}) != 0);
    CHECK(run({LINUX, "-c", "-flto", "-Werror",
               "-Wno-unused-command-line-argument", "a.c"}) == 0);
    /* -Qunused-arguments is clang's way to have none of them, errors neither */
    for (const char *error : {"-Wall", "-Werror", "-Werror=unused-command-line-argument"}) {
        CHECK(run({LINUX, "-c", error, "-Qunused-arguments", "-flto", "-fsanitize=address,bounds", "a.c"}) == 0);
        CHECK(!contains("messages", "warning"));
    }
    CHECK(run({LINUX, "-c", "-Werror=unused-command-line-argument", "-flto", "a.c"}) != 0);
    /* C's alone: C++ has no randomize_layout, and its projects ask for the
       analysis of locks with -Werror */
    for (const char *option : {"-frandomize-layout-seed=1", "-frandomize-layout-seed-file=x", "-Wthread-safety", "-Wthread-safety-analysis"}) {
        CHECK(run({LINUX, "-c", "-Werror", option, "a.c"}) != 0);
        CHECK(contains("messages", "is not implemented yet"));
        CHECK(run({LINUX, "-x", "c++", "-c", "-Werror", option, "a.c"}) == 0);
    }
    CHECK(run({LINUX, "-c", "-Werror", "-Wthread-safety", "-Wno-thread-safety", "a.c"}) == 0);
    for (const char *option : {"-Wframe-larger-than=", "-Wframe-larger-than=x", "-Wframe-larger-than=-1"})
        CHECK(run({LINUX, "-c", option, "a.c"}) != 0);
    /* C++ has no tentative definitions */
    CHECK(run({LINUX, "-c", "-Werror", "-fcommon", "a.c"}) != 0);
    CHECK(run({LINUX, "-x", "c++", "-c", "-Werror", "-fcommon", "a.c"}) == 0);
    /* what changes nothing one can see is silent */
    CHECK(run({LINUX, "-c", "-funroll-loops", "-fno-plt",
               "-fpatchable-function-entry=2", "a.c"}) == 0);
    CHECK(!contains("messages", "warning"));
    /* what clang does not know is an error, as clang's */
    CHECK(run({LINUX, "-c", "-fnot-an-option", "a.c"}) != 0);
    CHECK(contains("messages", "unknown argument: '-fnot-an-option'"));
    CHECK(run({"--target=aarch64-linux-gnu", "-c",
               "-mbranch-protection=standard", "a.c"}) == 0);
    CHECK(contains("messages",
                   "warning: -mbranch-protection=standard is not implemented"));
}

/* the options that say where files are, and what the command was */
void places()
{
    make_directory("place");
    write_text("place/there.c", "int in_there(void) { return 3; }\n");
    remove_here("place/x.o");
    CHECK(run({LINUX, "-working-directory=place", "-c", "there.c", "-o",
               "x.o"}) == 0);
    CHECK(contains("place/x.o", "in_there"));
    CHECK(run({LINUX, "-working-directory", "not-there", "-c", "a.c"}) != 0);

    /* -MJ: an entry for each source, behind those that are there */
    remove_here("commands.json");
    CHECK(run({LINUX, "-MJ", "commands.json", "-c", "-DQ=\"x\"", "a.c", "b.c"}) == 0);
    CHECK(contains("commands.json", "\"file\": \"a.c\", \"output\": \"a.o\", \"arguments\": [\"vcc\", \"-xc\", \"a.c\", \"-o\", \"a.o\", \"-c\", \"-DQ=\\\"x\\\"\", \"--target=x86_64-linux-gnu\"]},\n"));
    CHECK(contains("commands.json", "\"file\": \"b.c\""));
    CHECK(run({LINUX, "-MJcommands.json", "-c", "c.s"}) == 0);
    CHECK(contains("commands.json", "\"file\": \"a.c\""));
    CHECK(contains("commands.json", "\"file\": \"c.s\""));
}

/* a response file's words are the command line's, wherever -c is */
void response_files()
{
    write_text("zz.c", "int is_zz[ZZ == 3 ? 1 : -1];\n");
    write_text("define.rsp", "-DZZ=3\n");
    write_text("whole.rsp", "-c 'zz.c' -o \"x.o\"\n@define.rsp\n");
    CHECK(run({LINUX, "-c", "zz.c", "-o", "x.o"}) != 0);
    CHECK(run({LINUX, "@define.rsp", "-c", "zz.c", "-o", "x.o"}) == 0);
    CHECK(contains("x.o", "is_zz"));
    CHECK(run({LINUX, "-c", "zz.c", "@define.rsp", "-o", "x.o"}) == 0);
    remove_here("x.o");
    CHECK(run({LINUX, "@whole.rsp"}) == 0);
    CHECK(contains("x.o", "is_zz"));
    /* several inputs, each with the file's options */
    write_text("two.rsp", "zz.c a.c -DZZ=3\n");
    CHECK(run({LINUX, "-c", "@two.rsp"}) == 0);
    CHECK(contains("zz.o", "is_zz") && contains("a.o", "in_a"));
    /* one that is not there is an error, unless it is an option's value */
    CHECK(run({LINUX, "-c", "a.c", "@missing.rsp"}) != 0);
    CHECK(contains("messages", "no such file or directory: '@missing.rsp'"));
    CHECK(run({LINUX, "-c", "a.c", "-MD", "-MF", "x.d", "-MT", "@target"}) == 0);
    CHECK(contains("x.d", "@target"));
}

} // namespace

/* the page of a unit's diagnostics, with one and with none */
static void diagnostics_page()
{
    CHECK(run({"-fsyntax-only", "-fdiagnostics-add-output=html:file=page.html", "wrong.c"}) != 0);
    CHECK(contains("page.html", "<section class=\"error\"><pre>"));
    CHECK(contains("page.html", "<p class=\"sum\">1 error, 0 warnings</p>"));
    CHECK(run({"-fsyntax-only", "-fdiagnostics-add-output=html:file=page.html", "a.c"}) == 0);
    CHECK(contains("page.html", "<p>No diagnostics.</p>\n"));
}

/* less of a place is shown, and a header that is not there is a dependency */
static void parts_of_messages()
{
    write_text("d.cpp", "int f() { return 1 }\n");
    CHECK(run({"-fsyntax-only", "-fdiagnostics-style=clang", "-fno-show-column", "d.cpp"}) != 0);
    CHECK(contains("messages", "d.cpp:1: error: "));
    CHECK(run({"-fsyntax-only", "-fdiagnostics-style=clang", "-fno-show-source-location", "d.cpp"}) != 0);
    CHECK(!contains("messages", "d.cpp"));
    CHECK(run({"-fsyntax-only", "-fdiagnostics-style=clang", "-fno-diagnostics-show-line-numbers", "d.cpp"}) != 0);
    CHECK(contains("messages", "\nint f() { return 1 }\n"));
    CHECK(run({"-fsyntax-only", "-fdiagnostics-style=clang", "-fdiagnostics-absolute-paths", "./d.cpp"}) != 0);
    CHECK(contains("messages", "/d.cpp:1:"));
    CHECK(!contains("messages", "/./d.cpp"));

    write_text("g.c", "#include \"made/later.h\"\n#include <also.h>\nint g;\n");
    CHECK(run({"-M", "-MG", "g.c", "-MF", "g.d"}) == 0);
    CHECK(contains("g.d", "g.o: g.c made/later.h also.h"));
    CHECK(run({"-M", "g.c", "-MF", "g.d"}) != 0);
}

/* C's layout under -fshort-enums and -fpack-struct */
static void layout_options()
{
    write_text("e.c", "enum A { a, b = 200 }; enum B { c = -1, d = 300 }; enum C { e = 70000 };\n"
                      "struct S { char c; long long l; short s; };\n"
                      "_Static_assert(sizeof(enum A) == 1 && sizeof(enum B) == 2 && sizeof(enum C) == 4, \"\");\n"
                      "_Static_assert(sizeof(struct S) == N, \"\");\n");
    CHECK(run({LINUX, "-c", "-fshort-enums", "-DN=24", "e.c", "-o", "x.o"}) == 0);
    CHECK(run({LINUX, "-c", "-fshort-enums", "-fpack-struct", "-DN=11", "e.c", "-o", "x.o"}) == 0);
    CHECK(run({LINUX, "-c", "-fshort-enums", "-fpack-struct=4", "-DN=16", "e.c", "-o", "x.o"}) == 0);
    CHECK(run({LINUX, "-c", "-fpack-struct=4", "-DN=16", "e.c", "-o", "x.o"}) != 0);
}

/* a unit with a precompiled header goes to the analysis it has without one: sema from C++20, whose
   messages end in the rule */
static void precompiled_header()
{
    write_text("p.h", "int in_header();\n");
    write_text("p.cpp", "int a = in_header() + nowhere;\n");
    CHECK(run({"-std=c++20", "-x", "c++-header", "p.h", "-o", "p.pch"}) == 0);
    CHECK(run({"-std=c++20", "-Xclang", "-include-pch", "-Xclang", "p.pch", "-c", "p.cpp", "-o", "x.o"}) != 0);
    CHECK(contains("messages", "use of undeclared identifier 'nowhere' [basic.lookup.unqual]"));
    CHECK(!contains("messages", "undeclared identifier 'in_header'"));

    /* the header keeps the macros it was built with; the unit's own hold behind it.  The same for a header
       built on another one, and for C */
    write_text("p.h", "#ifdef M\nenum { in_p = M };\n#else\nenum { in_p = 0 };\n#endif\n");
    write_text("q.h", "enum { in_q = M };\n");
    write_text("p.cpp", "static_assert(in_p == 0 && M == 7);\n");
    write_text("q.cpp", "static_assert(in_p == 0 && in_q == 7 && M + N == 8);\n");
    write_text("m.h", "#define M 7\n");
    write_text("p.c", "_Static_assert(in_p == 0 && M == 7, \"\");\n");
    CHECK(run({"-std=c++20", "-x", "c++-header", "p.h", "-o", "p.pch"}) == 0);
    CHECK(run({"-std=c++20", "-DM=7", "-include-pch", "p.pch", "-c", "p.cpp", "-o", "x.o"}) == 0);
    CHECK(run({"-std=c++20", "-imacros", "m.h", "-include-pch", "p.pch", "-c", "p.cpp", "-o", "x.o"}) == 0);
    CHECK(run({"-std=c++20", "-DM=7", "-include-pch", "p.pch", "-x", "c++-header", "q.h", "-o", "q.pch"}) == 0);
    CHECK(run({"-std=c++20", "-DM=7", "-DN=1", "-include-pch", "q.pch", "-c", "q.cpp", "-o", "x.o"}) == 0);
    CHECK(run({"-x", "c-header", "p.h", "-o", "p.pch"}) == 0);
    CHECK(run({"-DM=7", "-include-pch", "p.pch", "-c", "p.c", "-o", "x.o"}) == 0);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: command-lines-test DIRECTORY\n");
        return 2;
    }
    directory = argv[1];
    port::path_make_directory(directory); /* (it may be there) */
    write_text("a.c", "int in_a(void) { return 1; }\n");
    write_text("b.c", "int in_b(void) { return 2; }\n");
    write_text("r.txt", "#[unsafe(no_mangle)]\npub fn in_r() {}\nfn main() {}\n");
    write_text("r.rs", "#[unsafe(no_mangle)]\npub fn in_r() {}\nfn main() {}\n");
    write_text("c.s", "\t.globl in_c\nin_c:\n\tnop\n");
    write_text("wrong.c", "int wrong( {\n");
    resource_directory();
    arm_headers();
    several_inputs();
    targets();
    missing_values();
    user_directory_that_is_systems();
    included_files();
    clang_front_end_options();
    unknown_options();
    objective_cxx();
    verify_mode();
    failure_on_helper();
    failure_in_walk();
    header_made_later();
    rust_sysroot();
    sysroot_headers();
    webassembly();
    precompiled_header();
    diagnostics_page();
    parts_of_messages();
    layout_options();
    unchecked_bounds();
    unimplemented_options();
    response_files();
    places();
    return check_failures != 0;
}
