/*
 * link-request.cpp: does a command line ask for a program, and for which target: what the link steps
 * (link-linux.cpp, link-mingw.cpp) and v++ decide by, before the options are parsed.
 */
module;

#include <array>
#include <stddef.h>
#include <string.h>

module driver;

import :internal;

extern "C++" {

namespace driver
{

/* compile options whose value is the next argument */
bool link_option_takes_value(const char *a)
{
    static const auto v = std::to_array<const char *const>({
        "-o",
        "-I",
        "-D",
        "-U",
        "-include",
        "-imacros",
        "--cfg",
        "--allow",
        "--warn",
        "--deny",
        "--forbid",
        "--force-warn",
        "--cap-lints",
        "--extern",
        "--extern-cfg",
        "--extern-edition",
        "--crate-type",
        "--edition",
        "-isystem",
        "-idirafter",
        "-iquote",
        "-iprefix",
        "-iwithprefix",
        "-isysroot",
        "-MF",
        "-MT",
        "-MQ",
        "-x",
        "-Xclang",
        "-Xassembler",
        "-Xpreprocessor",
        "-mllvm",
        "--param",
        "-arch",
        "-target",
        "-resource-dir",
        "-include-pch",
        "--sysroot",
        "-L",
        "-l",
        "-Xlinker",
        "-e",
        "-u",
    });

    bool found = false;
    for (const auto *entry : v)
        found = found || !strcmp(a, entry);
    return found;
}

/* the same with clang's other options that take one: vcc ignores them.  Not for
   the link steps, which must not drop a -T or an -rpath without a word */
bool option_takes_value(const char *a)
{
    static constexpr std::array ignored{"-A",
                                        "-B",
                                        "-F",
                                        "-G",
                                        "-MJ",
                                        "-T",
                                        "-Xanalyzer",
                                        "-Xarch_device",
                                        "-Xarch_host",
                                        "-Xcuda-fatbinary",
                                        "-Xcuda-ptxas",
                                        "-Xoffload-linker",
                                        "-Xopenmp-target",
                                        "-allowable_client",
                                        "-arch_only",
                                        "-bundle_loader",
                                        "-ccc-gcc-name",
                                        "-ccc-install-dir",
                                        "-client_name",
                                        "-compatibility_version",
                                        "-current_version",
                                        "-cxx-isystem",
                                        "-darwin-target-variant",
                                        "-darwin-target-variant-triple",
                                        "-dependency-dot",
                                        "-dependency-file",
                                        "-dumpdir",
                                        "-dylib_file",
                                        "-dylinker_install_name",
                                        "-exported_symbols_list",
                                        "-fdebug-compilation-dir",
                                        "-filelist",
                                        "-force_load",
                                        "-framework",
                                        "-ftrapv-handler",
                                        "-iframework",
                                        "-iframeworkwithsysroot",
                                        "-image_base",
                                        "-imultilib",
                                        "-init",
                                        "-install_name",
                                        "-isystem-after",
                                        "-ivfsoverlay",
                                        "-iwithprefixbefore",
                                        "-iwithsysroot",
                                        "-fmodules-user-build-path",
                                        "-lazy_framework",
                                        "-lazy_library",
                                        "-meabi",
                                        "-mthread-model",
                                        "-multiply_defined",
                                        "-multiply_defined_unused",
                                        "-pagezero_size",
                                        "-read_only_relocs",
                                        "-reexport_framework",
                                        "-reexport_library",
                                        "-rpath",
                                        "-seg1addr",
                                        "-seg_addr_table",
                                        "-segs_read_only_addr",
                                        "-segs_read_write_addr",
                                        "-serialize-diagnostics",
                                        "--serialize-diagnostics",
                                        "-stdlib++-isystem",
                                        "-sub_library",
                                        "-sub_umbrella",
                                        "-umbrella",
                                        "-undefined",
                                        "-unexported_symbols_list",
                                        "-weak_framework",
                                        "-weak_library",
                                        "-working-directory",
                                        "-z",
                                        "--assert",
                                        "--config",
                                        "--define-macro",
                                        "--for-linker",
                                        "--force-link",
                                        "--imacros",
                                        "--include",
                                        "--include-directory",
                                        "--language",
                                        "--library-directory",
                                        "--output",
                                        "--prefix",
                                        "--std",
                                        "--undefine-macro"};

    bool found = driver::link_option_takes_value(a);
    for (const char *entry : ignored)
        found = found || !strcmp(a, entry);
    return found;
}

bool link_is_source(const char *a)
{
    static constexpr std::array extensions{".c",  ".S",  ".s",   ".i",   ".ii",
                                           ".cc", ".cp", ".cpp", ".cxx", ".c++",
                                           ".C",  ".sx", ".rs"};

    if (!strcmp(a, "-"))
        return true;
    const char *dot = strrchr(a, '.');
    if (!dot)
        return false;
    bool found =
        driver::has_module_suffix(a) || driver::has_module_file_suffix(a);
    for (const char *extension : extensions)
        found = found || !strcmp(dot, extension);
    return found;
}

/* no link: the option names another result than a program */
static bool stops_before_link(const char *a)
{
    static constexpr std::array exact{
        "-c",      "-S",     "-E",        "-fsyntax-only", "-M",
        "-MM",     "--cmp",  "--fix",     "-###",          "-dumpmachine",
        "--batch", "--lint", "-emit-pch", "--precompile"};
    static constexpr std::array prefixes{"--vcc-", "--explain", "-print-",
                                         "-fcxx-dump"};

    bool found = false;
    for (const char *option : exact)
        found = found || !strcmp(a, option);
    for (const char *prefix : prefixes)
        found = found || !strncmp(a, prefix, strlen(prefix));
    return found;
}

/* the arguments ask for a program (or a shared object) of at least one input;
   *TRIPLE is the target named last, null for the host */
bool link_requested(int argc, char **argv, const char **triple)
{
    bool inputs = false;

    *triple = nullptr;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (!strncmp(a, "--target=", 9)) {
            *triple = a + 9;
        } else if ((!strcmp(a, "-target") || !strcmp(a, "--target")) &&
                   i + 1 < argc) {
            *triple = argv[++i];
        } else if (driver::stops_before_link(a)) {
            return false;
        } else if (a[0] == '-' && a[1]) {
            if (!strncmp(a, "-x",
                         2)) { /* a header is precompiled, not linked */
                const char *language = a + 2;

                if (!a[2] && i + 1 < argc)
                    language = argv[i + 1];
                size_t n = strlen(language);
                if (n >= 7 && !strcmp(language + n - 7, "-header"))
                    return false;
            }
            if (driver::link_option_takes_value(a))
                i++;
        } else {
            inputs = true;
        }
    }
    return inputs;
}

} // namespace driver

} // extern "C++"
