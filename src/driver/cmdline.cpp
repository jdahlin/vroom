/*
 * cmdline.cpp: parse a clang-compatible command line into driver::Job.
 *
 * Options are grouped by domain (modes, preprocessor, PCH, language,
 * diagnostics, math/FP, target, debug, codegen, input files).  Unknown
 * options are ignored (kbuild and build systems pass many clang-only flags);
 * unsupported or invalid values set job->status and return 1.
 */
#include <array>
#include "common/attributes.h"
#include "common/cmdlib.h"
#include "driver-internal.h"

namespace driver
{

namespace
{

enum class Match {
    No,
    Handled,
    Error,
};

/* Match either `flag` followed by the next argv, or `flagVALUE` joined. */
const char *match_option_value(const char *a, const char *flag, int &i,
                               int argc, char **argv)
{
    if (!strcmp(a, flag))
        return i + 1 < argc ? argv[++i] : "";
    size_t n = strlen(flag);
    if (!strncmp(a, flag, n))
        return a + n;
    return nullptr;
}

bool has_cxx_suffix(const char *path)
{
    static constexpr auto cxx_sfx = std::to_array<const char *const>(
        {".cpp", ".cp", ".cc", ".cxx", ".c++", ".C", ".hpp", ".hh", ".hxx",
         ".ii"});
    size_t l = strlen(path);
    for (const auto *entry : cxx_sfx) {
        size_t n = strlen(entry);
        if (l > n && !strcmp(path + l - n, entry))
            return true;
    }
    return false;
}

/* An input file by its suffix, as clang's driver. */
bool input_is_source(const char *a)
{
    static constexpr auto sfx = std::to_array<const char *const>(
        {".c", ".h", ".i", ".S", ".s", ".sx", ".dts", ".cp", ".cpp", ".cc",
         ".cxx", ".c++", ".C", ".hpp", ".hh", ".hxx", ".ii"});
    size_t l = strlen(a);
    for (const auto *entry : sfx) {
        size_t n = strlen(entry);
        if (l > n && !strcmp(a + l - n, entry))
            return true;
    }
    return false;
}

#if defined(__x86_64__) && defined(__linux__)
/* --target=ARCH-VENDOR-linux-gnu: glibc Linux, not gnux32 or an eabi */
bool is_linux_gnu_triple(const char *target)
{
    const char *os = strstr(target, "-linux-gnu");
    return os && !os[strlen("-linux-gnu")];
}
#endif

/* Options the C++ front end reads itself (frontend/cplusplus/driver/compile.cpp);
   the driver may also handle them. */
bool is_cxx_argument(const char *a)
{
    static constexpr auto exact = std::to_array<const char *const>({
        "-w",
        "-pedantic",
        "--pedantic",
        "-pedantic-errors",
        "--pedantic-errors",
        "-fms-extensions",
        "-fms-compatibility",
        "-fchar8_t",
        "-fno-char8_t",
        "-trigraphs",
        "-ftrigraphs",
        "-fno-trigraphs",
        "-fdollars-in-identifiers",
        "-fno-dollars-in-identifiers",
        "-fno-operator-names",
        "-fblocks",
        "-fno-blocks",
        "-fenable-matrix",
        "-fdeclspec",
        "-fno-declspec",
    });
    for (const auto *entry : exact)
        if (!strcmp(a, entry))
            return true;
    return (a[0] == '-' && a[1] == 'W' && a[2] && a[3] != ',') ||
           !strncmp(a, "-fcxx-", 6) ||
           !strncmp(a, "-fsanitize-address-field-padding=", 33);
}

/* GCC-only options that clang 23 rejects: rejected here too so configure and
   kbuild cc-option probes match clang. */
bool is_rejected_gcc_only_option(const char *a)
{
    static constexpr auto gcconly = std::to_array<const char *const>({
        "--param",
        "-fdiagnostics-show-context",
        "-falign-jumps",
        "-finline-stringops",
        "-fno-allow-store-data-races",
        "-fallow-store-data-races",
        "-fzero-init-padding-bits",
        "-fmin-function-alignment",
        "-mnop-mcount",
        "-mrecord-mcount",
        "-fconserve-stack",
        "-fno-var-tracking-assignments",
        "-mpreferred-stack-boundary",
        "-mindirect-branch=",
        "-mindirect-branch-register",
    });
    for (const auto *entry : gcconly) {
        size_t n = strlen(entry);
        if (!strncmp(a, entry, n) &&
            (!a[n] || a[n] == '=' || entry[n - 1] == '='))
            return true;
    }
    return false;
}

Match parse_mode_option(Job *job, const char *a, int &i, int argc, char **argv)
{
    if (!strcmp(a, "--cmp") && i + 1 < argc) {
        job->compare_file = argv[++i];
        return Match::Handled;
    }
    if (!strcmp(a, "-E")) {
        job->preprocess_explicit = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fsyntax-only")) {
        job->syntax_only = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-S")) {
        job->syntax_only = 1;
        job->emit_assembly = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-c")) {
        job->object_mode = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-o") && i + 1 < argc) {
        job->output_file = argv[++i];
        return Match::Handled;
    }
    if (!strcmp(a, "-v")) {
        job->verbose = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-Wl,--version")) {
        job->linker_version = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "--version")) {
        job->version = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "--vcc-layout-checks")) {
        job->syntax_only = 1;
        job->layout_checks = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "--lint")) {
        job->syntax_only = 1;
        job->lint = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "--vcc-tokhash")) {
        job->token_hash = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "--vcc-tokcount")) {
        job->token_hash = 1;
        job->token_count_only = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "--vcc-cmp-nocache")) {
        job->compare_no_cache = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fvcc-time")) {
        job->report_time = 1;
        return Match::Handled;
    }
    if (!strncmp(a, "-fvcc-threads=", 14)) {
        job->codegen_threads = atoi(a + 14);
        return Match::Handled;
    }
    if (!strcmp(a, "-x") && i + 1 < argc) {
        const char *lang = argv[++i];
        job->asm_mode = !strcmp(lang, "assembler-with-cpp");
        job->pch_build = job->pch_emit || !strcmp(lang, "c-header") ||
                         !strcmp(lang, "c++-header");
        if (!strcmp(lang, "c++") || !strcmp(lang, "c++-header") ||
            !strcmp(lang, "c++-cpp-output")) {
            if (!job->cxx)
                job->cxx = -1;
        } else if (strcmp(lang, "none")) {
            if (!job->cxx_given)
                job->cxx = 0;
        }
        job->raw_assembler = !strcmp(lang, "assembler") ? 1 : 0;
        job->language_given = strcmp(lang, "none") != 0;
        return Match::Handled;
    }
    return Match::No;
}

Match parse_preprocessor_option(Job *job, const char *a, int &i, int argc,
                                char **argv)
{
    if (!strcmp(a, "-dM")) {
        job->dump_macros = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-dD")) {
        job->dump_defines = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-H")) {
        job->show_includes = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-C")) {
        job->comments = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-P")) {
        job->no_line_markers = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-CC") || !strcmp(a, "-traditional-cpp") ||
        !strcmp(a, "-traditional")) {
        dprintf(job->errfd, "vcc: error: %s is not supported\n", a);
        job->status = 2;
        return Match::Error;
    }
    if (!strncmp(a, "-Wp,-MMD,", 9) || !strncmp(a, "-Wp,-MD,", 8)) {
        job->dependency_file_mode = (a[6] == 'M') ? 2 : 1;
        job->depfile = strchr(a + 4, ',') + 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-MD") || !strcmp(a, "-MMD")) {
        job->dependency_file_mode = (a[2] == 'M') ? 2 : 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-M") || !strcmp(a, "-MM")) {
        job->dependency_print_mode = (a[2] == 'M') ? 2 : 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-MP")) {
        job->dependency_phony = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-MF") && i + 1 < argc) {
        job->depfile = argv[++i];
        return Match::Handled;
    }
    if ((!strcmp(a, "-MT") || !strcmp(a, "-MQ")) && i + 1 < argc) {
        static thread_local char q[4096];
        const char *t = argv[++i];
        size_t k = job->dependency_target ? strlen(q) : 0;
        if (k && k + 1 < sizeof(q))
            q[k++] = ' ';
        for (; *t && k + 3 < sizeof(q); t++) {
            if (a[2] == 'Q' && *t == '$')
                q[k++] = '$';
            else if (a[2] == 'Q' && (*t == ' ' || *t == '\t' || *t == '#'))
                q[k++] = '\\';
            q[k++] = *t;
        }
        q[k] = 0;
        job->dependency_target = q;
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "-iquote", i, argc, argv)) {
        job->quote_directories[job->quote_count++] = v;
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "-isystem", i, argc, argv)) {
        job->system_directories[job->system_count++] = v;
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "-idirafter", i, argc, argv)) {
        job->after_directories[job->after_count++] = v;
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "--embed-dir=", i, argc, argv)) {
        if (job->embed_count < 64)
            job->embed_directories[job->embed_count++] = v;
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "-imacros", i, argc, argv)) {
        driver::buffer_append_string(&job->include_macros_text,
                                     "#__include_macros \"");
        driver::buffer_append_string(&job->include_macros_text, v);
        driver::buffer_append_string(&job->include_macros_text, "\"\n##\n");
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "-include", i, argc, argv)) {
        if (!job->include_file_count) {
            job->include_first = v;
        } else if (job->include_file_count < 17) {
            job->include_later[static_cast<size_t>(job->include_file_count -
                                                   1)] = v;
        }
        job->include_file_count++;
        driver::buffer_append_string(&job->include_text, "#include \"");
        driver::buffer_append_string(&job->include_text, v);
        driver::buffer_append_string(&job->include_text, "\"\n");
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "-I", i, argc, argv)) {
        job->include_directories[job->include_count++] = v;
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "-D", i, argc, argv)) {
        if (!strncmp(v, "__KERNEL__", 10) && (!v[10] || v[10] == '='))
            job->vcc_kernel = 1;
        driver::buffer_append_define(&job->command_line_defines, v);
        return Match::Handled;
    }
    if (const char *v = match_option_value(a, "-U", i, argc, argv)) {
        driver::buffer_append_string(&job->command_line_defines, "#undef ");
        driver::buffer_append_string(&job->command_line_defines, v);
        driver::buffer_append_string(&job->command_line_defines, "\n");
        return Match::Handled;
    }
    if (!strncmp(a, "-fmacro-prefix-map=", 19)) {
        snprintf(job->prefix_map_buffer, sizeof(job->prefix_map_buffer), "%s",
                 a + 19);
        job->prefix_map = job->prefix_map_buffer;
        return Match::Handled;
    }
    if (!strcmp(a, "-nostdinc")) {
        job->no_standard_includes = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-nobuiltininc")) {
        job->no_builtin_includes = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-undef")) {
        job->undefine_predefined = 1;
        return Match::Handled;
    }
    return Match::No;
}

Match parse_pch_option(Job *job, const char *a, int &i, int argc, char **argv)
{
    if (!strcmp(a, "-include-pch") && i + 1 < argc) {
        job->pch_path = argv[++i];
        return Match::Handled;
    }
    if (!strcmp(a, "-emit-pch")) {
        job->pch_emit = 1;
        job->pch_build = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-ignore-pch")) {
        job->pch_ignore = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fpch-validate-input-files-content")) {
        job->pch_content = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-validate-pch")) {
        job->pch_no_validate = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fpch-codegen") || !strcmp(a, "-fpch-debuginfo") ||
        !strcmp(a, "-fno-pch-codegen") || !strcmp(a, "-fno-pch-debuginfo") ||
        !strcmp(a, "-building-pch-with-obj") ||
        !strcmp(a, "-fpch-instantiate-templates") ||
        !strcmp(a, "-fno-pch-timestamp"))
        return Match::Handled;
    return Match::No;
}

Match parse_standard_option(Job *job, const char *a)
{
    if (strncmp(a, "-std=", 5))
        return Match::No;

    const char *val = a + 5;
    if (!strncmp(val, "c++", 3) || !strncmp(val, "gnu++", 5)) {
        static constexpr struct {
            const char *s;
            int v;
        } cxx_stds[] = {
            {"98", 98}, {"03", 98}, {"11", 11}, {"0x", 11}, {"14", 14},
            {"1y", 14}, {"17", 17}, {"1z", 17}, {"20", 20}, {"2a", 20},
            {"23", 23}, {"2b", 23}, {"26", 26}, {"2c", 26},
        };
        const char *ver = val + (val[0] == 'g' ? 5 : 3);
        for (const auto &entry : cxx_stds) {
            if (!strcmp(ver, entry.s)) {
                job->cxx = entry.v;
                job->cxx_given = 1;
                job->strict_standard = val[0] != 'g';
                return Match::Handled;
            }
        }
        dprintf(job->errfd, "error: invalid value '%s' in '%s'\n", val, a);
        job->status = 1;
        return Match::Error;
    }

    static constexpr struct {
        const char *s;
        int v;
        const char *ver;
    } c_stds[] = {
        {"c89", 89, nullptr},          {"c90", 89, nullptr},
        {"iso9899:1990", 89, nullptr}, {"iso9899:199409", 89, "199409L"},
        {"gnu89", 89, nullptr},        {"gnu90", 89, nullptr},
        {"c99", 99, nullptr},          {"iso9899:1999", 99, nullptr},
        {"c9x", 99, nullptr},          {"iso9899:199x", 99, nullptr},
        {"gnu99", 99, nullptr},        {"gnu9x", 99, nullptr},
        {"c11", 11, nullptr},          {"iso9899:2011", 11, nullptr},
        {"c1x", 11, nullptr},          {"iso9899:201x", 11, nullptr},
        {"gnu11", 11, nullptr},        {"gnu1x", 11, nullptr},
        {"c17", 17, nullptr},          {"iso9899:2017", 17, nullptr},
        {"c18", 17, nullptr},          {"iso9899:2018", 17, nullptr},
        {"gnu17", 17, nullptr},        {"gnu18", 17, nullptr},
        {"c23", 23, nullptr},          {"iso9899:2024", 23, nullptr},
        {"c2x", 23, nullptr},          {"gnu23", 23, nullptr},
        {"gnu2x", 23, nullptr},        {"c2y", 23, "202400L"},
        {"gnu2y", 23, "202400L"},
    };
    for (const auto &entry : c_stds) {
        if (!strcmp(val, entry.s)) {
            job->standard = entry.v;
            job->standard_version = entry.ver;
            job->strict_standard = strncmp(val, "gnu", 3) != 0;
            return Match::Handled;
        }
    }
    dprintf(job->errfd, "error: invalid value '%s' in '%s'\n", val, a);
    job->status = 1;
    return Match::Error;
}

Match parse_language_option(Job *job, const char *a)
{
    if (Match m = parse_standard_option(job, a); m != Match::No)
        return m;
    if (!strcmp(a, "-ansi")) {
        job->standard = 89;
        job->strict_standard = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-trigraphs") || !strcmp(a, "-ftrigraphs")) {
        job->trigraphs = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-trigraphs")) {
        job->trigraphs = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fgnu89-inline")) {
        job->gnu89_inline = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-gnu89-inline")) {
        job->gnu89_inline = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fvcc-kernel")) {
        job->vcc_kernel = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fms-anonymous-structs") || !strcmp(a, "-fms-extensions")) {
        job->ms_anonymous_structs = 1;
        return Match::Handled;
    }
    if (!strncmp(a, "-fstrict-flex-arrays=", 21)) {
        if (a[21] < '0' || a[21] > '3' || a[22]) {
            dprintf(job->errfd,
                    "vcc: error: invalid argument '%s' to "
                    "-fstrict-flex-arrays=\n",
                    a + 21);
            job->status = 2;
            return Match::Error;
        }
        job->strict_flex_arrays = a[21] - '0';
        return Match::Handled;
    }
    if (!strcmp(a, "-fshort-wchar")) {
        job->short_wchar = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-funsigned-char") || !strcmp(a, "-fno-signed-char")) {
        job->unsigned_char = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fsigned-char") || !strcmp(a, "-fno-unsigned-char")) {
        job->unsigned_char = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-pthread")) {
        job->math_flags |= 8;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-exceptions") || !strcmp(a, "-fno-cxx-exceptions")) {
        job->no_exceptions = 1;
        if (!strcmp(a, "-fno-exceptions"))
            job->c_exceptions = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fexceptions") || !strcmp(a, "-fcxx-exceptions")) {
        job->no_exceptions = 0;
        if (!strcmp(a, "-fexceptions"))
            job->c_exceptions = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-rtti")) {
        job->no_rtti = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-frtti")) {
        job->no_rtti = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-stdlib=libc++")) {
        job->cxx_libcxx = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-stdlib=libstdc++") || !strcmp(a, "-stdlib=platform")) {
        job->cxx_libcxx = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-nostdinc++")) {
        job->no_standard_cxx_includes = 1;
        return Match::Handled;
    }
    return Match::No;
}

Match parse_math_option(Job *job, const char *a)
{
    if (!strncmp(a, "-ffp-contract=", 14)) {
        job->no_fp_contract = !strcmp(a + 14, "off");
        return Match::Handled;
    }
    if (!strcmp(a, "-ffast-math")) {
        job->fast_math = 1;
        job->math_flags = (job->math_flags | 39) & ~16;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-fast-math")) {
        job->fast_math = 0;
        job->math_flags &= 8;
        return Match::Handled;
    }
    if (!strcmp(a, "-ffinite-math-only")) {
        job->math_flags |= 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-finite-math-only")) {
        job->math_flags &= ~5;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-math-errno")) {
        job->math_flags = (job->math_flags | 2) & ~16;
        return Match::Handled;
    }
    if (!strcmp(a, "-fmath-errno")) {
        job->math_flags = (job->math_flags & ~6) | 16;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-unsafe-math-optimizations") ||
        !strcmp(a, "-frounding-math") || !strcmp(a, "-fsigned-zeros") ||
        !strcmp(a, "-ftrapping-math") || !strcmp(a, "-fsignaling-nans") ||
        !strcmp(a, "-fno-approx-func") || !strcmp(a, "-fno-reciprocal-math") ||
        !strcmp(a, "-fno-associative-math") || !strcmp(a, "-fhonor-infinities") ||
        !strcmp(a, "-fhonor-nans") || !strcmp(a, "-ffp-model=strict") ||
        !strcmp(a, "-ffp-model=precise")) {
        job->fast_math = 0;
        return Match::Handled;
    }
    return Match::No;
}

Match parse_diagnostic_option(Job *job, const char *a, int argc)
{
    if (!strcmp(a, "-fcolor-diagnostics") ||
        !strcmp(a, "-fdiagnostics-color") ||
        !strcmp(a, "-fdiagnostics-color=always")) {
        job->diagnostic_color = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-color-diagnostics") ||
        !strcmp(a, "-fno-diagnostics-color") ||
        !strcmp(a, "-fdiagnostics-color=never")) {
        job->diagnostic_color = -1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fdiagnostics-color=auto")) {
        job->diagnostic_color = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-caret-diagnostics")) {
        job->no_caret = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fcaret-diagnostics")) {
        job->no_caret = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fdiagnostics-show-id")) {
        job->show_diagnostic_id = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-diagnostics-show-id")) {
        job->show_diagnostic_id = 0;
        return Match::Handled;
    }
    if (!strncmp(a, "-fdiagnostics-format=", 21)) {
        const char *f = a + 21;
        if (!strcmp(f, "json"))
            job->diagnostic_format = pp::DiagFormatJson;
        else if (!strcmp(f, "sarif"))
            job->diagnostic_format = pp::DiagFormatSarif;
        else
            job->diagnostic_format = pp::DiagFormatText;
        return Match::Handled;
    }
    if (!strncmp(a, "-fdiagnostics-add-output=sarif:file=", 36)) {
        job->pp_options.sarif_file = a + 36;
        return Match::Handled;
    }
    if (!strncmp(a, "-fdiagnostics-add-output=html:file=", 35)) {
        job->pp_options.html_file = a + 35;
        return Match::Handled;
    }
    if (!strncmp(a, "-fdiagnostics-style=", 20)) {
        const char *f = a + 20;
        if (!strcmp(f, "clang"))
            job->diagnostic_style = pp::DiagStyleClang;
        else if (!strcmp(f, "narrated"))
            job->diagnostic_style = pp::DiagStyleNarrated;
        else
            job->diagnostic_style = pp::DiagStyleVcc;
        if (job->diagnostic_style == pp::DiagStyleVcc && strcmp(f, "vcc"))
            job->bad_value_option = a;
        return Match::Handled;
    }
    if (!strncmp(a, "-fdiagnostics-text-art-charset=", 31)) {
        const char *f = a + 31;
        job->diagnostic_unicode = !strcmp(f, "unicode") || !strcmp(f, "emoji");
        if (!job->diagnostic_unicode && strcmp(f, "ascii") && strcmp(f, "none"))
            job->bad_value_option = a;
        return Match::Handled;
    }
    if (!strcmp(a, "-fdiagnostics-parseable-fixits")) {
        job->pp_options.diag_parseable = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-diagnostics-parseable-fixits")) {
        job->pp_options.diag_parseable = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fdiagnostics-generate-patch")) {
        job->pp_options.diag_patch = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "--fix")) {
        job->pp_options.fix_apply = 1;
        return Match::Handled;
    }
    if (!strncmp(a, "-fspell-checking-limit=", 23)) {
        job->spell_checking_limit = atoi(a + 23);
        if (!job->spell_checking_limit)
            job->spell_checking_limit = -1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-spell-checking")) {
        job->spell_checking_limit = -2;
        return Match::Handled;
    }
    if (!strncmp(a, "-ferror-limit=", 14)) {
        job->error_limit = atoi(a + 14);
        if (!job->error_limit)
            job->error_limit = -1;
        return Match::Handled;
    }
    if (!strncmp(a, "-fmacro-backtrace-limit=", 24)) {
        job->macro_backtrace_limit = atoi(a + 24);
        if (!job->macro_backtrace_limit)
            job->macro_backtrace_limit = -1;
        return Match::Handled;
    }
    if ((a[1] == 'W' && a[2] && a[3] != ',') || !strcmp(a, "-w") ||
        strstr(a, "-pedantic") == a + (a[1] == '-')) {
        if (!job->warning_arguments)
            job->warning_arguments = static_cast<const char **>(
                calloc(static_cast<size_t>(argc) * 2 + 1,
                       sizeof(*job->warning_arguments)));
        if (!strcmp(a, "-pedantic") || !strcmp(a, "--pedantic")) {
            job->warning_arguments[job->warning_argument_count++] =
                "-Wpedantic";
        } else if (!strcmp(a, "-pedantic-errors") ||
                   !strcmp(a, "--pedantic-errors")) {
            job->warning_arguments[job->warning_argument_count++] =
                "-Wpedantic";
            job->warning_arguments[job->warning_argument_count++] =
                "-Werror=pedantic";
        } else if (a[1] == 'W' || a[1] == 'w') {
            job->warning_arguments[job->warning_argument_count++] = a;
        }

        if (!strcmp(a, "-Wno-implicit-int") ||
            !strcmp(a, "-Wno-error=implicit-int")) {
            job->allow_implicit_int = 1;
            return Match::Handled;
        }
        if (!strcmp(a, "-Wno-implicit-function-declaration") ||
            !strcmp(a, "-Wno-error=implicit-function-declaration")) {
            job->allow_implicit_function = 1;
            return Match::Handled;
        }
        if (!strncmp(a, "-Wno-", 5)) {
            const char *f = a + 5;
            if (!strncmp(f, "error=", 6))
                f += 6;
            if (!strcmp(f, "int-conversion"))
                job->conversion_warning_flags |= 1;
            else if (!strcmp(f, "incompatible-pointer-types"))
                job->conversion_warning_flags |= 2 | 4;
            else if (!strcmp(f, "incompatible-function-pointer-types"))
                job->conversion_warning_flags |= 4;
        }
        return Match::Handled;
    }
    return Match::No;
}

Match parse_target_option(Job *job, const char *a, int &i, int argc,
                          char **argv)
{
    if (!strncmp(a, "--target=", 9) || !strcmp(a, "-target")) {
        const char *triple = nullptr;
        if (a[1] == '-') {
            triple = a + 9;
        } else if (i + 1 < argc) {
            triple = argv[++i];
        } else {
            dprintf(job->errfd, "vcc: error: missing argument to '-target'\n");
            job->status = 1;
            return Match::Error;
        }
        job->target_name = triple;
        if (strstr(triple, "wasm")) {
            dprintf(job->errfd, "vcc: error: unsupported target '%s'\n",
                    triple);
            job->status = 1;
            return Match::Error;
        }
        job->darwin = strstr(triple, "darwin") || strstr(triple, "apple");
        job->target_x64 = !job->darwin && strstr(triple, "x86_64");
        job->target_win64 = job->target_x64 && (strstr(triple, "mingw32") ||
                                                strstr(triple, "windows") ||
                                                strstr(triple, "win32"));
        if (strstr(triple, "msvc") && !job->target_win64) {
            dprintf(job->errfd, "vcc: error: unsupported target '%s'\n",
                    triple);
            job->status = 1;
            return Match::Error;
        }
        job->target_msvc = job->target_win64 && strstr(triple, "msvc");
        job->hosted = 0;
#if defined(__x86_64__) && defined(__linux__)
        if (job->target_x64 && is_linux_gnu_triple(triple))
            job->hosted = 1;
#endif
        const char *m = strstr(triple, "-macos");
        if (m && m[6] >= '0' && m[6] <= '9') {
            job->macos_minimum_version = m + 6;
            job->macos_minimum_source = 2;
        }
        return Match::Handled;
    }
    if (!strncmp(a, "-mmacosx-version-min=", 21) ||
        !strncmp(a, "-mmacos-version-min=", 20)) {
        if (job->macos_minimum_source < 2) {
            job->macos_minimum_version = strchr(a, '=') + 1;
            job->macos_minimum_source = 1;
        }
        return Match::Handled;
    }
    if (const char *v = common::cmdlib_value("-resource-dir", argc, argv, &i)) {
        job->resource_dir = v;
        return Match::Handled;
    }
    if (const char *v = common::cmdlib_value("--sysroot", argc, argv, &i)) {
        job->sysroot = v;
        return Match::Handled;
    }
    if (!strcmp(a, "-mms-bitfields")) {
        job->ms_bitfields = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mno-ms-bitfields")) {
        job->ms_bitfields = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-municode")) {
        job->unicode = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mllvm") && i + 1 < argc) {
        i++;
        return Match::Handled;
    }
    if (!strcmp(a, "-mstrict-align")) {
        job->strict_align = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mgeneral-regs-only")) {
        job->general_regs_only = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mno-red-zone")) {
        job->no_red_zone = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mred-zone")) {
        job->no_red_zone = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-mno-sse")) {
        job->no_sse = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-msse")) {
        job->no_sse = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-mno-sse2")) {
        job->no_sse2 = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-msse2")) {
        job->no_sse2 = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-mno-mmx")) {
        job->no_mmx = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mmmx")) {
        job->no_mmx = 0;
        return Match::Handled;
    }
    if (!strncmp(a, "-march=", 7) &&
        driver::target_lse_detect(a + 7, false) >= 0) {
        job->march_has_lse = driver::target_lse_detect(a + 7, false);
        return Match::Handled;
    }
    if (!strncmp(a, "-mcpu=", 6) &&
        driver::target_lse_detect(a + 6, true) >= 0) {
        job->mcpu_has_lse = driver::target_lse_detect(a + 6, true);
        return Match::Handled;
    }
    if (!strcmp(a, "-mcmodel=tiny")) {
        job->code_model_tiny = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mfunction-return=thunk-extern")) {
        job->x64_hardening_flags |= 2;
        return Match::Handled;
    }
    if (!strcmp(a, "-mfunction-return=keep")) {
        job->x64_hardening_flags &= ~2;
        return Match::Handled;
    }
    if (!strcmp(a, "-mretpoline-external-thunk")) {
        job->x64_hardening_flags |= 4;
        return Match::Handled;
    }
    if (!strcmp(a, "-mindirect-branch-cs-prefix")) {
        job->x64_hardening_flags |= 8;
        return Match::Handled;
    }
    if (!strcmp(a, "-mstack-protector-guard-reg=gs")) {
        job->stack_protector_guard_gs = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mstack-protector-guard-reg=fs")) {
        job->stack_protector_guard_gs = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-mstack-protector-guard=sysreg")) {
        job->stack_protector_guard_sysreg = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-mstack-protector-guard=global")) {
        job->stack_protector_guard_sysreg = 0;
        return Match::Handled;
    }
    if (!strncmp(a, "-mstack-protector-guard-offset=", 31)) {
        job->stack_protector_guard_offset = atoi(a + 31);
        return Match::Handled;
    }
    if (!strncmp(a, "-mstack-protector-guard-reg=", 28) &&
        strcmp(a + 28, "gs") && strcmp(a + 28, "fs")) {
        job->stack_protector_guard_register = a + 28;
        return Match::Handled;
    }
    if (!strncmp(a, "-mstack-protector-guard-symbol=", 31)) {
        job->stack_protector_guard_symbol = a + 31;
        return Match::Handled;
    }
    return Match::No;
}

Match parse_debug_option(Job *job, const char *a, int &i, int argc, char **argv)
{
    if (!strcmp(a, "-g") || !strcmp(a, "-g1") || !strcmp(a, "-g2") ||
        !strcmp(a, "-g3") || !strncmp(a, "-ggdb", 5) ||
        !strncmp(a, "-gdwarf", 7) || !strcmp(a, "-gline-tables-only") ||
        !strcmp(a, "-glldb") || !strcmp(a, "-gfull")) {
        job->debug = 1;
        if (!strncmp(a, "-gdwarf-", 8) && a[8] >= '2' && a[8] <= '5' && !a[9])
            job->dwarf_version = a[8] - '0';
        return Match::Handled;
    }
    if (!strcmp(a, "-g0")) {
        job->debug = 0;
        return Match::Handled;
    }
    if (!strncmp(a, "-fdebug-compilation-dir=", 24)) {
        job->debug_compilation_dir = a + 24;
        return Match::Handled;
    }
    if (!strcmp(a, "-dwarf-debug-producer") && i + 1 < argc) {
        job->dwarf_producer = argv[++i];
        return Match::Handled;
    }
    return Match::No;
}

Match parse_codegen_option(Job *job, const char *a)
{
    if (!strncmp(a, "-O", 2)) {
        job->optimization_level = driver::optimization_level(a + 2);
        job->optimize = job->optimization_level ? 2 : 0;
        job->optimize_size = !strcmp(a, "-Os") || !strcmp(a, "-Oz");
        job->optimize_minimum_size = !strcmp(a, "-Oz");
        return Match::Handled;
    }
    if (driver::optimization_option(job, a))
        return Match::Handled;
    if (!strcmp(a, "-fpie")) {
        job->pie = 1;
        job->pic = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fPIE")) {
        job->pie = 2;
        job->pic = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fpic")) {
        job->pic = 1;
        job->pie = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fPIC")) {
        job->pic = 2;
        job->pie = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-PIE") || !strcmp(a, "-fno-pie")) {
        job->pie = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-PIC") || !strcmp(a, "-fno-pic")) {
        job->pic = 0;
        job->pie = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-ffunction-sections")) {
        job->function_data_sections |= 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-function-sections")) {
        job->function_data_sections &= ~1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fdata-sections")) {
        job->function_data_sections |= 2;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-data-sections")) {
        job->function_data_sections &= ~2;
        return Match::Handled;
    }
    if (!strncmp(a, "-ftls-model=", 12)) {
        if (!(job->tls_model = cc::tls_model_parse(a + 12))) {
            dprintf(job->errfd, "vcc: error: invalid value '%s' in '%s'\n",
                    a + 12, a);
            job->status = 1;
            return Match::Error;
        }
        return Match::Handled;
    }
    if (!strncmp(a, "-fvisibility=", 13)) {
        const char *value = a + 13;
        if (!strcmp(value, "default")) {
            job->default_visibility = obj::StvDefault;
        } else if (!strcmp(value, "hidden") || !strcmp(value, "internal")) {
            job->default_visibility = obj::StvHidden;
        } else if (!strcmp(value, "protected")) {
            job->default_visibility = obj::StvProtected;
        } else {
            dprintf(job->errfd, "vcc: error: invalid value '%s' in '%s'\n",
                    value, a);
            job->status = 1;
            return Match::Error;
        }
        return Match::Handled;
    }
    if (!strcmp(a, "-fvisibility-inlines-hidden")) {
        job->inlines_hidden = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-visibility-inlines-hidden")) {
        job->inlines_hidden = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-ffreestanding")) {
        job->freestanding = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-builtin")) {
        job->no_builtin = 1;
        return Match::Handled;
    }
    if (!strncmp(a, "-fno-builtin-", 13)) {
        cc::builtin_disable(job->disabled_builtins, a + 13);
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-jump-tables")) {
        job->no_jump_tables = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fjump-tables")) {
        job->no_jump_tables = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-finstrument-functions")) {
        job->instrument_functions = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fomit-frame-pointer")) {
        job->omit_frame_pointer = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-omit-frame-pointer")) {
        job->omit_frame_pointer = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-foptimize-sibling-calls")) {
        job->sibling_calls = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-optimize-sibling-calls")) {
        job->sibling_calls = -1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fasynchronous-unwind-tables")) {
        job->cfi = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-asynchronous-unwind-tables")) {
        job->cfi = 0;
        return Match::Handled;
    }
    if (a[0] == '-' && a[1] == 'f' &&
        !strcmp(a + (a[2] == 'n' ? 5 : 2), "unwind-tables")) {
        job->unwind_tables = a[2] != 'n';
        return Match::Handled;
    }
    if (!strcmp(a, "-fwrapv") || !strcmp(a, "-fno-strict-overflow")) {
        job->wrapv = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-wrapv") || !strcmp(a, "-fstrict-overflow")) {
        job->wrapv = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-ffinite-loops")) {
        job->finite_loops = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-finite-loops")) {
        job->finite_loops = -1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fcf-protection=branch") ||
        !strcmp(a, "-fcf-protection=full") || !strcmp(a, "-fcf-protection")) {
        job->x64_hardening_flags |= 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fcf-protection=none") ||
        !strcmp(a, "-fcf-protection=return")) {
        job->x64_hardening_flags &= ~1;
        return Match::Handled;
    }
    if (!strncmp(a, "-fpatchable-function-entry=", 27)) {
        job->patchable_entry_count = atoi(a + 27);
        const char *comma = strchr(a + 27, ',');
        job->patchable_entry_before = comma ? atoi(comma + 1) : 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-fstack-protector")) {
        job->stack_protector = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-fstack-protector-strong")) {
        job->stack_protector = 2;
        return Match::Handled;
    }
    if (!strcmp(a, "-fstack-protector-all")) {
        job->stack_protector = 3;
        return Match::Handled;
    }
    if (!strcmp(a, "-fno-stack-protector")) {
        job->stack_protector = 0;
        return Match::Handled;
    }
    if (!strcmp(a, "-ftrivial-auto-var-init=zero")) {
        job->auto_variables_zero = 1;
        return Match::Handled;
    }
    if (!strcmp(a, "-ftrivial-auto-var-init=uninitialized")) {
        job->auto_variables_zero = 0;
        return Match::Handled;
    }
    return Match::No;
}

void parse_input_file(Job *job, const char *a)
{
    if (!strcmp(a, "-")) {
        job->main_file = a;
        return;
    }
    if (a[0] == '-' || !a[0] || (!job->language_given && !input_is_source(a)))
        return;

    size_t l = strlen(a);
    job->main_file = a;
    if ((l > 2 && !strcmp(a + l - 2, ".S")) ||
        (l > 3 && !strcmp(a + l - 3, ".sx")))
        job->asm_mode = 1;
    if (l > 2 && !strcmp(a + l - 2, ".s") && job->raw_assembler < 0)
        job->raw_assembler = 1;
    if (!job->language_given && has_cxx_suffix(a) && !(job->cxx > 0))
        job->cxx = -1;
}

void resolve_cxx_default_standard(Job *job)
{
    /* C++ without -std=: clang++'s default, gnu++17. */
    if (job->cxx < 0 || (job->cxx > 0 && !job->cxx_given)) {
        job->cxx = 17;
        job->strict_standard = 0;
    }
    /* -std=c++NN on a .c file without -x: lex as C. */
    if (job->cxx_given && job->cxx > 0 && !job->language_given &&
        job->main_file && job->main_file[0] != '-' &&
        !has_cxx_suffix(job->main_file))
        job->cxx = 0;
    job->pp_options.cxx = job->cxx;
}

} // namespace

/* 0 to continue; 1 to end the job (job->status is set). */
VPRIV VNOINLINE int cmdline_parse(driver::Job *job, int argc, char **argv)
{
    /* Unwrap -Xclang X into X (CMake PCH passes -Xclang -include -Xclang F). */
    common::AutoFree unwrapped = static_cast<char **>(
        calloc(static_cast<size_t>(argc) + 1, sizeof(char *)));
    if (!unwrapped)
        common::out_of_memory();
    int unwrapped_count = 0;
    for (int k = 0; k < argc; k++) {
        if (k && !strcmp(argv[k], "-Xclang") && k + 1 < argc)
            k++;
        unwrapped[unwrapped_count++] = argv[k];
    }
    argv = unwrapped;
    argc = unwrapped_count;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (is_cxx_argument(a)) {
            if (!job->cxx_arguments)
                job->cxx_arguments = static_cast<const char **>(
                    calloc(static_cast<size_t>(argc) + 1,
                           sizeof(*job->cxx_arguments)));
            job->cxx_arguments[job->cxx_argument_count++] = a;
            if (!strncmp(a, "-fcxx-", 6))
                continue;
        }
        if (is_rejected_gcc_only_option(a)) {
            dprintf(job->errfd, "clang: error: unknown argument: '%s'\n", a);
            job->status = 1;
            return 1;
        }

        Match m = parse_mode_option(job, a, i, argc, argv);
        if (m == Match::No)
            m = parse_pch_option(job, a, i, argc, argv);
        if (m == Match::No)
            m = parse_preprocessor_option(job, a, i, argc, argv);
        if (m == Match::No)
            m = parse_language_option(job, a);
        if (m == Match::No)
            m = parse_math_option(job, a);
        if (m == Match::No)
            m = parse_diagnostic_option(job, a, argc);
        if (m == Match::No)
            m = parse_target_option(job, a, i, argc, argv);
        if (m == Match::No)
            m = parse_debug_option(job, a, i, argc, argv);
        if (m == Match::No)
            m = parse_codegen_option(job, a);

        if (m == Match::Error)
            return 1;
        if (m == Match::No)
            parse_input_file(job, a);
    }

    resolve_cxx_default_standard(job);
    return 0;
}

/* Check for invalid option values or missing input.  0 to continue; 1 to end. */
VPRIV int cmdline_check(driver::Job *job, int outfd)
{
    if (job->bad_value_option) {
        const char *eq = strchr(job->bad_value_option, '=');
        dprintf(job->errfd, "vcc: error: invalid value '%s' in '%.*s'\n",
                eq + 1, static_cast<int>(eq + 1 - job->bad_value_option),
                job->bad_value_option);
        job->status = 1;
        return 1;
    }
    if (!job->main_file && job->linker_version) {
        /* (what meson identifies the linker by; vld --version's line) */
        dprintf(outfd, "vld (vroom) LLD 23.1.4 (compatible with GNU "
                       "linkers)\n");
        job->status = 0;
        return 1;
    }
    if (job->version || (!job->main_file && job->verbose)) {
        const char *selected = job->target_name ? job->target_name
                               : job->target_x64
                                   ? "x86_64-unknown-linux-gnu"
                               : job->darwin ? "arm64-apple-darwin"
                                             : "aarch64-unknown-linux-gnu";
        if (job->version)
            dprintf(outfd,
                    "vcc clang version 23.1.6 (vcc 1.0)\nTarget: %s\nThread "
                    "model: posix\n",
                    selected);
        else
            dprintf(job->errfd,
                    "vcc version 1.0 (clang %d compatible)\nTarget: %s\nThread "
                    "model: posix\n",
                    23, selected);
        job->status = 0;
        return 1;
    }
    if (!job->main_file) {
        dprintf(job->errfd, "vcc: error: no input file\n");
        job->status = 2;
        return 1;
    }
    return 0;
}

} // namespace driver
