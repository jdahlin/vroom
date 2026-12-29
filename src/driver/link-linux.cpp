/*
 * link-linux.cpp: `v++ x.cc y.o -lz -o x` for x86-64 and arm64 Linux (glibc, the system's GNU start files): compile each
 * source with job_run to a temporary object next to the output, then link with vlink on the line clang's
 * GNU toolchain gives ld (`clang -###`):
 *
 *   vlink -z relro --hash-style=gnu --build-id --eh-frame-hdr -m elf_x86_64
 *         [-pie -dynamic-linker /lib64/ld-linux-x86-64.so.2 | -shared | -static] [--export-dynamic] [-s] -o OUT
 *         Scrt1.o|crt1.o crti.o crtbeginS.o|crtbeginT.o|crtbegin.o
 *         -L(GCC dir) -L(libc dirs) -L(user) OBJECTS, -l, -Wl, and -Xlinker in command-line order
 *         [-lstdc++|-lc++ -lm] [-lpthread] -lgcc_s -lgcc -lc -lgcc_s -lgcc  (-static: --start-group -lgcc -lgcc_eh -lc --end-group)
 *         crtendS.o|crtend.o crtn.o
 *
 * (arm64: -m aarch64linux and /lib/ld-linux-aarch64.so.1; LinuxTarget holds what differs.)
 *
 * The C++ libraries are added when the program is called by a name ending in "++" (clang++'s rule) or with
 * -stdlib=libc++ chosen by -stdlib=; -nostdlib drops the start files and the libraries, -nodefaultlibs the
 * libraries, -nostartfiles the start files, -nostdlib++ the C++ library.  -fuse-ld=, -rtlib= and the like
 * are ignored: the linker is vlink.  -v prints the line.  The linker is the caller's, as for MinGW.
 */
module;

#include <array>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "frontend/c/cc.h"

module driver;

import :internal;

extern "C++" {

namespace driver
{

namespace
{

/* what a link for one CPU's Linux has of its own */
struct LinuxTarget {
    const char *architecture; /* the triple's first part, with its dash */
    const char *emulation;    /* ld's -m */
    const char *dynamic_linker;
    /* below the sysroot: where GCC's version directories are (Debian's,
       Arch's, Fedora's triple; a cross compiler's), then where crt1.o and
       libc.so are */
    std::array<const char *, 4> gcc_directories;
    std::array<const char *, 5> libc_directories;
};

static constexpr LinuxTarget x64_target = {
    .architecture = "x86_64-",
    .emulation = "elf_x86_64",
    .dynamic_linker = "/lib64/ld-linux-x86-64.so.2",
    .gcc_directories = {"/usr/lib/gcc/x86_64-linux-gnu",
                        "/usr/lib/gcc/x86_64-pc-linux-gnu",
                        "/usr/lib/gcc/x86_64-redhat-linux",
                        "/usr/lib/gcc-cross/x86_64-linux-gnu"},
    .libc_directories = {"/usr/lib/x86_64-linux-gnu", "/lib/x86_64-linux-gnu",
                         "/usr/x86_64-linux-gnu/lib", "/usr/lib64", "/lib64"}};

static constexpr LinuxTarget a64_target = {
    .architecture = "aarch64-",
    .emulation = "aarch64linux",
    .dynamic_linker = "/lib/ld-linux-aarch64.so.1",
    .gcc_directories = {"/usr/lib/gcc/aarch64-linux-gnu",
                        "/usr/lib/gcc/aarch64-unknown-linux-gnu",
                        "/usr/lib/gcc/aarch64-redhat-linux",
                        "/usr/lib/gcc-cross/aarch64-linux-gnu"},
    .libc_directories = {"/usr/lib/aarch64-linux-gnu", "/lib/aarch64-linux-gnu",
                         "/usr/aarch64-linux-gnu/lib", "/usr/lib64", "/lib64"}};

/* the target of a triple, null when it is not Linux (glibc) on a CPU above */
const LinuxTarget *triple_target(const char *triple)
{
    if (!strstr(triple, "linux") || strstr(triple, "android"))
        return nullptr;
    for (const LinuxTarget *target : {&x64_target, &a64_target})
        if (!strncmp(triple, target->architecture,
                     strlen(target->architecture)))
            return target;
    return nullptr;
}

/* the target without a --target: this host's, null when it is not one */
const LinuxTarget *host_target()
{
#if defined(__linux__) && defined(__x86_64__)
    return &x64_target;
#elif defined(__linux__) && defined(__aarch64__)
    return &a64_target;
#else
    return nullptr;
#endif
}

/* the GCC install directory holding crtbeginS.o, the highest version */
bool gcc_directory(const LinuxTarget &target, const char *sysroot, char *out,
                   size_t cap)
{
    for (const char *directory : target.gcc_directories) {
        for (int version = 30; version >= 4; version--) {
            std::array<char, PATH_MAX> probe{};

            snprintf(probe.data(), probe.size(), "%s%s/%d/crtbeginS.o", sysroot,
                     directory, version);
            if (port::path_access(probe.data(), port::ACCESS_READ) == 0) {
                snprintf(out, cap, "%s%s/%d", sysroot, directory, version);
                return true;
            }
        }
    }
    return false;
}

/* the directory of crt1.o and libc.so */
bool libc_directory(const LinuxTarget &target, const char *sysroot, char *out,
                    size_t cap)
{
    for (const char *candidate : target.libc_directories) {
        std::array<char, PATH_MAX> probe{};

        snprintf(probe.data(), probe.size(), "%s%s/crt1.o", sysroot, candidate);
        if (port::path_access(probe.data(), port::ACCESS_READ) == 0) {
            snprintf(out, cap, "%s%s", sysroot, candidate);
            return true;
        }
    }
    return false;
}

/* the name the program was called by ends in "++": clang++'s rule for the C++ library */
bool called_as_cxx(const char *argv0)
{
    const char *slash = port::path_last_separator(argv0);
    const char *name = argv0;

    if (slash)
        name = slash + 1;
    size_t n = strlen(name);
    return n >= 2 && name[n - 1] == '+' && name[n - 2] == '+';
}

} // namespace

bool linux_link_wanted(int argc, char **argv)
{
    const char *triple = nullptr;

    if (!driver::link_requested(argc, argv, &triple))
        return false;
    if (triple)
        return triple_target(triple) != nullptr;
    return host_target() != nullptr;
}

int linux_link_run(int argc, char **argv, const driver::Environment *env,
                   driver::LinkerFunction *link, void *ctx)
{
    const char *out = "a.out", *sysroot = "";
    bool shared = false, static_ = false, pie = true, nostdlib = false,
         nodefaultlibs = false;
    bool nostartfiles = false, nostdlibxx = false, pthread = false,
         strip = false, verbose = false;
    bool rdynamic = false, static_libgcc = false, libcxx = false;
    bool static_libstdcxx = false, relocatable = false, static_pie = false;
    size_t commas = 0;
    bool cxx = called_as_cxx(argv[0]);
    /* an @file's words go through the same -Wl, and input handling */
    common::Owned<common::BlockArena<>> response_memory;
    port::response_files_expand(&argc, &argv, port::CURRENT_DIR,
                                &response_memory);
    int errfd = 2;
    if (env->errfd >= 0)
        errfd = env->errfd;
    int nsrc = 0;
    bool is_rust = false;
    /* (linux_link_wanted saw one of the two: null only for a contradiction
       inside an @file) */
    const LinuxTarget *target = host_target();

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        size_t length = strlen(a);

        if ((length > 3 && !strcmp(a + length - 3, ".rs")) ||
            !strcmp(a, "-xrust") ||
            (!strcmp(a, "rust") && !strcmp(argv[i - 1], "-x")))
            is_rust = true;

        if (!strcmp(a, "-o") && i + 1 < argc)
            out = argv[++i];
        else if (!strncmp(a, "-o", 2) && a[2])
            out = a + 2;
        else if (!strncmp(a, "--sysroot=", 10))
            sysroot = a + 10;
        else if (!strcmp(a, "--sysroot") && i + 1 < argc)
            sysroot = argv[++i];
        else if (!strncmp(a, "--target=", 9))
            target = triple_target(a + 9);
        else if ((!strcmp(a, "-target") || !strcmp(a, "--target")) &&
                 i + 1 < argc)
            target = triple_target(argv[++i]);
        else if (!strcmp(a, "-r"))
            relocatable = true;
        else if (!strcmp(a, "-static-libstdc++"))
            static_libstdcxx = true;

        else if (!strcmp(a, "-shared"))
            shared = true;
        else if (!strcmp(a, "-static"))
            static_ = true;
        else if (!strcmp(a, "-no-pie") || !strcmp(a, "-nopie"))
            pie = false;
        else if (!strcmp(a, "-pie"))
            pie = true;
        else if (!strcmp(a, "-static-pie"))
            static_pie = true;
        else if (!strcmp(a, "-nostdlib"))
            nostdlib = true;
        else if (!strcmp(a, "-nodefaultlibs"))
            nodefaultlibs = true;
        else if (!strcmp(a, "-nostartfiles"))
            nostartfiles = true;
        else if (!strcmp(a, "-nostdlib++"))
            nostdlibxx = true;
        else if (!strcmp(a, "-stdlib=libc++"))
            libcxx = true;
        else if (!strcmp(a, "-pthread"))
            pthread = true;
        else if (!strcmp(a, "-rdynamic"))
            rdynamic = true;
        else if (!strcmp(a, "-static-libgcc"))
            static_libgcc = true;
        else if (!strcmp(a, "-s"))
            strip = true;
        else if (!strcmp(a, "-v"))
            verbose = true;
        else if (a[0] == '-' && a[1]) {
            if (driver::link_option_takes_value(a))
                i++;
        } else {
            nsrc++; /* an upper bound: every input, the sources among them */
        }
        if (!strncmp(a, "-Wl,", 4))
            for (const char *c = a; (c = strchr(c, ',')); c++)
                commas++;
    }
    if (!target) {
        dprintf(errfd, "vcc: error: no Linux link for this --target\n");
        return 1;
    }
    if (shared && target == &a64_target) {
        /* vlink would write one without .dynsym and .dynamic, which nothing
           can link against or load */
        dprintf(errfd, "vcc: error: -shared is not supported for arm64 Linux "
                       "yet (vlink links arm64 executables only)\n");
        return 1;
    }
    if (static_pie &&
        !unimplemented_link_option_report(argc, argv, errfd, "-static-pie",
                                          "the program is linked dynamically"))
        return 1;
    std::array<char, PATH_MAX> gcc{}, libc{};

    /* a Rust crate's sysroot is Rust's library: the C one is the host's */
    std::array<char, PATH_MAX> rust{};
    snprintf(rust.data(), rust.size(), "%s/lib/rustlib", sysroot);
    if (is_rust && *sysroot &&
        port::path_access(rust.data(), port::ACCESS_READ) == 0)
        sysroot = "";
    if (relocatable) {
        nostdlib = true;
        pie = false;
    }
    if (!nostdlib && !nostartfiles &&
        (!gcc_directory(*target, sysroot, gcc.data(), gcc.size()) ||
         !libc_directory(*target, sysroot, libc.data(), libc.size()))) {
        dprintf(errfd, "vcc: error: no GCC installation with crtbeginS.o and "
                       "no libc start files (crt1.o) found; "
                       "-nostdlib links without them\n");
        return 1;
    }
    if (nostdlib || nostartfiles) { /* the directories, when there are any */
        gcc_directory(*target, sysroot, gcc.data(), gcc.size());
        libc_directory(*target, sysroot, libc.data(), libc.size());
    }
    /* what the line is made of: pointers to arguments and to strings made here */
    size_t cap = static_cast<size_t>(argc) * 2 + 96 + commas;
    char **line = static_cast<char **>(malloc(cap * sizeof(char *)));
    char **compile = static_cast<char **>(
        malloc((static_cast<size_t>(argc) + 12) * sizeof(char *)));
    char **made = static_cast<char **>(
        malloc((static_cast<size_t>(argc) + 64 + commas) * sizeof(char *)));
    using ObjectPath = std::array<char, PATH_MAX + 32>;
    auto *objects = static_cast<ObjectPath *>(
        malloc((static_cast<size_t>(nsrc) + 1) * sizeof(ObjectPath)));
    int nl = 0, nc = 1, nm = 0, nobjects = 0, status = 0;

    if (!line || !compile || !made || !objects) {
        dprintf(errfd, "vcc: error: out of memory\n");
        free(line);
        free(compile);
        free(made);
        free(objects);
        return 1;
    }
    /* a string made here, kept until the end: printf-style */
    auto own = [&](const char *format, const char *a, const char *b = "",
                   const char *c = "") -> char * {
        std::array<char, PATH_MAX + 64> text{};

        snprintf(text.data(), text.size(), format, a, b, c);
        made[nm] = strdup(text.data());
        return made[nm++];
    };
    /* the options the compiler is to see: everything but the link's own */
    compile[0] = argv[0];
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        if ((!strcmp(a, "-o") || !strcmp(a, "-L") || !strcmp(a, "-l") ||
             !strcmp(a, "-Xlinker") || !strcmp(a, "-e") || !strcmp(a, "-u") ||
             !strcmp(a, "-z") || !strcmp(a, "-x")) &&
            i + 1 < argc) {
            i++;
            continue;
        }
        if (!strncmp(a, "-x", 2) || !strcmp(a, "-r") || !strncmp(a, "-l", 2) ||
            !strncmp(a, "-L", 2) || !strncmp(a, "-Wl,", 4) ||
            !strcmp(a, "-shared") || !strcmp(a, "-static") ||
            !strcmp(a, "-pie") || !strcmp(a, "-no-pie") ||
            !strcmp(a, "-nopie") || !strcmp(a, "-nostdlib") ||
            !strcmp(a, "-nodefaultlibs") || !strcmp(a, "-nostartfiles") ||
            !strcmp(a, "-nostdlib++") || !strcmp(a, "-s") ||
            !strncmp(a, "-fuse-ld=", 9) || !strncmp(a, "-rtlib=", 7) ||
            !strncmp(a, "--unwindlib=", 12) || !strcmp(a, "-static-libgcc") ||
            !strcmp(a, "-static-libstdc++") || !strcmp(a, "-rdynamic") ||
            !strcmp(a, "-v"))
            continue;
        if (driver::option_takes_value(a) &&
            !driver::link_option_takes_value(a)) {
            /* (the compile job would take the next word for its value) */
            i++;
            continue;
        }
        if (a[0] == '-' && a[1]) {
            compile[nc++] = const_cast<char *>(
                a); // const_cast: the compile job only reads its arguments
            if (driver::link_option_takes_value(a) && i + 1 < argc)
                compile[nc++] = argv[++i];
        }
    }

    line[nl++] = const_cast<char *>("ld.vlink");
    line[nl++] = const_cast<char *>("-z");
    line[nl++] = const_cast<char *>("relro");
    line[nl++] = const_cast<char *>("--hash-style=gnu");
    line[nl++] = const_cast<char *>("--build-id");
    if (*sysroot)
        line[nl++] = own("--sysroot=%s", sysroot);
    line[nl++] = const_cast<char *>("--eh-frame-hdr");
    line[nl++] = const_cast<char *>("-m");
    line[nl++] = const_cast<char *>(target->emulation);
    if (relocatable) {
        line[nl++] = const_cast<char *>("-r");
    } else if (shared) {
        line[nl++] = const_cast<char *>("-shared");
    } else if (static_) {
        line[nl++] = const_cast<char *>("-static");
    } else {
        if (pie)
            line[nl++] = const_cast<char *>("-pie");
        line[nl++] = const_cast<char *>("-dynamic-linker");
        line[nl++] = const_cast<char *>(target->dynamic_linker);
    }
    if (rdynamic)
        line[nl++] = const_cast<char *>("--export-dynamic");
    if (strip)
        line[nl++] = const_cast<char *>("-s");
    line[nl++] = const_cast<char *>("-o");
    line[nl++] = const_cast<char *>(out);
    if (!nostdlib && !nostartfiles) {
        const char *first = "crt1.o", *begin = "crtbegin.o";

        if (shared) {
            first = nullptr;
            begin = "crtbeginS.o";
        } else if (static_) {
            begin = "crtbeginT.o";
        } else if (pie) {
            first = "Scrt1.o";
            begin = "crtbeginS.o";
        }
        if (first)
            line[nl++] = own("%s/%s", libc.data(), first);
        line[nl++] = own("%s/crti.o", libc.data());
        line[nl++] = own("%s/%s", gcc.data(), begin);
    }
    for (int i = 1; i < argc;
         i++) { /* -L before the inputs, the user's before the toolchain's */
        const char *a = argv[i];

        if (!strcmp(a, "-L") && i + 1 < argc)
            line[nl++] = own("-L%s", argv[++i]);
        else if (!strncmp(a, "-L", 2))
            line[nl++] = const_cast<char *>(a);
        else if (a[0] == '-' && a[1] && driver::link_option_takes_value(a))
            i++;
    }
    if (gcc[0])
        line[nl++] = own("-L%s", gcc.data());
    /* (a root whose /lib is not /usr/lib: Debian's libgcc_s.so.1) */
    line[nl++] = own("-L%s/lib/x86_64-linux-gnu", sysroot);
    if (libc[0])
        line[nl++] = own("-L%s", libc.data());
    line[nl++] = own("-L%s/lib", sysroot);
    line[nl++] = own("-L%s/usr/lib", sysroot);
    const char *language = nullptr; /* the -x in effect at this input */
    for (
        int i = 1; i < argc && !status;
        i++) { /* inputs, -l, -Wl, -Xlinker and -z in order; sources compiled */
        const char *a = argv[i];

        if (!strcmp(a, "-x") && i + 1 < argc) {
            language = argv[++i];
            if (!strcmp(language, "none"))
                language = nullptr;
        } else if (!strncmp(a, "-x", 2) && a[2]) {
            language = a + 2;
            if (!strcmp(language, "none"))
                language = nullptr;
        } else if (!strcmp(a, "-l") && i + 1 < argc) {
            line[nl++] = own("-l%s", argv[++i]);
        } else if ((!strcmp(a, "-Xlinker") || !strcmp(a, "-e") ||
                    !strcmp(a, "-u") || !strcmp(a, "-z")) &&
                   i + 1 < argc) {
            if (a[1] != 'X')
                line[nl++] = const_cast<char *>(a);
            line[nl++] = argv[++i];
        } else if (!strncmp(a, "-Wl,",
                            4)) { /* split at the commas, in a copy */
            char *copy = own("%s", a + 4);

            for (char *p = copy, *q = nullptr; p; p = q) {
                q = strchr(p, ',');
                if (q)
                    *q++ = 0;
                line[nl++] = p;
            }
        } else if (a[0] == '-' && a[1]) {
            if (!strncmp(a, "-l", 2))
                line[nl++] = const_cast<char *>(a);
            else if (driver::link_option_takes_value(a))
                i++;
        } else if (!language && !driver::link_is_source(a)) {
            line[nl++] = const_cast<char *>(
                a); /* an object, an archive or a shared object */
        } else {
            /* a name of ours: created here, so that no other file or
               invocation shares it */
            for (int attempt = 0;; attempt++) {
                std::array<char, PATH_MAX + 64> path{};

                snprintf(objects[nobjects].data(), objects[nobjects].size(),
                         "%s.vcc-%d.o", out, attempt);
                int fd = port::file_create_exclusive(
                    driver::path_resolve(env->cwd, objects[nobjects].data(),
                                         path.data(), path.size()));
                if (fd >= 0) {
                    port::file_close(fd);
                    break;
                }
                if (attempt > 1000) {
                    dprintf(errfd,
                            "vcc: error: cannot create a temporary object next "
                            "to %s\n",
                            out);
                    status = 1;
                    break;
                }
            }
            if (status)
                break;
            int k = nc;

            if (language) {
                compile[k++] = const_cast<char *>("-x");
                compile[k++] = const_cast<char *>(language);
            }
            compile[k++] = const_cast<char *>("-c");
            compile[k++] = const_cast<char *>(a);
            compile[k++] = const_cast<char *>("-o");
            compile[k++] = objects[nobjects].data();
            compile[k] = nullptr;
            line[nl++] = objects[nobjects++].data();
            status = driver::job_run(k, compile, env);
        }
    }
    if (!nostdlib && !nodefaultlibs) {
        if (cxx) {
            if (!nostdlibxx && libcxx)
                line[nl++] = const_cast<char *>("-lc++");
            else if (!nostdlibxx && static_libstdcxx) {
                line[nl++] = const_cast<char *>("-Bstatic");
                line[nl++] = const_cast<char *>("-lstdc++");
                line[nl++] = const_cast<char *>("-Bdynamic");
            } else if (!nostdlibxx)
                line[nl++] = const_cast<char *>("-lstdc++");
            /* (-nostdlib++ drops the C++ library, not libm) */
            line[nl++] = const_cast<char *>("-lm");
        }
        if (pthread)
            line[nl++] = const_cast<char *>("-lpthread");
        if (static_) {
            line[nl++] = const_cast<char *>("--start-group");
            line[nl++] = const_cast<char *>("-lgcc");
            line[nl++] = const_cast<char *>("-lgcc_eh");
            line[nl++] = const_cast<char *>("-lc");
            line[nl++] = const_cast<char *>("--end-group");
        } else {
            for (int pass = 0; pass < 2; pass++) {
                if (static_libgcc) {
                    line[nl++] = const_cast<char *>("-lgcc");
                    line[nl++] = const_cast<char *>("-lgcc_eh");
                } else {
                    line[nl++] = const_cast<char *>("-lgcc_s");
                    line[nl++] = const_cast<char *>("-lgcc");
                }
                if (!pass)
                    line[nl++] = const_cast<char *>("-lc");
            }
        }
    }
    if (!nostdlib && !nostartfiles) {
        if (shared || pie)
            line[nl++] = own("%s/crtendS.o", gcc.data());
        else
            line[nl++] = own("%s/crtend.o", gcc.data());
        line[nl++] = own("%s/crtn.o", libc.data());
    }
    line[nl] = nullptr;
    if (verbose &&
        !status) { /* -v: the link line, as clang's driver prints its commands */
        for (int i = 0; i < nl; i++) {
            const char *separator = "\n";

            if (i + 1 < nl)
                separator = " ";
            port::file_write_all(errfd, line[i], strlen(line[i]));
            port::file_write_all(errfd, separator, 1);
        }
    }
    if (!status)
        status = link(nl, line, ctx);
    for (int i = 0; i < nobjects; i++) {
        std::array<char, PATH_MAX + 64> path{};

        port::path_remove(driver::path_resolve(env->cwd, objects[i].data(),
                                               path.data(), path.size()));
    }
    for (int i = 0; i < nm; i++)
        free(made[i]);
    free(line);
    free(compile);
    free(made);
    free(objects);
    return status;
}

} // namespace driver

} // extern "C++"
