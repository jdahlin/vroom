/*
 * The Rust suites (doc/PLAN-rust.md).
 *
 * rust-run: src/test/rust/run/NAME.rs is compiled by v++ at the level given by
 * -O and run on this host; NAME.expect is, in vtest's
 * format, its exit status (101 after a panic) and output.  A comment
 * `rust-run-level: N` keeps a program to one level: what rustc's debug build
 * checks is checked at -O0 only.  With --sysroot=DIR among the --vflags core's
 * own sources are compiled (src/scripts/fetch-testsuites.sh rust-src); a
 * program with `rust-run-needs: core` runs only then, and one with
 * `rust-run-needs: std` only if the crates that std uses are there as well;
 * one with `rust-run-needs: newer std` needs those of 1.101, not of 1.49, and
 * one with `rust-run-needs: newer` runs without the library or with 1.101's.
 * `rust-run-target: x86_64` keeps a program to one target's CPU.
 * `rust-run-edition: 2021` is passed as --edition, and the words of
 * `rust-run-flags: ...` as they are, and `rust-run-with: PATH` is a C file of
 * the program.
 *
 * rust-fail: src/test/rust/fail/NAME.rs is refused by -fsyntax-only with the
 * diagnostics of NAME.rs.stderr, with the words of a comment
 * `rust-fail-flags: ...`.
 *
 * rust-depfile: -MD of the run programs that have modules, and other crates,
 * in files of their own writes src/test/rust/NAME.d.  And two objects that each
 * have the same --extern crate link.
 *
 * Its case library-image starts the vrustc beside vtest: -Zlibrary-image=FILE makes
 * the file, uses it and makes it again for other options, and the program is each
 * time the one that is made without it.
 *
 * Its case library-object starts the v++ there, for -Zbuild-library and
 * -Zlibrary-object=FILE, with programs that are linked with that and run.
 *
 * rust-cargo: the commands that cargo gives a rustc, run with the vrustc beside
 * vtest on src/test/rust/cargo: the .rlib of a crate, a program that uses it, and
 * what it is told of an error; and crates that are compiled once, whose objects a
 * program is linked with, or kept as they were read.  Its case macros-once, a crate whose macros are not run
 * again for who uses it, needs the library of 1.101 (--sysroot=DIR among the
 * --vflags).
 *
 * rust-macros: src/test/rust/macros/makers.rs is a crate of procedural macros,
 * and what they make is looked at as the constants of uses.rs are evaluated.
 * It needs the library of 1.101 (--sysroot=DIR among the --vflags).
 */
#include <array>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "collect.h"
#include "collector.h"
#include "port/file.h"
#include "port/process.h"

namespace vtest_suite
{

namespace
{

void collect_rust_run(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/rust/run", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".rs", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - strlen(".rs")] = 0;
        size_t length = 0;
        char *source = file_text(path, &length);
        const char *only = directive_text(source, "rust-run-level");
        const char *needs = directive_text(source, "rust-run-needs");
        const char *edition = directive_text(source, "rust-run-edition");
        const char *target = directive_text(source, "rust-run-target");
        char *flags = directive_text(source, "rust-run-flags");
        const char *with = directive_text(source, "rust-run-with");
        const bool needs_std = needs && strstr(needs, "std");
        const bool needs_newer = needs && !strcmp(needs, "newer");
        free(source);
        const char *sysroot = nullptr;
        for (int k = 0; k < std::ssize(o.vflags); k++)
            if (!strncmp(o.vflags[k], "--sysroot=", strlen("--sysroot=")))
                sysroot = o.vflags[k] + strlen("--sysroot=");
        if (needs && !needs_newer && !sysroot) {
            collector.drop(text_format("%s: needs core's sources", stem));
            continue;
        }
        const char *crate = "vendor/hashbrown/src/lib.rs";
        if (needs && strstr(needs, "newer"))
            crate = "library/vendor/hashbrown-0.17.1/src/lib.rs";
        if ((needs_std || (needs_newer && sysroot)) &&
            access(text_format("%s/lib/rustlib/src/rust/%s", sysroot, crate),
                   R_OK)) {
            collector.drop(text_format("%s: needs std's crates", stem));
            continue;
        }
        if (target && strcmp(target, h.cpu) != 0) {
            collector.drop(text_format("%s: another target's", stem));
            continue;
        }
        if (only && !strchr(only, o.level[strlen(o.level) - 1])) {
            collector.drop(text_format("%s: another level's", stem));
            continue;
        }
        common::vector<char *> argv;
        argv.push_back(text_dup(o.level));
        for (int k = 0; k < std::ssize(o.vflags); k++)
            argv.push_back(text_dup(o.vflags[k]));
        if (edition)
            argv.push_back(text_format("--edition=%s", edition));
        char *rest = flags;
        for (char *word = nullptr; (word = strsep(&rest, " \t"));)
            if (*word)
                argv.push_back(text_dup(word));
        free(flags);
        argv.push_back(path);
        Test &test = collector.test(stem)
                         .source(path)
                         .needs_process()
                         .compile(argv)
                         .expectation(text_format("%s/%s.expect", dir, stem));
        if (with) {
            common::vector<char *> second;
            second.push_back(text_dup(o.level));
            second.push_back(text_format("%s/%s", dir, with));
            test.compile(second);
        }
    }
    collector_cases("rust-run", collector, h, o, out);
}

void collect_rust_fail(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/rust/fail", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".rs", &names);
    Collector collector;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        char *flags = directive_text(source, "rust-fail-flags");
        /* (-c: what is only refused where an object is made) */
        const char *what = "-fsyntax-only";
        if (flags && strstr(flags, "-c "))
            what = "-w";
        Test &test = collector.test(names[i]).source(path).directory(dir).probe(
            {.argv = {"v++", what},
             .format = ProbeFormat::Refusal,
             .expectation = text_format("%s.stderr", path)});
        char *rest = flags;
        for (char *word = nullptr; (word = strsep(&rest, " \t"));)
            if (*word)
                test.probe_argument(word);
        free(flags);
        free(source);
        test.probe_argument(names[i]);
    }
    collector_cases("rust-fail", collector, h, o, out);
}

/* the program of that name beside this one */
char *built_compiler(const char *name = "v++")
{
    std::array<char, 4096> program{};
    if (port::process_executable(program.data(), program.size()) <= 0)
        return text_dup(name);
    const char *slash = strrchr(program.data(), '/');
    return text_format("%.*s/%s", static_cast<int>(slash - program.data()),
                       program.data(), name);
}

/* whether it is an ELF program linked for a fixed address */
bool is_at_fixed_address(const char *program)
{
    constexpr size_t type_at = 16;
    size_t length = 0;
    const char *bytes = file_text(program, &length);
    return bytes && length > type_at &&
           !memcmp(bytes,
                   "\x7f"
                   "ELF",
                   4) &&
           bytes[type_at] == 2 /* ET_EXEC */;
}

/* the v++ that is built, or the program called that, with these words; its exit
   status, and with `output` what it writes there */
/* whether the programs that the target's compiler makes are run here: on
   Windows the target is Linux, too */
bool runs_programs([[maybe_unused]] const Host &h)
{
#ifdef _WIN32
    return false;
#else
    return !strcmp(h.os, "linux");
#endif
}

int run_compiler(const common::vector<const char *> &words, const char *output,
                 const char *name)
{
    common::vector<char *> argv;
    argv.push_back(built_compiler(name));
    for (const char *word : words)
        argv.push_back(text_dup(word));
    argv.push_back(nullptr);
    const int fd = port::file_create(output);
    const int status = port::process_run_in(argv[0], argv.data(), ".", fd);
    port::file_close(fd);
    return status;
}

int run_compiler(std::initializer_list<const char *> words, const char *output,
                 const char *name = "v++")
{
    common::vector<const char *> all;
    for (const char *word : words)
        all.push_back(word);
    return run_compiler(all, output, name);
}

/* SOURCE linked by the vrustc that is built, with BASE.image if `option` is not
   null; which file the image is then (0: there is none), and in *is_same whether
   the program is BASE.plain, that without one */
uint64_t image_compile(const char *base, const char *source, const char *option,
                       bool *is_same)
{
    const char *image = text_format("%s.image", base);
    const char *plain = text_format("%s.plain", base);
    const char *made = plain;
    common::vector<const char *> words;
    for (const char *word :
         {"--crate-type=bin", "--edition=2021", "-Zno-library", source})
        words.push_back(word);
    if (option) {
        made = text_format("%s.program", base);
        words.push_back(option);
        words.push_back(text_format("-Zlibrary-image=%s", image));
    }
    words.push_back("-o");
    words.push_back(made);
    unlink(made);
    *is_same = false;
    if (run_compiler(words, text_format("%s.output", base), "vrustc"))
        return 0;
    size_t length = 0, expected_length = 0;
    const char *program = file_text(made, &length);
    const char *expected = file_text(plain, &expected_length);
    *is_same = program && expected && length == expected_length &&
               !memcmp(program, expected, length);
    port::FileStat st{};
    if (port::path_stat(image, &st))
        return 0;
    return st.st_ino;
}

bool image_verify(const char *base, const char *source, char **detail)
{
    const bool is_fixed = is_at_fixed_address(built_compiler("vrustc"));
    unlink(text_format("%s.image", base));
    bool is_plain = false;
    image_compile(base, source, nullptr, &is_plain);
    bool is_same = false, is_same_again = false, is_same_other = false;
    /* (the program has no contracts, but the library could) */
    const uint64_t first =
        image_compile(base, source, "-Cdebug-assertions=on", &is_same);
    const uint64_t second =
        image_compile(base, source, "-Cdebug-assertions=on", &is_same_again);
    const uint64_t other =
        image_compile(base, source, "-Zcontract-checks=yes", &is_same_other);
    if (!is_plain || !is_same || !is_same_again || !is_same_other)
        *detail = text_dup("the program differs with -Zlibrary-image");
    else if (!is_fixed)
        return true; /* (a compiler that has no images) */
    else if (!first || first != second)
        *detail = text_dup("the image is not there, or was made twice");
    else if (other == first)
        *detail = text_dup("the image is used with other options");
    unlink(text_format("%s.image", base));
    return !*detail;
}

/* the library's object, and programs that are linked with it: they write what
   they do without it */
bool library_verify(const char *base, const char *tests, char **detail)
{
    const char *object = text_format("%s.library.o", base);
    const char *option = text_format("-Zlibrary-object=%s", object);
    const char *program = text_format("%s.program", base);
    const char *output = text_format("%s.output", base);
    const char *source = text_format("%s/library/large.rs", tests);
    if (run_compiler({"-Zbuild-library", "-O2", "-c", source, "-o", object},
                     output)) {
        *detail = file_text(output, nullptr);
        return false;
    }
    for (const char *name :
         {"library/large", "run/modules", "run/const-functions", "run/closures",
          "run/constants-with-references"}) {
        source = text_format("%s/%s.rs", tests, name);
        if (run_compiler({"-O2", option, source, "-o", program}, output)) {
            *detail = text_format("%s: %s", name, file_text(output, nullptr));
            return false;
        }
        const std::array<char *, 2> argv = {text_dup(program), nullptr};
        const int fd = port::file_create(output);
        const int status = port::process_run_in(program, argv.data(), ".", fd);
        port::file_close(fd);
        const char *written = file_text(output, nullptr);
        const char *expected =
            file_text(text_format("%s/%s.expect", tests, name), nullptr);
        if (status || !written || !expected ||
            strcmp(written, strchr(expected, '\n') + 1) != 0) {
            *detail = text_format("%s: exit status %d, it writes %s", name,
                                  status, written);
            return false;
        }
    }
    /* (this library has the program's checks) */
    if (!run_compiler({"-O0", option, source, "-o", program}, output) ||
        !strstr(file_text(output, nullptr), "-Zbuild-library makes it")) {
        *detail = text_dup("an object of other options is not refused");
        return false;
    }
    return true;
}

void collect_rust_depfile(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/rust", h.source_root);
    Collector collector;
    collector.test("modules.rs")
        .source(text_format("%s/run/modules.rs", dir))
        .probe({.argv = {"v++", "-c", "modules.rs", "-o", "x.o", "-MD", "-MF",
                         "x.d"},
                .format = ProbeFormat::OutputFile,
                .output_file = "x.d",
                .expectation = text_format("%s/modules.d", dir),
                .copy_directory = text_format("%s/run", dir)});
    collector.test("several-crates.rs")
        .source(text_format("%s/run/several-crates.rs", dir))
        .probe({.argv = {"v++", "-c", "several-crates.rs", "-o", "x.o",
                         "--edition=2021", "--extern", "text=crates/text.rs",
                         "--extern-edition", "text=2015", "--extern",
                         "shapes=crates/shapes/lib.rs", "-MD", "-MF", "x.d"},
                .format = ProbeFormat::OutputFile,
                .output_file = "x.d",
                .expectation = text_format("%s/several-crates.d", dir),
                .copy_directory = text_format("%s/run", dir)});
    /* (vlink refuses two definitions of a global symbol) */
    Test &two = collector.test("two-objects")
                    .source(text_format("%s/run/crates/two-objects.rs", dir))
                    .directory(text_format("%s/run/crates", dir));
    char *target = text_format("--target=%s", h.triple);
    two.probe({.argv = {"v++", target, "-c", "two-objects.rs", "-o", "@OBJECT@",
                        "--extern", "counted=counted.rs"},
               .expectation = "",
               .checks = check_silent});
    two.probe({.argv = {"v++", target, "-c", "second-object.rs", "-o",
                        "@ALT_OBJECT@", "--extern", "counted=counted.rs"},
               .expectation = "",
               .checks = check_silent});
    /* (a Mach-O link makes an executable) */
    const char *kind = "-r";
    if (!strcmp(h.os, "darwin"))
        kind = "-lSystem";
    two.probe({.argv = {"vlink", "@OBJECT@", "@ALT_OBJECT@", kind, "-o",
                        "@THIRD_OBJECT@"},
               .expectation = "",
               .checks = check_silent,
               .link = true});
#ifdef _WIN32
    /* (the linker's own default is PE) */
    two.probe_argument("-melf_x86_64");
    /* (port::process_start_connected) */
    collector.drop("no-macros, broken-list: a program of macros is not started "
                   "on Windows");
#else
    /* what --extern names is no program of macros: one that says what it is
       told, and one whose list is broken */
    collector.test("no-macros")
        .source(text_format("%s/macros/uses-none.rs", dir))
        .directory(text_format("%s/macros", dir))
        .probe({.argv = {"v++", "-fsyntax-only", "uses-none.rs", "--extern",
                         "m=/bin/cat"},
                .format = ProbeFormat::Refusal,
                .expectation = text_format("%s/macros/no-macros.stderr", dir)});
    Test &broken = collector.test("broken-list")
                       .source(text_format("%s/macros/uses-none.rs", dir))
                       .directory(text_format("%s/macros", dir));
    broken.probe({.argv = {"v++", "broken-list.c", "-o", "@OBJECT@"},
                  .expectation = "",
                  .checks = check_silent,
                  .link = true});
    broken.probe(
        {.argv = {"v++", "-fsyntax-only", "uses-none.rs", "--extern",
                  "m=@OBJECT@"},
         .format = ProbeFormat::Refusal,
         .expectation = text_format("%s/macros/broken-list.stderr", dir)});
#endif
    /* (the object is read as ELF) */
    if (runs_programs(h)) {
        const char *modules = text_format("%s/run/modules.rs", dir);
        collector.test("library-image")
            .source(modules)
            .probe({.argv = {"v++", "-c", modules, "-o", "@OBJECT@"},
                    .expectation = "",
                    .render_argument = modules,
                    .checks = check_silent,
                    .verify = image_verify});
        const char *large = text_format("%s/library/large.rs", dir);
        collector.test("library-object")
            .source(large)
            .probe({.argv = {"v++", "-c", large, "-o", "@OBJECT@"},
                    .expectation = "",
                    .render_argument = dir,
                    .checks = check_silent,
                    .verify = library_verify});
    }
    collector_cases("rust-depfile", collector, h, o, out);
    free(dir);
}

/* whether the file has the text; if not, *detail says so */
bool has_text(const char *path, const char *wanted, char **detail)
{
    const char *text = file_text(path, nullptr);
    if (text && strstr(text, wanted))
        return true;
    *detail = text_format("%s is without %s: %s", path, wanted, text);
    return false;
}

/* cargo's build of a crate, of a program with it, and of one that is wrong */
bool cargo_verify(const char *base, const char *tests, char **detail)
{
    const char *slash = strrchr(base, '/');
    const char *directory =
        text_format("%.*s", static_cast<int>(slash - base), base);
    const char *output = text_format("%s.output", base);
    const char *used = text_format("used=%s/libused-1a.rmeta", directory);
    const char *json = "--error-format=json";
    const char *look = "--json=diagnostic-rendered-ansi,artifacts";
    const char *library = "-Zno-library";
    if (run_compiler({"--crate-name", "used", "--edition=2021",
                      text_format("%s/used.rs", tests), json, look,
                      "--crate-type", "lib", "--emit=dep-info,metadata,link",
                      "-C", "extra-filename=-1a", "--cfg", R"(feature="large")",
                      "--out-dir", directory, library},
                     output, "vrustc")) {
        *detail = file_text(output, nullptr);
        return false;
    }
    if (!has_text(output, R"("emit":"metadata")", detail) ||
        !has_text(output, R"("emit":"link")", detail) ||
        !has_text(text_format("%s/used-1a.d", directory), "/inner.rs", detail))
        return false;
    const char *program = text_format("%s/app-2b", directory);
    if (run_compiler({"--crate-name", "app", "--edition=2021",
                      text_format("%s/app.rs", tests), json, look,
                      "--crate-type", "bin", "--emit=dep-info,link", "-C",
                      "extra-filename=-2b", "--extern", used, "--out-dir",
                      directory, library},
                     output, "vrustc")) {
        *detail = file_text(output, nullptr);
        return false;
    }
    const std::array<char *, 2> argv = {text_dup(program), nullptr};
    const int fd = port::file_create(output);
    const int status = port::process_run_in(program, argv.data(), ".", fd);
    port::file_close(fd);
    if (status || !has_text(output, "large 42\n", detail))
        return false;
    if (!run_compiler({"--crate-name", "wrong", "--edition=2021",
                       text_format("%s/wrong.rs", tests), json, look,
                       "--crate-type", "lib", "--emit=metadata", "--out-dir",
                       directory, library},
                      output, "vrustc")) {
        *detail = text_dup("a crate with an error is not refused");
        return false;
    }
    return has_text(output, R"("level":"error")", detail) &&
           has_text(output, R"("code":"E0425")", detail) &&
           has_text(output, R"("line_start":4)", detail);
}

/* one crate of linked_verify's or once_verify's; library: the option that says
   which it has.  false: *detail has why */
bool crate_compile(const char *library, const char *directory,
                   const char *tests, const char *name, const char *type,
                   const char *emits, std::initializer_list<const char *> uses,
                   char **detail)
{
    const char *output = text_format("%s/linked.output", directory);
    const char *object =
        text_format("-Zlibrary-object=%s/library.o", directory);
    common::vector<const char *> words;
    for (const char *word :
         {"--crate-name", name, "--edition=2021", "--crate-type", type,
          "--out-dir", directory, library, object, emits,
          static_cast<const char *>(text_format("%s/%s.rs", tests, name))})
        words.push_back(word);
    for (const char *use : uses) {
        words.push_back("--extern");
        words.push_back(use);
    }
    if (!run_compiler(words, output, "vrustc"))
        return true;
    *detail = file_text(output, nullptr);
    return false;
}

/* the program ends without an error and has written the text */
bool program_says(const char *directory, const char *name, const char *text,
                  char **detail)
{
    const char *program = text_format("%s/%s", directory, name);
    /* (the program's own: the suite's other cases run theirs at the same time) */
    const char *output = text_format("%s/%s.printed", directory, name);
    const std::array<char *, 2> argv = {text_dup(program), nullptr};
    const int fd = port::file_create(output);
    const int status = port::process_run_in(program, argv.data(), ".", fd);
    port::file_close(fd);
    return has_text(output, text, detail) && !status;
}

/* a crate's object is used by another crate and by the program with both */
bool linked_verify(const char *base, const char *tests, char **detail)
{
    const char *slash = strrchr(base, '/');
    const char *directory =
        text_format("%.*s", static_cast<int>(slash - base), base);
    const char *output = text_format("%s/linked.output", directory);
    const char *both = "--emit=metadata,link";
    if (run_compiler({"-Zno-library", "-Zbuild-library",
                      text_format("%s/used.rs", tests), "-o",
                      text_format("%s/library.o", directory)},
                     output, "vrustc")) {
        *detail = file_text(output, nullptr);
        return false;
    }
    /* (cargo names the .rmeta to libraries and the .rlib to programs) */
    if (!crate_compile("-Zno-library", directory, tests, "shared", "lib", both,
                       {}, detail) ||
        !crate_compile("-Zno-library", directory, tests, "between", "lib", both,
                       {text_format("shared=%s/libshared.rmeta", directory)},
                       detail) ||
        !crate_compile("-Zno-library", directory, tests, "linked", "bin",
                       "--emit=link",
                       {text_format("shared=%s/libshared.rlib", directory),
                        text_format("between=%s/libbetween.rlib", directory)},
                       detail))
        return false;
    /* (it has a mark only when shared's object was used) */
    constexpr std::string_view mark = "__rust_crate_between_";
    size_t size = 0;
    const char *archive =
        file_text(text_format("%s/libbetween.rlib", directory), &size);
    if (!archive || !std::string_view(archive, size).contains(mark)) {
        *detail = text_dup("the crate between has no object that is used");
        return false;
    }
    return program_says(
        directory, "linked",
        "1 12 7 20\n1 102 13\n1 1 2 2\n1 2 3 1\n1 2 14 20 5\nthing\n", detail);
}

/* the crate `used` in the directory, whose text says so, and app.rs with it:
   which file then has the crates as they were read, and 0 after an error */
uint64_t kept_compile(const char *directory, const char *tests,
                      const char *says, char **detail)
{
    const char *output = text_format("%s/kept.output", directory);
    const char *source = text_format("%s/used.rs", directory);
    if (says) {
        const char *text = text_format("pub const SIZE: &str = \"%s\";\n"
                                       "pub fn answer() -> u32 { 42 }\n",
                                       says);
        const int fd = port::file_create(source);
        const bool is_written = port::file_write_all(fd, text, strlen(text));
        port::file_close(fd);
        if (!is_written || run_compiler({"-Zno-library", "--crate-type=lib",
                                         "--emit=metadata,link", "--out-dir",
                                         directory, source},
                                        output, "vrustc")) {
            *detail = file_text(output, nullptr);
            return 0;
        }
    }
    if (run_compiler({"-Zno-library", "--edition=2021", "--extern",
                      text_format("used=%s/libused.rlib", directory),
                      text_format("-Cincremental=%s/kept", directory),
                      text_format("%s/app.rs", tests), "-o",
                      text_format("%s/app", directory)},
                     output, "vrustc")) {
        *detail = file_text(output, nullptr);
        return 0;
    }
    port::FileStat st{};
    if (port::path_stat(text_format("%s/kept/app.crates", directory), &st)) {
        *detail = text_dup("the crates are not kept");
        return 0;
    }
    return st.st_ino;
}

/* -Cincremental=DIR: a crate is read again when it has changed, not before */
bool kept_verify(const char *base, const char *tests, char **detail)
{
    if (!is_at_fixed_address(built_compiler("vrustc")))
        return true; /* (a compiler that has no images) */
    const char *slash = strrchr(base, '/');
    const char *directory =
        text_format("%.*s", static_cast<int>(slash - base), base);
    const uint64_t first = kept_compile(directory, tests, "one", detail);
    if (!first || !program_says(directory, "app", "one 42\n", detail))
        return false;
    const uint64_t second = kept_compile(directory, tests, nullptr, detail);
    if (!second || !program_says(directory, "app", "one 42\n", detail))
        return false;
    if (first != second)
        *detail = text_dup("the crates are read again without a change");
    const uint64_t third = kept_compile(directory, tests, "two", detail);
    if (!third || !program_says(directory, "app", "two 42\n", detail))
        return false;
    return !*detail;
}

/* --sysroot=DIR of the --vflags, for once_verify */
const char *library_given;

/* a crate's macros are run once: who uses it has what they gave then */
bool once_verify(const char *base, const char *tests, char **detail)
{
    const char *slash = strrchr(base, '/');
    const char *directory =
        text_format("%.*s", static_cast<int>(slash - base), base);
    const char *output = text_format("%s/once.output", directory);
    if (run_compiler({library_given, "-Zbuild-library",
                      text_format("%s/used.rs", tests), "-o",
                      text_format("%s/library.o", directory)},
                     output, "vrustc")) {
        *detail = file_text(output, nullptr);
        return false;
    }
    const char *once = text_format("once=%s/libonce.so", directory);
    return crate_compile(library_given, directory, tests, "once", "proc-macro",
                         "--emit=link", {}, detail) &&
           crate_compile(library_given, directory, tests, "asks", "lib",
                         "--emit=metadata,link", {once}, detail) &&
           crate_compile(
               library_given, directory, tests, "told", "bin", "--emit=link",
               {text_format("asks=%s/libasks.rlib", directory)}, detail) &&
           program_says(directory, "told", "true\n", detail);
}

void collect_rust_cargo(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/rust/cargo", h.source_root);
    const char *used = text_format("%s/used.rs", dir);
    Collector collector;
    if (runs_programs(h)) {
        collector.test("crate-and-program")
            .source(used)
            .probe({.argv = {"v++", "-fsyntax-only", "--crate-type=lib", used},
                    .expectation = "",
                    .render_argument = dir,
                    .checks = check_silent,
                    .verify = cargo_verify});
        const char *shared = text_format("%s/shared.rs", dir);
        collector.test("linked-crates")
            .source(shared)
            .probe(
                {.argv = {"v++", "-fsyntax-only", "--crate-type=lib", shared},
                 .expectation = "",
                 .render_argument = dir,
                 .checks = check_silent,
                 .verify = linked_verify});
        const char *app = text_format("%s/app.rs", dir);
        collector.test("kept-crates")
            .source(app)
            .probe({.argv = {"v++", "-fsyntax-only", "--crate-type=lib", used},
                    .expectation = "",
                    .render_argument = dir,
                    .checks = check_silent,
                    .verify = kept_verify});
        const char *asks = text_format("%s/asks.rs", dir);
        library_given = nullptr;
        for (const char *flag : o.vflags)
            if (!strncmp(flag, "--sysroot=", strlen("--sysroot=")))
                library_given = flag;
        if (library_given)
            collector.test("macros-once")
                .source(asks)
                .probe({.argv = {"v++", "-fsyntax-only", "--crate-type=lib",
                                 shared},
                        .expectation = "",
                        .render_argument = dir,
                        .checks = check_silent,
                        .verify = once_verify});
        else
            collector.drop(text_dup("macros-once: needs --sysroot=DIR of Rust "
                                    "1.101 among the --vflags"));
    } else
        collector.drop(text_dup("crate-and-program: links for Linux"));
    collector_cases("rust-cargo", collector, h, o, out);
    free(dir);
}

void collect_rust_macros(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/rust/macros", h.source_root);
    Collector collector;
    const char *sysroot = nullptr;
    for (char *flag : o.vflags)
        if (!strncmp(flag, "--sysroot=", strlen("--sysroot=")))
            sysroot = flag;
    if (!sysroot || access(text_format("%s/lib/rustlib/src/rust/library/vendor/"
                                       "hashbrown-0.17.1/src/lib.rs",
                                       sysroot + strlen("--sysroot=")),
                           R_OK)) {
        collector.drop(text_dup("makers: needs the library of 1.101"));
    } else {
        Test &test = collector.test("makers")
                         .source(text_format("%s/uses.rs", dir))
                         .directory(dir);
        test.probe(
            {.argv = {"v++", o.level, sysroot, "--edition=2018",
                      "--crate-type=proc-macro", "makers.rs", "-o", "@OBJECT@"},
             .expectation = "",
             .checks = check_silent,
             .link = true});
        test.probe(
            {.argv = {"v++", o.level, sysroot, "--edition=2024", "-c",
                      "uses.rs", "-o", "@ALT_OBJECT@", "--extern",
                      "makers=@OBJECT@", "--extern-edition", "makers=2018"},
             .expectation = "",
             .checks = check_silent});
    }
    collector_cases("rust-macros", collector, h, o, out);
}

Suite run_suite = {.name = "rust-run",
                   .covers = "src/frontend/rust src/test/rust/run",
                   .about = "Rust programs, built and run (src/test/rust/run)",
                   .collect = collect_rust_run,
                   .native_c = true};
SuiteRegistration run_registration(&run_suite);

Suite fail_suite = {.name = "rust-fail",
                    .covers = "src/frontend/rust src/test/rust/fail",
                    .about = "what the Rust front end refuses "
                             "(src/test/rust/fail)",
                    .collect = collect_rust_fail,
                    .snapshot = true};
SuiteRegistration fail_registration(&fail_suite);

Suite depfile_suite = {.name = "rust-depfile",
                       .covers = "src/frontend/rust src/test/rust",
                       .about = "the files of a Rust crate's modules in -MD "
                                "(src/test/rust/*.d)",
                       .collect = collect_rust_depfile,
                       .snapshot = true};
SuiteRegistration depfile_registration(&depfile_suite);

Suite cargo_suite = {.name = "rust-cargo",
                     .covers = "src/bin/vrustc src/command src/test/rust/cargo",
                     .about = "crates compiled as cargo has them compiled, by "
                              "vrustc (src/test/rust/cargo)",
                     .collect = collect_rust_cargo,
                     .snapshot = true};
SuiteRegistration cargo_registration(&cargo_suite);

Suite macros_suite = {.name = "rust-macros",
                      .covers = "src/frontend/rust src/test/rust/macros",
                      .about = "procedural macros of Rust, made and used "
                               "(src/test/rust/macros)",
                      .collect = collect_rust_macros,
                      .snapshot = true};
SuiteRegistration macros_registration(&macros_suite);

} // namespace

} // namespace vtest_suite
