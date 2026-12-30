/*
 * The own-toolchain suite: a system without GCC and without clang (doc/PLAN-own-toolchain.md, OT0).
 *
 * Each program of src/test/own-toolchain is compiled, linked and run with libc, libc++ and what is vroom's
 * alone.  Every directory and file it may use is named here, so nothing is found by a search:
 *
 *   headers   libc++'s, vroom's own (src/headers), then libc's
 *   link      libc's start files, the program, libc++.a and libc++abi.a (C++), libvcc.a, libc
 *
 * Three checks hold the system to that: the depfile names no header from elsewhere, the image needs no
 * library but libc's, and the program ends with status 0.
 *
 * What is missing is said in the program that asks for it: `xfail kind=NAME bug=#ISSUE`.  Such a case has to fail
 * with NAME (a header, a symbol) in the messages; another failure, or none, is an error.
 *
 * `units LIB.c` makes that file a shared object, whose path is the program's argument.  `flags -static` links
 * without shared objects.
 */
#include "check.h"
#include "collector.h"
#include "ld/ld.h"
#include "port/process.h"
#include "port/tree.h"
#include <array>
#include <elf.h>
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Program {
    char *name = nullptr;
    bool cxx = false, static_link = false;
    bool header = false; /* no program: the header `name`, compiled alone */
    common::vector<char *> flags; /* the compiler's */
    common::vector<char *> units;
    const char *missing = nullptr; /* what is not there yet, by name */
    const char *item = nullptr;    /* ... and its issue */
};

struct System {
    char *programs = nullptr; /* src/test/own-toolchain */
    char *scratch = nullptr;
    char *runtime = nullptr;        /* libvcc.a */
    char *libcxx = nullptr;         /* libc++.a's directory */
    char *cxx_headers = nullptr;    /* libc++'s */
    common::vector<char *> headers; /* vroom's own, then libc's */
    common::vector<Program> cases;
};

Host suite_host;
Options suite_options;
System sys;

using Words = common::vector<char *>;

void words_add(Words &words, std::initializer_list<const char *> more)
{
    for (const char *word : more)
        words.push_back(text_dup(word));
}

/* a path a compile may read: below one of the directories, and not of a compiler or an unwinder (libunwind's
   <unwind.h>) installed in them */
bool header_allowed(const char *path)
{
    for (const char *compiler : {"/gcc/", "/lib/clang/", "/include/c++/1"})
        if (strstr(path, compiler))
            return false;
    if (path[0] != '/' || !strncmp(path, sys.programs, strlen(sys.programs)) ||
        !strncmp(path, sys.scratch, strlen(sys.scratch)) ||
        !strncmp(path, sys.cxx_headers, strlen(sys.cxx_headers)))
        return true;
    if (!strncmp(path, suite_host.headers, strlen(suite_host.headers)))
        return true;
    const bool libc =
        !strncmp(path, suite_host.system_include,
                 strlen(suite_host.system_include)) ||
        (suite_host.qemu && !strncmp(path, suite_host.arch_include,
                                     strlen(suite_host.arch_include)));
    return libc && !strstr(path, "/unwind.h") && !strstr(path, "/libunwind");
}

/* the first header of a depfile that is not the system's, or null */
char *foreign_header(const char *depfile)
{
    size_t length = 0;
    char *text = file_text(depfile, &length);
    if (!text)
        return text_dup("(no depfile)");
    char *rest = strchr(text, ':');
    if (!rest)
        return text_dup("(a depfile without a rule)");
    rest++;
    for (char *word = nullptr; (word = strsep(&rest, " \n"));)
        if (*word && strcmp(word, "\\") != 0 && !header_allowed(word))
            return word;
    return nullptr;
}

/* the first library an image needs that is not libc's, or null */
char *foreign_library(const char *image)
{
    size_t length = 0;
    char *file = file_text(image, &length);
    if (!file || length < sizeof(Elf64_Ehdr))
        return text_dup("(no image)");
    const auto header = load_at<Elf64_Ehdr>(file, 0);
    for (size_t i = 0; i < header.e_shnum; i++) {
        const auto section =
            load_at<Elf64_Shdr>(file, header.e_shoff + i * sizeof(Elf64_Shdr));
        if (section.sh_type != SHT_DYNAMIC)
            continue;
        const auto strings = load_at<Elf64_Shdr>(
            file, header.e_shoff + section.sh_link * sizeof(Elf64_Shdr));
        for (size_t at = 0; at < section.sh_size; at += sizeof(Elf64_Dyn)) {
            const auto entry = load_at<Elf64_Dyn>(file, section.sh_offset + at);
            if (entry.d_tag != DT_NEEDED)
                continue;
            char *name = file + strings.sh_offset + entry.d_un.d_val;
            if (strcmp(name, "libc.so.6") != 0 &&
                strcmp(name, "libm.so.6") != 0 && strncmp(name, "ld-linux", 8))
                return name;
        }
    }
    return nullptr;
}

/* one source to an object; null, or why not */
char *source_compile(const Program &program, const char *source,
                     const char *standard, const char *object, bool shared)
{
    const char *depfile = text_format("%s.d", object);
    Words words;
    const bool cxx = strstr(source, ".cpp") != nullptr;
    if (cxx)
        words_add(words, {"-x", "c++"});
    words_add(words, {standard});
    words_add(words, {suite_options.level, "-nostdinc",
                      text_format("--target=%s", suite_host.triple)});
    if (cxx)
        words_add(words, {"-isystem", sys.cxx_headers});
    for (const char *directory : sys.headers)
        words_add(words, {"-isystem", directory});
    const char *model = "-fPIE";
    if (shared)
        model = "-fPIC";
    else if (program.static_link)
        model = "-fno-PIE";
    words_add(words, {model, "-MD", "-MF", depfile});
    for (const char *flag : program.flags)
        words_add(words, {flag});
    words_add(words, {"-c", source, "-o", object});
    char *messages = nullptr;
    if (compile_capture(sys.programs, words.data(),
                        static_cast<int>(words.size()), &messages))
        return text_format("compile: %s", messages);
    if (const char *header = foreign_header(depfile))
        return text_format("a header from outside the system: %s", header);
    return nullptr;
}

/* objects to a program or a shared object; null, or why not */
char *objects_link(const Program &program, const Words &objects, bool shared,
                   const char *image)
{
    Words words;
    words_add(words, {"vlink", "--eh-frame-hdr", "-o", image});
    if (shared)
        words_add(words, {"-shared", suite_host.crti});
    else if (program.static_link)
        words_add(words, {"-static", suite_host.crt1, suite_host.crti});
    else
        words_add(words, {"-pie", "-dynamic-linker", suite_host.dynamic_linker,
                          suite_host.scrt1, suite_host.crti});
    for (const char *object : objects)
        words_add(words, {object});
    words_add(words, {"--start-group"});
    if (program.cxx)
        words_add(words, {text_format("%s/libc++.a", sys.libcxx),
                          text_format("%s/libc++abi.a", sys.libcxx)});
    words_add(words, {sys.runtime});
    if (program.static_link)
        words_add(words, {suite_host.libc_a,
                          text_format(
                              "%.*s/libm.a",
                              static_cast<int>(strrchr(suite_host.libc_a, '/') -
                                               suite_host.libc_a),
                              suite_host.libc_a)});
    else
        words_add(words, {suite_host.libm, suite_host.libc,
                          suite_host.libc_nonshared, suite_host.loader_file});
    words_add(words, {"--end-group", suite_host.crtn});
    const int count = static_cast<int>(words.size());
    words.push_back(nullptr);

    char *log = text_format("%s.log", image);
    FILE *messages = fopen(log, "w");
    if (!messages)
        return text_dup("cannot write the link's messages");
    const int status =
        ld::ld_main(count, words.data(), port::CURRENT_DIR, messages);
    fclose(messages);
    if (status)
        return text_format("link: %s", file_text(log, nullptr));
    if (const char *library = foreign_library(image);
        library && !program.static_link)
        return text_format("needs a library from outside the system: %s",
                           library);
    return nullptr;
}

/* the standard a program's source is compiled for, by its name */
const char *standard_of(const char *source)
{
    if (strstr(source, ".cpp"))
        return "-std=c++20";
    return "-std=gnu17";
}

/* a header compiles alone, and included twice, in an old edition and the
   newest: each gives and hides names by it */
char *header_judge(const Program &program)
{
    char *file = text_dup(program.name);
    for (char *c = file; *c; c++)
        if (*c == '/')
            *c = '-';
    const char *suffix = "c";
    std::array<const char *, 2> standards = {"-std=c89", "-std=gnu23"};
    if (program.cxx) {
        suffix = "cpp";
        standards = {"-std=c++11", "-std=c++26"};
    }
    const char *source =
        text_format("%s/header-%s.%s", sys.scratch, file, suffix);
    const char *text =
        text_format("#include <%s>\n#include <%s>\nint declared;\n",
                    program.name, program.name);
    const int fd = port::file_create(source);
    const bool written = port::file_write_all(fd, text, strlen(text));
    port::file_close(fd);
    if (!written)
        return text_format("cannot write %s", source);
    for (const char *standard : standards)
        if (char *why = source_compile(program, source, standard,
                                       text_format("%s.o", source), false))
            return text_format("%s: %s", standard, why);
    return nullptr;
}

/* null, or what went wrong */
char *program_judge(const Program &program)
{
    char *base = text_format("%s/%s", sys.scratch, program.name);
    char *image = text_format("%s.exe", base);
    char *library = nullptr;
    for (const char *unit : program.units) {
        Words objects;
        objects.push_back(text_format("%s.%s.o", base, unit));
        library = text_format("%s.so", base);
        if (char *why = source_compile(program,
                                       text_format("%s/%s", sys.programs, unit),
                                       standard_of(unit), objects[0], true))
            return why;
        if (char *why = objects_link(program, objects, true, library))
            return why;
    }
    Words objects;
    objects.push_back(text_format("%s.o", base));
    if (char *why = source_compile(
            program, text_format("%s/%s", sys.programs, program.name),
            standard_of(program.name), objects[0], false))
        return why;
    if (char *why = objects_link(program, objects, false, image))
        return why;

    char *log = text_format("%s.log", base);
    const int fd = port::file_create(log);
    /* (an arm64 image on another CPU, VTEST_QEMU: qemu's user mode and that system's libc) */
    Words words;
    if (suite_host.qemu)
        words_add(words,
                  {suite_host.qemu, "-cpu", "max", "-L", suite_host.sysroot});
    words_add(words, {image});
    words.push_back(library);
    words.push_back(nullptr);
    port::ChildProcess child;
    port::ChildExit end;
    const bool started = port::process_start(words[0], words.data(), &child,
                                             sys.scratch, -1, fd, fd);
    port::file_close(fd);
    if (!started)
        return text_dup("run: it did not start");
    if (!port::process_wait(&child, suite_options.timeout_milliseconds, &end)) {
        port::process_kill(&child);
        port::process_wait(&child, -1, &end);
        return text_dup("run: it did not end");
    }
    if (end.signal || end.code)
        return text_format("run: status %d, signal %d: %s", end.code,
                           end.signal, file_text(log, nullptr));
    return nullptr;
}

char *judge(void *, const Instance &instance)
{
    const Program &program = sys.cases[instance.index];
    if (program.header)
        return header_judge(program);
    char *why = program_judge(program);
    if (!program.missing)
        return why;
    if (!why)
        return text_format("passes: %s is there, remove the xfail (%s)",
                           program.missing, program.item);
    if (!strstr(why, program.missing))
        return text_format("expected to miss %s, but: %s", program.missing,
                           why);
    return nullptr;
}

/* a program's directives; null, or why it is not one.  *unmet: why this host does not run it */
char *program_read(const char *name, Program *program, char **unmet)
{
    char *path = text_format("%s/%s", sys.programs, name);
    const char *source = file_text(path, nullptr);
    DirectiveSpec spec;
    char *error = nullptr;
    if (!source || !directives_parse(source, path, &spec, &error))
        return error;
    *unmet = directive_unmet(spec, suite_host, suite_options);
    program->name = text_dup(name);
    program->cxx = strstr(name, ".cpp") != nullptr;
    for (char *flag : spec.flags) {
        if (!strcmp(flag, "-static"))
            program->static_link = true;
        else
            program->flags.push_back(flag);
    }
    for (char *unit : spec.units)
        program->units.push_back(unit);
    if (const DirectiveXfail *known =
            directive_xfail(spec, suite_host, suite_options)) {
        if (!known->kind || !known->bug)
            return text_format("%s: xfail needs kind=NAME, what is missing, "
                               "and bug=#ISSUE",
                               path);
        program->missing = known->kind;
        program->item = known->bug;
    }
    return nullptr;
}

/* a case of each header a list names, one a line; false: no list */
bool headers_add(const char *list, bool cxx, Collector &collector)
{
    char *rest = file_text(text_format("%s/%s", sys.programs, list), nullptr);
    if (!rest)
        return false;
    const char *language = "c";
    if (cxx)
        language = "c++";
    for (char *name = nullptr; (name = strsep(&rest, "\n"));) {
        if (!*name || *name == '#')
            continue;
        Program header;
        header.name = name;
        header.cxx = cxx;
        header.header = true;
        collector.test(text_format("%s <%s>", language, name));
        sys.cases.push_back(static_cast<Program &&>(header));
    }
    return true;
}

/* finds the system's parts; null when all are there */
const char *system_find()
{
    const Host &h = suite_host;
    if (!h.crt1 || !h.scrt1 || !h.crti || !h.crtn || !h.libc || !h.libm ||
        !h.libc_a || !h.libc_nonshared)
        return "needs libc's development files";
    const char *root = "";
    if (h.qemu)
        root = h.sysroot;
    for (int version = 40; version >= 18 && !sys.libcxx; version--) {
        char *directory = text_format("%s/usr/lib/llvm-%d/lib", root, version);
        if (file_exists(text_format("%s/libc++.a", directory)) &&
            file_exists(text_format("%s/libc++abi.a", directory))) {
            sys.libcxx = directory;
            sys.cxx_headers =
                text_format("%s/usr/lib/llvm-%d/include/c++/v1", root, version);
        }
    }
    if (!sys.libcxx)
        return "needs libc++.a and libc++abi.a";
    sys.headers.push_back(text_format("%s/freestanding", h.headers));
    if (!strcmp(h.cpu, "x86_64"))
        sys.headers.push_back(text_format("%s/x86", h.headers));
    sys.headers.push_back(text_dup(h.headers));
    if (h.qemu)
        sys.headers.push_back(text_dup(h.arch_include));
    else
        sys.headers.push_back(text_format("/usr/include/%s", h.triple));
    sys.headers.push_back(text_dup(h.system_include));
    return nullptr;
}

int run_own_toolchain(const Host &h, const Options &o)
{
    suite_host = h;
    suite_options = o;
    sys.programs = text_format("%s/src/test/own-toolchain", h.source_root);
    const char *out = o.out_directory;
    if (!out)
        out = text_format("%s/build", h.source_root);
    sys.scratch = text_format("%s/own-toolchain", out);
    Collector collector;
    const char *self = own_executable();
    const char *runtime = "libvcc.a";
    if (h.qemu)
        runtime = "libvcc-aarch64.a";
    sys.runtime = text_format(
        "%.*s/%s", static_cast<int>(strrchr(self, '/') - self), self, runtime);
    if (strcmp(h.os, "linux") != 0 || !file_exists(sys.runtime)) {
        collector.drop("own-toolchain: no libvcc.a for this system yet");
        return collector_run("own-toolchain", collector, judge, nullptr, o,
                             true);
    }
    if (const char *why = system_find()) {
        fprintf(stderr, "own-toolchain: %s\n", why);
        return 2;
    }
    if (!port::tree_make(sys.scratch)) {
        fprintf(stderr, "own-toolchain: cannot make %s\n", sys.scratch);
        return 2;
    }
    const std::array<const char *, 2> suffixes = {".c", ".cpp"};
    common::vector<char *> files;
    files_below(sys.programs, suffixes.data(), suffixes.size(), &files);
    for (const char *file : files) {
        if (strstr(file, "-library.")) /* (a unit of another) */
            continue;
        Program program;
        char *unmet = nullptr;
        if (const char *error = program_read(file, &program, &unmet)) {
            fprintf(stderr, "own-toolchain: %s\n", error);
            return 2;
        }
        if (unmet) {
            collector.drop(text_format("%s: %s", file, unmet));
            continue;
        }
        collector.test(program.name);
        sys.cases.push_back(static_cast<Program &&>(program));
    }
    if (!headers_add("headers-c.txt", false, collector) ||
        !headers_add("headers-cxx.txt", true, collector)) {
        fprintf(stderr, "own-toolchain: no list of headers\n");
        return 2;
    }
    const int status =
        collector_run("own-toolchain", collector, judge, nullptr, o, true);
    if (!o.list)
        for (const Program &program : sys.cases)
            if (program.missing)
                printf("not ours yet: %s (%s, %s)\n", program.missing,
                       program.name, program.item);
    return status;
}

Suite own_toolchain_suite = {
    .name = "own-toolchain",
    .covers = "src/test/own-toolchain src/runtime src/headers",
    .about = "programs built and run with libc, libc++ and vroom's own parts "
             "alone (src/test/own-toolchain)",
    .run = run_own_toolchain};
SuiteRegistration own_toolchain_registration(&own_toolchain_suite);

} // namespace

} // namespace vtest_suite
