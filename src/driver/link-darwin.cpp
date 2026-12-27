/*
 * link-darwin.cpp: `v++ x.cc y.o -lz -framework CoreFoundation -o x` for arm64 macOS: compile each source with
 * job_run to a temporary object next to the output, then link with vlink on ld64's command line:
 *
 *   ld.vlink -arch arm64 -syslibroot SDK -o OUT -L(user) -F(user)
 *         OBJECTS, archives, dylibs, -l, -framework, -rpath, -Wl, and -Xlinker in command-line order
 *         [-lc++] -lSystem
 *
 * The SDK is -isysroot's or --sysroot's, else SDKROOT's, else the installed one (driver::darwin_sdk).  libc++ is
 * added when the program is called by a name ending in "++" (clang++'s rule); -nostdlib and -nodefaultlibs drop
 * the libraries, -nostdlib++ libc++.  There are no start files: dyld calls main.  -fuse-ld= and the like are
 * ignored: the linker is vlink.  A shared library or a bundle is vlink's error: it makes executables only.
 * -v prints the line.  The linker is the caller's, as for MinGW.
 */
#include "common/block-arena.h"
#include "common/vector.h"
#include "driver-internal.h"
#include "port/fd.h"
#include "port/file.h"
#include "port/path.h"
#include "port/response-files.h"

#include <array>
#include <limits.h>

namespace driver
{

namespace
{

/* the triple says arm64 macOS */
bool darwin_triple(const char *t)
{
    return (!strncmp(t, "arm64-", 6) || !strncmp(t, "aarch64-", 8)) &&
           (strstr(t, "-apple-macos") || strstr(t, "-apple-darwin"));
}

/* the name the program was called by ends in "++" */
bool called_as_cxx(const char *argv0)
{
    size_t n = strlen(argv0);
    return n >= 2 && !strcmp(argv0 + n - 2, "++");
}

/* the link's own words with no value, which no compile sees; those with one */
bool is_link_flag(const char *a)
{
    static constexpr std::array exact{"-shared",
                                      "-dynamiclib",
                                      "-bundle",
                                      "-r",
                                      "-static",
                                      "-pie",
                                      "-no-pie",
                                      "-nopie",
                                      "-nostdlib",
                                      "-nodefaultlibs",
                                      "-nostartfiles",
                                      "-nostdlib++",
                                      "-rdynamic",
                                      "-s",
                                      "-v",
                                      "-dead_strip",
                                      "-static-libgcc",
                                      "-static-libstdc++"};
    static constexpr std::array prefixes{
        "-l",        "-L",      "-F",         "-Wl,",
        "-fuse-ld=", "-rtlib=", "--ld-path=", "--unwindlib="};

    bool found = false;
    for (const char *option : exact)
        found = found || !strcmp(a, option);
    for (const char *prefix : prefixes)
        found = found || !strncmp(a, prefix, strlen(prefix));
    return found;
}

bool link_flag_takes_value(const char *a)
{
    static constexpr std::array options{
        "-o", "-l", "-L", "-F", "-x", "-framework", "-rpath", "-Xlinker"};
    bool found = false;
    for (const char *option : options)
        found = found || !strcmp(a, option);
    return found;
}

/* -lNAME, -LDIR and -FDIR, written as one word */
bool names_library(const char *a)
{
    return a[0] == '-' && (a[1] == 'l' || a[1] == 'L' || a[1] == 'F') && a[2];
}

/* one link: its lines, and the objects it made */
class DarwinLink
{
  public:
    DarwinLink(int argc, char **argv, const driver::Environment *env)
        : argc(argc), argv(argv), env(env)
    {
        if (env->errfd >= 0)
            errfd = env->errfd;
    }
    ~DarwinLink()
    {
        for (const char *object : objects) {
            std::array<char, PATH_MAX + 64> path{};
            port::path_remove(driver::path_resolve(env->cwd, object,
                                                   path.data(), path.size()));
        }
        line.release();
        compile.release();
        objects.release();
        memory.release();
    }
    DarwinLink(const DarwinLink &) = delete;
    DarwinLink &operator=(const DarwinLink &) = delete;

    int run(driver::LinkerFunction *link, void *ctx);

  private:
    int argc;
    char **argv;
    const driver::Environment *env;
    int errfd = 2;
    const char *out = "a.out";
    const char *sdk = nullptr;
    bool verbose = false, has_libraries = true, has_cxx_library = true;
    common::vector<char *> line, compile;
    common::vector<char *> objects; /* temporary */
    common::BlockArena<> memory;

    static void append(common::vector<char *> &to, const char *word)
    {
        to.push_back(const_cast<char *>(
            word)); // const_cast: neither a job nor the linker writes its argv
    }
    char *copied(const char *text, size_t length)
    {
        char *copy = static_cast<char *>(memory.allocate_zeroed(length + 1));
        memcpy(copy, text, length);
        return copy;
    }
    void options_read();
    int inputs_add();
    int source_compile(const char *source, const char *language);
    void print_line() const;
};

/* the options of the whole link, and what every compile is given */
void DarwinLink::options_read()
{
    append(compile, argv[0]);
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool has_next = i + 1 < argc;

        if (!strcmp(a, "-o") && has_next)
            out = argv[i + 1];
        if ((!strcmp(a, "-isysroot") || !strcmp(a, "--sysroot")) && has_next)
            sdk = argv[i + 1];
        else if (!strncmp(a, "--sysroot=", 10))
            sdk = a + 10;
        verbose = verbose || !strcmp(a, "-v");
        if (!strcmp(a, "-nostdlib") || !strcmp(a, "-nodefaultlibs"))
            has_libraries = false;
        if (!strcmp(a, "-nostdlib++"))
            has_cxx_library = false;
        if (link_flag_takes_value(a)) {
            i++;
            continue;
        }
        if (is_link_flag(a) || !strncmp(a, "-x", 2) || a[0] != '-' || !a[1])
            continue;
        append(compile, a);
        if (driver::option_takes_value(a) && has_next)
            append(compile, argv[++i]);
    }
}

/* SOURCE to an object of a name of ours, created here so that no other file or
   invocation shares it */
int DarwinLink::source_compile(const char *source, const char *language)
{
    std::array<char, PATH_MAX + 32> object{};
    for (int attempt = 0;; attempt++) {
        std::array<char, PATH_MAX + 64> path{};

        snprintf(object.data(), object.size(), "%s.vcc-%d.o", out, attempt);
        int fd = port::file_create_exclusive(driver::path_resolve(
            env->cwd, object.data(), path.data(), path.size()));
        if (fd >= 0) {
            port::file_close(fd);
            break;
        }
        if (attempt > 1000) {
            dprintf(errfd,
                    "vcc: error: cannot create a temporary object next to "
                    "%s\n",
                    out);
            return 1;
        }
    }
    char *made = copied(object.data(), strlen(object.data()));
    objects.push_back(made);
    append(line, made);

    common::vector<char *> job;
    for (char *word : compile)
        job.push_back(word);
    if (language) {
        append(job, "-x");
        append(job, language);
    }
    append(job, "-c");
    append(job, source);
    append(job, "-o");
    append(job, made);
    auto count = static_cast<int>(job.size());
    job.push_back(nullptr);
    int status = driver::job_run(count, job.data(), env);
    job.release();
    return status;
}

/* the inputs and the options whose place among them counts */
int DarwinLink::inputs_add()
{
    const char *language = nullptr; /* the -x in effect at this input */
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool has_next = i + 1 < argc;

        if (!strncmp(a, "-x", 2)) {
            language = a + 2;
            if (!*language && has_next)
                language = argv[++i];
            if (!strcmp(language, "none"))
                language = nullptr;
        } else if (!strcmp(a, "-Xlinker") && has_next) {
            append(line, argv[++i]);
        } else if (!strncmp(a, "-Wl,", 4)) {
            for (const char *word = a + 4; word;) {
                size_t length = strcspn(word, ",");
                append(line, copied(word, length));
                const char *comma = word + length;
                word = nullptr;
                if (*comma)
                    word = comma + 1;
            }
        } else if (!strcmp(a, "-shared") || !strcmp(a, "-dynamiclib")) {
            append(line, "-dylib");
        } else if (!strcmp(a, "-bundle") || !strcmp(a, "-r") ||
                   !strcmp(a, "-dead_strip") || names_library(a)) {
            append(line, a);
        } else if (!strcmp(a, "-framework") || !strcmp(a, "-rpath") ||
                   !strcmp(a, "-l") || !strcmp(a, "-L") || !strcmp(a, "-F")) {
            append(line, a);
            if (has_next)
                append(line, argv[++i]);
        } else if (a[0] == '-' && a[1]) {
            if (driver::option_takes_value(a))
                i++;
        } else if (!language && !driver::link_is_source(a)) {
            append(line, a); /* an object, an archive or a dynamic library */
        } else if (int status = source_compile(a, language)) {
            return status;
        }
    }
    return 0;
}

/* -v: the link line, as clang's driver prints its commands */
void DarwinLink::print_line() const
{
    for (uint32_t i = 0; i < line.size(); i++) {
        const char *separator = " ";
        if (i + 1 == line.size())
            separator = "\n";
        port::file_write_all(errfd, line[i], strlen(line[i]));
        port::file_write_all(errfd, separator, 1);
    }
}

int DarwinLink::run(driver::LinkerFunction *link, void *ctx)
{
    options_read();
    append(line, "ld.vlink"); /* (CMake looks for ld.*) */
    append(line, "-arch");
    append(line, "arm64");
    append(line, "-syslibroot");
    append(line, driver::darwin_sdk(sdk, env));
    append(line, "-o");
    append(line, out);
    if (int status = inputs_add())
        return status;
    if (has_libraries && has_cxx_library && called_as_cxx(argv[0]))
        append(line, "-lc++");
    if (has_libraries)
        append(line, "-lSystem");
    if (verbose)
        print_line();
    auto count = static_cast<int>(line.size());
    line.push_back(nullptr);
    return link(count, line.data(), ctx);
}

} // namespace

bool darwin_link_wanted(int argc, char **argv)
{
    const char *triple = nullptr;

    if (!driver::link_requested(argc, argv, &triple))
        return false;
    if (triple)
        return darwin_triple(triple);
#if defined(__APPLE__) && defined(__aarch64__)
    return true;
#else
    return false;
#endif
}

int darwin_link_run(int argc, char **argv, const driver::Environment *env,
                    driver::LinkerFunction *link, void *ctx)
{
    /* an @file's words go through the same -Wl, and input handling */
    common::Owned<common::BlockArena<>> response_memory;
    port::response_files_expand(&argc, &argv, port::CURRENT_DIR,
                                &response_memory);
    return DarwinLink(argc, argv, env).run(link, ctx);
}

} // namespace driver
