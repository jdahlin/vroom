/*
 * link-wasm.cpp: `v++ x.c -o x.wasm` for wasm32 and wasm64: compile each source with driver::job_run to a temporary
 * object next to the output, then link with vlink on the line clang's WebAssembly toolchain gives wasm-ld
 * (`clang -###`):
 *
 *   vlink -m wasm32|wasm64 [--strip-all] -LS/lib[/wasm32-emscripten] [crt1.o|crt1-reactor.o --entry _initialize]
 *         [-shared] INPUTS, -l, -Wl, and -Xlinker in command-line order [--shared-memory]
 *         [-lc++ -lc++abi] [-lpthread] -lc [libclang_rt.builtins.a] -o OUT
 *
 * The compiler's run-time library is taken from a -resource-dir, where clang has it; without one it is not named, and
 * a helper it would give is an undefined symbol.  emcc has a link line of its own and runs the linker itself.
 */
#include "driver-internal.h"

#include <array>
#include <limits.h>
#include <string_view>

#include "common/block-arena.h"
#include "common/vector.h"
#include "port/response-files.h"
#include "port/fd.h"
#include "port/file.h"
#include "port/path.h"
#include "port/resources.h"

namespace driver
{
namespace
{

bool wasm_triple(const char *triple)
{
    return !strncmp(triple, "wasm32", 6) || !strncmp(triple, "wasm64", 6);
}

/* an option of the link's, not the compiler's */
bool is_link_option(const char *a)
{
    static constexpr std::array exact{
        "-r",        "-shared",        "-static",       "-s",
        "-nostdlib", "-nodefaultlibs", "-nostartfiles", "-nostdlib++",
        "-v",        "-no-pie",        "-nopie",        "-pie"};
    static constexpr std::array prefixes{
        "-l",      "-L",           "-Wl,",         "-fuse-ld=",
        "-rtlib=", "--unwindlib=", "-mexec-model="};
    bool found = false;

    for (const char *option : exact)
        found = found || !strcmp(a, option);
    for (const char *prefix : prefixes)
        found = found || !strncmp(a, prefix, strlen(prefix));
    return found;
}

/* ... whose value is the next argument */
bool is_link_option_with_value(const char *a)
{
    static constexpr std::array options{"-o", "-L", "-l", "-Xlinker",
                                        "-e", "-u", "-z", "-x"};
    bool found = false;

    for (const char *option : options)
        found = found || !strcmp(a, option);
    return found;
}

/* the words of one link and of its compiles.  They are char * because main's
   are; neither the compile jobs nor vlink write to them */
struct WasmLink {
    const driver::Environment *env;
    int errfd = 2;
    common::Owned<common::BlockArena<>> memory;
    common::Owned<common::vector<char *>> line;
    common::Owned<common::vector<char *>> compile;
    common::Owned<common::vector<char *>> objects;

    static char *word(const char *text)
    {
        return const_cast<char *>(text); // const_cast: only read, as above
    }
    /* FORMAT of up to three strings, kept until the end */
    char *made(const char *format, const char *a, const char *b = "",
               const char *c = "")
    {
        std::array<char, PATH_MAX + 64> text{};
        snprintf(text.data(), text.size(), format, a, b, c);
        const size_t size = strlen(text.data()) + 1;
        auto *copy = static_cast<char *>(memory.allocate(size));
        memcpy(copy, text.data(), size);
        return copy;
    }
    void add(const char *text)
    {
        line.push_back(word(text));
    }
    /* OPTION's text split at its commas */
    void add_split(const char *text)
    {
        for (char *p = made("%s", text); p;) {
            char *comma = strchr(p, ',');
            if (comma)
                *comma++ = 0;
            line.push_back(p);
            p = comma;
        }
    }

    int compile_source(const char *source, const char *language,
                       const char *out);
};

/* compiles SOURCE to an object of a name no other file has, and links it */
int WasmLink::compile_source(const char *source, const char *language,
                             const char *out)
{
    char *made_object = nullptr;

    for (int attempt = 0; attempt < 1000 && !made_object; attempt++) {
        std::array<char, 16> number{};
        std::array<char, PATH_MAX + 64> path{};

        snprintf(number.data(), number.size(), "%d", attempt);
        char *name = made("%s.vcc-%s.o", out, number.data());
        int fd = port::file_create_exclusive(
            driver::path_resolve(env->cwd, name, path.data(), path.size()));
        if (fd >= 0) {
            port::file_close(fd);
            made_object = name;
        }
    }
    if (!made_object) {
        dprintf(errfd,
                "vcc: error: cannot create a temporary object next to %s\n",
                out);
        return 1;
    }
    objects.push_back(made_object);
    line.push_back(made_object);
    const size_t options = compile.size();
    if (language) {
        compile.push_back(word("-x"));
        compile.push_back(word(language));
    }
    for (char *part : {word("-c"), word(source), word("-o"), made_object})
        compile.push_back(part);
    const int count = static_cast<int>(compile.size());
    compile.push_back(nullptr);
    const int status = driver::job_run(count, compile.data(), env);
    compile.resize(options);
    return status;
}

bool called_as_cxx(const char *argv0)
{
    return std::string_view(argv0).ends_with("++");
}

} // namespace

bool wasm_link_wanted(int argc, char **argv)
{
    const char *triple = nullptr;

    return driver::link_requested(argc, argv, &triple) && triple &&
           wasm_triple(triple);
}

int wasm_link_run(int argc, char **argv, const driver::Environment *env,
                  driver::LinkerFunction *link, void *ctx)
{
    const char *triple = nullptr;
    driver::link_requested(argc, argv, &triple);
    common::Owned<common::BlockArena<>> response_memory;
    port::response_files_expand(&argc, &argv, port::CURRENT_DIR,
                                &response_memory);
    WasmLink job{.env = env};
    if (env->errfd >= 0)
        job.errfd = env->errfd;
    const char *out = "a.out", *sysroot = "", *resources = nullptr;
    bool standard_library = true, start_files = true, cxx_library = true;
    bool pthread = false, shared = false, relocatable = false;
    bool strip = false, reactor = false, verbose = false;

    /* the options, and those the compiler is to see */
    job.compile.push_back(argv[0]);
    for (int i = 1; i < argc; i++) {
        const std::string_view a = argv[i];
        const bool has_next = i + 1 < argc;

        if (a == "-o" && has_next)
            out = argv[i + 1];
        else if (a.starts_with("-o") && a.size() > 2)
            out = argv[i] + 2;
        else if (a.starts_with("--sysroot="))
            sysroot = argv[i] + 10;
        else if (a == "--sysroot" && has_next)
            sysroot = argv[i + 1];
        else if (a.starts_with("-resource-dir="))
            resources = argv[i] + 14;
        else if (a == "-resource-dir" && has_next)
            resources = argv[i + 1];
        else if (a == "-nostdlib")
            standard_library = start_files = false;
        else if (a == "-nodefaultlibs")
            standard_library = false;
        else if (a == "-nostartfiles")
            start_files = false;
        else if (a == "-nostdlib++")
            cxx_library = false;
        else if (a == "-pthread")
            pthread = true;
        else if (a == "-shared")
            shared = true;
        else if (a == "-r")
            relocatable = true;
        else if (a == "-s")
            strip = true;
        else if (a == "-v")
            verbose = true;
        else if (a == "-mexec-model=reactor")
            reactor = true;

        /* (the link's, or one vcc ignores) */
        const bool skipped = is_link_option_with_value(argv[i]) ||
                             (driver::option_takes_value(argv[i]) &&
                              !driver::link_option_takes_value(argv[i]));
        if (skipped && has_next) {
            i++;
        } else if (a.size() > 1 && a[0] == '-' && !is_link_option(argv[i]) &&
                   !(a.starts_with("-o") || a.starts_with("-x"))) {
            job.compile.push_back(argv[i]);
            if (driver::link_option_takes_value(argv[i]) && has_next)
                job.compile.push_back(argv[++i]);
        }
    }
    if (relocatable)
        standard_library = start_files = false;

    job.add("wasm-ld");
    job.add("-m");
    if (!strncmp(triple, "wasm64", 6))
        job.add("wasm64");
    else
        job.add("wasm32");
    if (strip)
        job.add("--strip-all");
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-L") && i + 1 < argc)
            job.line.push_back(job.made("-L%s", argv[++i]));
        else if (!strncmp(argv[i], "-L", 2))
            job.line.push_back(argv[i]);
        else if (driver::option_takes_value(argv[i]))
            i++;
    }
    /* (the directory has the architecture and the system, without the vendor
       and without a system that is unknown) */
    const char *system = strrchr(triple, '-');
    std::array<char, PATH_MAX> directory{};
    snprintf(directory.data(), directory.size(), "%s/lib", sysroot);
    if (system && strcmp(system, "-unknown") != 0) {
        const size_t used = strlen(directory.data());
        snprintf(directory.data() + used, directory.size() - used, "/%.6s%s",
                 triple, system);
    }
    job.line.push_back(job.made("-L%s", directory.data()));
    if (start_files && !shared) {
        const char *start = "crt1.o";
        if (reactor)
            start = "crt1-reactor.o";
        job.line.push_back(job.made("%s/%s", directory.data(), start));
    }
    if (reactor) {
        job.add("--entry");
        job.add("_initialize");
    }
    if (shared)
        job.add("-shared");
    if (relocatable)
        job.add("-r");

    /* the inputs and what goes between them, in order */
    const char *language = nullptr;
    int status = 0;
    for (int i = 1; i < argc && !status; i++) {
        const std::string_view a = argv[i];
        const bool has_next = i + 1 < argc;

        if (a.starts_with("-x") && (a.size() > 2 || has_next)) {
            language = argv[i] + 2;
            if (a.size() == 2)
                language = argv[++i];
            if (!strcmp(language, "none"))
                language = nullptr;
        } else if (a == "-l" && has_next) {
            job.line.push_back(job.made("-l%s", argv[++i]));
        } else if ((a == "-Xlinker" || a == "-e" || a == "-u" || a == "-z") &&
                   has_next) {
            if (a != "-Xlinker")
                job.line.push_back(argv[i]);
            job.line.push_back(argv[++i]);
        } else if (a.starts_with("-Wl,")) {
            job.add_split(argv[i] + 4);
        } else if (a.size() > 1 && a[0] == '-' && !a.starts_with("-l")) {
            if (driver::option_takes_value(argv[i]))
                i++;
        } else if (!a.starts_with("-l") &&
                   (language || driver::link_is_source(argv[i]))) {
            status = job.compile_source(argv[i], language, out);
        } else {
            job.line.push_back(argv[i]);
        }
    }
    if (pthread)
        job.add("--shared-memory");
    if (standard_library) {
        if (called_as_cxx(argv[0]) && cxx_library) {
            job.add("-lc++");
            job.add("-lc++abi");
        }
        if (pthread)
            job.add("-lpthread");
        job.add("-lc");
        if (resources)
            job.line.push_back(job.made("%s/lib/%s/libclang_rt.builtins.a",
                                        resources, triple));
    }
    job.add("-o");
    job.add(out);
    if (verbose && !status) { /* as clang's driver prints its commands */
        for (const char *part : job.line) {
            port::file_write_all(job.errfd, part, strlen(part));
            port::file_write_all(job.errfd, " ", 1);
        }
        port::file_write_all(job.errfd, "\n", 1);
    }
    const int count = static_cast<int>(job.line.size());
    job.line.push_back(nullptr);
    if (!status)
        status = link(count, job.line.data(), ctx);
    for (const char *made : job.objects) {
        std::array<char, PATH_MAX + 64> path{};
        port::path_remove(
            driver::path_resolve(env->cwd, made, path.data(), path.size()));
    }
    return status;
}

} // namespace driver
