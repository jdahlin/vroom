/*
 * unimplemented-options.cpp: clang's options that vcc takes, so that builds which pass them go on, but does not
 * implement, where the result is not what the user asked for: no checks, no profile, no file.  Each is a warning
 * (-Wunused-command-line-argument).  An option that changes nothing one can see (a tuning, a linker's name) is not
 * here, nor is one that vcc does not know.  An option that gets implemented leaves this file and README.md's table.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>

module driver;

import :internal;

extern "C++" {

namespace driver
{
namespace
{

enum class Applies : uint8_t { Everywhere, Arm64, C, WithoutLinkUnits };

struct UnimplementedOption {
    std::string_view spelling; /* alone, or with "=value" behind it */
    std::string_view off;      /* what takes it back, "" for nothing */
    const char *instead;       /* what happens */
    Applies applies = Applies::Everywhere;
};

static constexpr const char *no_coverage = "no coverage is recorded";
static constexpr const char *no_profile = "no profile is recorded";
static constexpr const char *profile_unused = "the profile is not used";

/* (-flto is first: link_units_wanted) */
static constexpr size_t link_time_option = 0;
static constexpr auto options = std::to_array<UnimplementedOption>({
    {.spelling = "-flto",
     .off = "-fno-lto",
     .instead = "nothing is optimized at link time",
     .applies = Applies::WithoutLinkUnits},
    {.spelling = "-fprofile-generate",
     .off = "-fno-profile-generate",
     .instead = no_profile},
    {.spelling = "-fprofile-instr-generate",
     .off = "-fno-profile-instr-generate",
     .instead = no_profile},
    {.spelling = "-fprofile-use",
     .off = "-fno-profile-use",
     .instead = profile_unused},
    {.spelling = "-fprofile-instr-use",
     .off = "-fno-profile-instr-use",
     .instead = profile_unused},
    {.spelling = "-fprofile-sample-use",
     .off = "-fno-profile-sample-use",
     .instead = profile_unused},
    {.spelling = "--coverage", .off = "", .instead = no_coverage},
    {.spelling = "-coverage", .off = "", .instead = no_coverage},
    {.spelling = "-fprofile-arcs",
     .off = "-fno-profile-arcs",
     .instead = no_coverage},
    {.spelling = "-ftest-coverage",
     .off = "-fno-test-coverage",
     .instead = no_coverage},
    {.spelling = "-fcoverage-mapping",
     .off = "-fno-coverage-mapping",
     .instead = no_coverage},
    {.spelling = "-pg", .off = "", .instead = "no calls are counted"},
    {.spelling = "-fxray-instrument",
     .off = "-fno-xray-instrument",
     .instead = "nothing is instrumented"},
    {.spelling = "-fopenmp",
     .off = "-fno-openmp",
     .instead = "OpenMP's pragmas are ignored"},
    {.spelling = "-ftrapv",
     .off = "-fwrapv",
     .instead = "signed overflow does not trap"},
    {.spelling = "-fstack-clash-protection",
     .off = "-fno-stack-clash-protection",
     .instead = "large frames are not probed"},
    {.spelling = "-ftrivial-auto-var-init=pattern",
     .off = "-ftrivial-auto-var-init=",
     .instead = "variables are left uninitialized"},
    {.spelling = "-fzero-call-used-regs",
     .off = "-fzero-call-used-regs=skip",
     .instead = "registers are not cleared"},
    {.spelling = "-mbranch-protection",
     .off = "-mbranch-protection=none",
     .instead = "branches are not protected",
     .applies = Applies::Arm64},
    {.spelling = "-fpatchable-function-entry",
     .off = "-fpatchable-function-entry=0",
     .instead = "no space is left at functions' entries",
     .applies = Applies::Arm64},
    {.spelling = "-fcommon",
     .off = "-fno-common",
     .instead = "tentative definitions are not common symbols",
     .applies = Applies::C},
    {.spelling = "-fsanitize-coverage",
     .off = "-fno-sanitize-coverage=",
     .instead = no_coverage},
    /* C's alone, as the attribute randomize_layout is */
    {.spelling = "-frandomize-layout-seed",
     .off = "",
     .instead = "structures keep the order they are written in",
     .applies = Applies::C},
    {.spelling = "-frandomize-layout-seed-file",
     .off = "",
     .instead = "structures keep the order they are written in",
     .applies = Applies::C},
    /* (C++ parses the attributes, and many a project of it asks for the
       analysis everywhere with -Werror) */
    {.spelling = "-Wthread-safety",
     .off = "-Wno-thread-safety",
     .instead = "no locks are checked",
     .applies = Applies::C},
    {.spelling = "-Wthread-safety-analysis",
     .off = "-Wno-thread-safety-analysis",
     .instead = "no locks are checked",
     .applies = Applies::C},
    {.spelling = "-gsplit-dwarf",
     .off = "-gno-split-dwarf",
     .instead = "the debug information stays in the object"},
    {.spelling = "-ftime-trace",
     .off = "-fno-time-trace",
     .instead = "no trace is written"},
    {.spelling = "-save-temps",
     .off = "",
     .instead = "no intermediate files are kept"},
    {.spelling = "-emit-llvm",
     .off = "",
     .instead = "there is no LLVM IR to write"},
});
static_assert(options.size() <= max_unimplemented_options);

/* -fsanitize='s names.  array-bounds is not here: it is implemented in part (warn_of_unchecked_bounds) */
static constexpr auto sanitizers = std::to_array<std::string_view>({
    "undefined",
    "address",
    "kernel-address",
    "hwaddress",
    "kernel-hwaddress",
    "memtag",
    "thread",
    "memory",
    "kernel-memory",
    "leak",
    "fuzzer",
    "fuzzer-no-link",
    "dataflow",
    "realtime",
    "type",
    "cfi",
    "kcfi",
    "safe-stack",
    "shadow-call-stack",
    "integer",
    "nullability",
    "implicit-conversion",
    "alignment",
    "bool",
    "builtin",
    "enum",
    "float-cast-overflow",
    "float-divide-by-zero",
    "function",
    "integer-divide-by-zero",
    "null",
    "object-size",
    "pointer-overflow",
    "shift",
    "signed-integer-overflow",
    "unsigned-integer-overflow",
    "vla-bound",
    "vptr",
    "alloc-token",
});
static_assert(sanitizers.size() <= 64);

bool is_spelling(std::string_view argument, std::string_view spelling)
{
    return argument.starts_with(spelling) &&
           (argument.size() == spelling.size() ||
            argument[spelling.size()] == '=');
}

void note_sanitizers(Job *job, std::string_view list, bool on)
{
    while (!list.empty()) {
        size_t length = list.find(',');
        std::string_view name = list.substr(0, length);
        if (name == "all" && !on)
            job->unimplemented_sanitizers = 0;
        for (size_t i = 0; i < sanitizers.size(); i++) {
            if (sanitizers[i] != name)
                continue;
            if (on)
                job->unimplemented_sanitizers |= uint64_t{1} << i;
            else
                job->unimplemented_sanitizers &= ~(uint64_t{1} << i);
        }
        if (length == std::string_view::npos)
            break;
        list.remove_prefix(length + 1);
    }
}

void report(pp::Context *p, const char *option, const char *instead)
{
    diag::Info at = {.what = "warning"};
    diag::warning_report(pp::diagnostics(p), "unused-command-line-argument",
                         true, nullptr, &at, "%s is not implemented yet: %s",
                         option, instead);
}

} // namespace

void unimplemented_option_note(Job *job, const char *argument)
{
    std::string_view a = argument;
    if (a.starts_with("-fsanitize=")) {
        note_sanitizers(job, a.substr(11), true);
        return;
    }
    if (a.starts_with("-fno-sanitize=")) {
        note_sanitizers(job, a.substr(14), false);
        return;
    }
    for (size_t i = 0; i < options.size(); i++) {
        const UnimplementedOption &option = options[i];
        bool prefix = option.off.ends_with('=') && a.starts_with(option.off);
        if (is_spelling(a, option.spelling) && a != option.off)
            job->unimplemented_options[i] = argument;
        else if (a == option.off || prefix)
            job->unimplemented_options[i] = nullptr;
    }
}

/* an object that vlink links as ELF */
static bool link_units_possible(const Job *job)
{
    return !job->darwin && !job->target_windows && !job->target_wasm;
}

bool link_units_wanted(const Job *job)
{
    static_assert(options[link_time_option].spelling == "-flto");
    return job->unimplemented_options[link_time_option] &&
           link_units_possible(job);
}

bool sanitizes_undefined(const Job *job)
{
    return (job->unimplemented_sanitizers & 1) != 0;
}

void unimplemented_options_report(const Job *job, pp::Context *p)
{
    if (job->rust || job->syntax_only_given || job->unused_arguments_quiet)
        return;
    for (size_t i = 0; i < options.size(); i++) {
        bool applies = true;
        if (options[i].applies == Applies::Arm64)
            applies = !job->target_x64;
        else if (options[i].applies == Applies::C)
            applies = !job->cxx;
        else if (options[i].applies == Applies::WithoutLinkUnits)
            applies = !link_units_possible(job);
        if (job->unimplemented_options[i] && applies)
            report(p, job->unimplemented_options[i], options[i].instead);
    }
    for (size_t i = 0; i < sanitizers.size(); i++) {
        if (!(job->unimplemented_sanitizers >> i & 1))
            continue;
        std::array<char, 64> option{};
        snprintf(option.data(), option.size(), "-fsanitize=%s",
                 sanitizers[i].data());
        bool bounds = !i && job->cxx && job->sanitize_array_bounds &&
                      job->sanitize_trap_array_bounds;
        report(p, option.data(),
               bounds ? "only array bounds are checked" : "nothing is checked");
    }
}

/* the same for an option of the link step, which has no diagnostics engine: what the command line makes of the
   group, the last one given wins.  false: it is an error */
bool unimplemented_link_option_report(int argc, char **argv, int errfd,
                                      const char *option, const char *instead)
{
    bool on = true, all_errors = false;
    int error = -1; /* of the group itself; -1: as all_errors */

    for (int i = 1; i < argc; i++) {
        std::string_view a = argv[i];
        if (a == "-w" || a == "-Qunused-arguments")
            return true;
        if (a == "-Werror")
            all_errors = true;
        else if (a == "-Wno-error")
            all_errors = false;
        else if (a == "-Wunused-command-line-argument")
            on = true;
        else if (a == "-Wno-unused-command-line-argument")
            on = false;
        else if (a == "-Werror=unused-command-line-argument") {
            on = true;
            error = 1;
        } else if (a == "-Wno-error=unused-command-line-argument")
            error = 0;
    }
    if (!on)
        return true;
    bool is_error = error > 0 || (error < 0 && all_errors);
    const char *severity = "warning", *promoted = "";
    if (is_error) {
        severity = "error";
        promoted = "-Werror,";
    }
    dprintf(errfd,
            "vcc: %s: %s is not implemented yet: %s "
            "[%s-Wunused-command-line-argument]\n",
            severity, option, instead, promoted);
    return !is_error;
}

} // namespace driver

} // extern "C++"
