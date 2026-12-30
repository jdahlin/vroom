/*
 * cmdline.cpp: unified, table-driven command-line parser and --help generator.
 *
 * Every option's group, spelling, metavar, description, hidden flag, argument
 * form, and destination field/handler in driver::Job live together in one
 * table (option_defs).  Exact-match options are indexed into a static hash
 * table for O(1) lookup, avoiding long strcmp chains.
 */
module;

#include <algorithm>
#include <ctype.h>
#include <errno.h>
#include <host/posix.h>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"

module driver;

import :internal;

extern "C++" {

namespace driver
{

namespace
{

enum class ArgKind : uint8_t {
    Flag,             /* exact match, no operand */
    Separate,         /* exact match, operand is next argv */
    JoinedOrSeparate, /* -Ifoo or -I foo */
    Equals,           /* -std=VALUE (spelling ends with '=') */
    EqualsOrSeparate, /* --sysroot=DIR or --sysroot DIR */
    Prefix,           /* prefix match, full arg passed to handler */
    HelpOnly, /* documentation-only entry (e.g. link driver / summary) */
};

enum class StoreKind : uint8_t {
    None,
    SetInt,      /* job->*int_field = value */
    BitOr,       /* job->*int_field |= value */
    BitClear,    /* job->*int_field &= ~value */
    SetStr,      /* job->*str_field = operand */
    SetAtoi,     /* job->*int_field = atoi(operand) */
    SetLimit,    /* job->*int_field = atoi(operand) ?: -1 */
    Handler,     /* custom handler(job, arg, operand) -> bool (false = error) */
    Unsupported, /* error: "%s is not supported", status = 2 */
    RejectedGcc, /* error: "clang: error: unknown argument: '%s'", status = 1 */
};

using OptionHandler = bool (*)(Job *job, const char *arg, const char *val);

struct OptionDef {
    OptionGroup group{};
    const char *spelling{};
    const char *metavar{};
    const char *description{}; /* nullptr: alias/negation omitted from --help */
    bool hidden{};
    ArgKind arg{};
    StoreKind store{};
    int Job::*int_field{};
    const char *Job::*str_field{};
    int value{};
    OptionHandler handler{};
};

/* Helper constructors so every table row is concise and readable. */
constexpr OptionDef opt_flag(OptionGroup g, const char *s, const char *desc,
                             int Job::*f, int v, bool hidden = false)
{
    return {.group = g,
            .spelling = s,
            .description = desc,
            .hidden = hidden,
            .arg = ArgKind::Flag,
            .store = StoreKind::SetInt,
            .int_field = f,
            .value = v};
}

constexpr OptionDef opt_bitor(OptionGroup g, const char *s, const char *desc,
                              int Job::*f, int mask, bool hidden = false)
{
    return {.group = g,
            .spelling = s,
            .description = desc,
            .hidden = hidden,
            .arg = ArgKind::Flag,
            .store = StoreKind::BitOr,
            .int_field = f,
            .value = mask};
}

constexpr OptionDef opt_bitclr(OptionGroup g, const char *s, const char *desc,
                               int Job::*f, int mask, bool hidden = false)
{
    return {.group = g,
            .spelling = s,
            .description = desc,
            .hidden = hidden,
            .arg = ArgKind::Flag,
            .store = StoreKind::BitClear,
            .int_field = f,
            .value = mask};
}

constexpr OptionDef opt_str(OptionGroup g, const char *s, const char *mv,
                            const char *desc, ArgKind ak, const char *Job::*f,
                            bool hidden = false)
{
    return {.group = g,
            .spelling = s,
            .metavar = mv,
            .description = desc,
            .hidden = hidden,
            .arg = ak,
            .store = StoreKind::SetStr,
            .str_field = f};
}

constexpr OptionDef opt_atoi(OptionGroup g, const char *s, const char *mv,
                             const char *desc, int Job::*f, bool hidden = false)
{
    return {.group = g,
            .spelling = s,
            .metavar = mv,
            .description = desc,
            .hidden = hidden,
            .arg = ArgKind::Equals,
            .store = StoreKind::SetAtoi,
            .int_field = f};
}

constexpr OptionDef opt_limit(OptionGroup g, const char *s, const char *mv,
                              const char *desc, int Job::*f,
                              bool hidden = false)
{
    return {.group = g,
            .spelling = s,
            .metavar = mv,
            .description = desc,
            .hidden = hidden,
            .arg = ArgKind::Equals,
            .store = StoreKind::SetLimit,
            .int_field = f};
}

constexpr OptionDef opt_fn(OptionGroup g, const char *s, const char *mv,
                           const char *desc, ArgKind ak, OptionHandler fn,
                           bool hidden = false)
{
    return {.group = g,
            .spelling = s,
            .metavar = mv,
            .description = desc,
            .hidden = hidden,
            .arg = ak,
            .store = StoreKind::Handler,
            .handler = fn};
}

constexpr OptionDef opt_ignore(OptionGroup g, const char *s,
                               ArgKind ak = ArgKind::Flag)
{
    return {.group = g,
            .spelling = s,
            .hidden = true,
            .arg = ak,
            .store = StoreKind::None};
}

constexpr OptionDef opt_unsupported(const char *s)
{
    return {.group = OptionGroup::Preprocessor,
            .spelling = s,
            .hidden = true,
            .arg = ArgKind::Flag,
            .store = StoreKind::Unsupported};
}

constexpr OptionDef opt_gcc_only(const char *s, ArgKind ak = ArgKind::Flag)
{
    return {.group = OptionGroup::Target,
            .spelling = s,
            .hidden = true,
            .arg = ak,
            .store = StoreKind::RejectedGcc};
}

constexpr OptionDef opt_help(OptionGroup g, const char *s, const char *mv,
                             const char *desc, bool hidden = false)
{
    return {.group = g,
            .spelling = s,
            .metavar = mv,
            .description = desc,
            .hidden = hidden,
            .arg = ArgKind::HelpOnly,
            .store = StoreKind::None};
}

/* -------------------------------------------------------------------------
 * Custom option handlers (for options that set multiple fields or validate)
 * ------------------------------------------------------------------------- */

bool handle_syntax_only(Job *job, const char *, const char *)
{
    job->syntax_only = 1;
    job->syntax_only_given = 1;
    return true;
}

bool handle_emit_assembly(Job *job, const char *, const char *)
{
    job->syntax_only = 1;
    job->emit_assembly = 1;
    return true;
}

bool handle_layout_checks(Job *job, const char *, const char *)
{
    job->syntax_only = 1;
    job->layout_checks = 1;
    return true;
}

bool handle_lint(Job *job, const char *, const char *)
{
    job->syntax_only = 1;
    job->lint = 1;
    return true;
}

bool handle_tokcount(Job *job, const char *, const char *)
{
    job->token_hash = 1;
    job->token_count_only = 1;
    return true;
}

/* the names clang has for -x; vcc takes those of other languages as C */
bool language_known(const char *lang)
{
    static constexpr std::array names{"c",
                                      "cpp-output",
                                      "c-header",
                                      "c++",
                                      "c++-cpp-output",
                                      "c++-header",
                                      "c++-module",
                                      "c++-user-header",
                                      "c++-system-header",
                                      "c++-header-unit-header",
                                      "c++-header-unit-cpp-output",
                                      "assembler",
                                      "assembler-with-cpp",
                                      "none",
                                      "rust",
                                      "objective-c",
                                      "objc-cpp-output",
                                      "objective-c-cpp-output",
                                      "objective-c-header",
                                      "objective-c++",
                                      "objc++-cpp-output",
                                      "objective-c++-cpp-output",
                                      "objective-c++-header",
                                      "cl",
                                      "clcpp",
                                      "cl-header",
                                      "cuda",
                                      "cuda-cpp-output",
                                      "hip",
                                      "hip-cpp-output",
                                      "hlsl",
                                      "ir",
                                      "ast",
                                      "pcm",
                                      "api-information",
                                      "f95",
                                      "f95-cpp-input",
                                      "ada",
                                      "java",
                                      "treelang",
                                      "ifs",
                                      "cir"};

    bool found = false;
    for (const char *name : names)
        found = found || !strcmp(lang, name);
    return found;
}

bool handle_language_x(Job *job, const char *, const char *lang)
{
    if (!language_known(lang)) {
        dprintf(job->errfd, "vcc: error: language not recognized: '%s'\n",
                lang);
        job->status = 1;
        return false;
    }
    /* Objective-C++ is C++ with blocks, its macros and types; what is written
       with '@', but for an empty @interface, is an error of the C++ front
       end's ([ext:clang_objective_c]) */
    bool objective_cxx = !strcmp(lang, "objective-c++") ||
                         !strcmp(lang, "objective-c++-cpp-output") ||
                         !strcmp(lang, "objc++-cpp-output");
    job->objective_cxx = static_cast<int>(objective_cxx);
    if (!objective_cxx &&
        (strstr(lang, "objective-c") || strstr(lang, "objc"))) {
        dprintf(job->errfd, "vcc: error: Objective-C is not supported\n");
        job->status = 1;
        return false;
    }
    job->asm_mode = !strcmp(lang, "assembler-with-cpp");
    job->pch_build = job->pch_emit || !strcmp(lang, "c-header") ||
                     !strcmp(lang, "c++-header");
    if (!strcmp(lang, "c++") || !strcmp(lang, "c++-header") ||
        !strcmp(lang, "c++-cpp-output") || !strcmp(lang, "c++-module") ||
        objective_cxx) {
        if (!job->cxx)
            job->cxx = -1;
    } else if (!job->cxx_given) {
        job->cxx = 0;
    }
    job->module_unit = static_cast<int>(!strcmp(lang, "c++-module"));
    job->rust = static_cast<int>(!strcmp(lang, "rust"));
    job->raw_assembler = static_cast<int>(!strcmp(lang, "assembler"));
    job->language_given = strcmp(lang, "none") != 0;
    if (!job->language_given)
        job->raw_assembler = -1; /* by the input's suffix, as without -x */
    return true;
}

bool handle_module_output(Job *job, const char *, const char *file)
{
    job->module_output = 1;
    job->module_output_file = file;
    return true;
}

bool handle_emit_pch(Job *job, const char *, const char *)
{
    job->pch_emit = 1;
    job->pch_build = 1;
    return true;
}

bool handle_wp_depfile(Job *job, const char *a, const char *)
{
    job->dependency_file_mode = 1;
    if (a[6] == 'M')
        job->dependency_file_mode = 2;
    job->depfile = strchr(a + 4, ',') + 1;
    return true;
}

/* -Wa,OPTION,...: --noexecstack; what else an assembler takes is passed
   over */
bool handle_assembler_options(Job *job, const char *a, const char *)
{
    for (const char *option = a + 3; option;) {
        option++; /* the comma */
        const char *end = strchr(option, ',');
        size_t length = strlen(option);
        if (end)
            length = static_cast<size_t>(end - option);
        if (length == 13 && !memcmp(option, "--noexecstack", length))
            job->no_executable_stack = 1;
        option = end;
    }
    return true;
}

bool handle_dep_target(Job *job, const char *a, const char *t)
{
    static thread_local std::array<char, 4096> q;
    if (!job->dependency_target)
        q[0] = 0;
    depfile_target_add(q.data(), q.size(), t, a[2] == 'Q');
    job->dependency_target = q.data();
    return true;
}

bool handle_iquote(Job *job, const char *, const char *v)
{
    job->quote_directories[job->quote_count++] = v;
    return true;
}

bool handle_isystem(Job *job, const char *, const char *v)
{
    job->system_directories[job->system_count++] = v;
    return true;
}

bool handle_idirafter(Job *job, const char *, const char *v)
{
    job->after_directories[job->after_count++] = v;
    return true;
}

bool handle_embed_dir(Job *job, const char *, const char *v)
{
    if (job->embed_count < 64)
        job->embed_directories[job->embed_count++] = v;
    return true;
}

bool handle_imacros(Job *job, const char *, const char *v)
{
    common::buffer_string_append(&job->include_macros_text,
                                 "#__include_macros \"");
    common::buffer_string_append(&job->include_macros_text, v);
    common::buffer_string_append(&job->include_macros_text, "\"\n##\n");
    return true;
}

bool handle_include(Job *job, const char *, const char *v)
{
    if (!job->include_file_count)
        job->include_first = v;
    else if (job->include_file_count < 17)
        job->include_later[static_cast<size_t>(job->include_file_count - 1)] =
            v;
    job->include_file_count++;
    common::buffer_string_append(&job->include_text, "#include \"");
    common::buffer_string_append(&job->include_text, v);
    common::buffer_string_append(&job->include_text, "\"\n");
    return true;
}

bool handle_include_dir(Job *job, const char *, const char *v)
{
    job->include_directories[job->include_count++] = v;
    return true;
}

bool handle_define(Job *job, const char *, const char *v)
{
    if (!strncmp(v, "__KERNEL__", 10) && (!v[10] || v[10] == '='))
        job->vcc_kernel = 1;
    driver::define_append(&job->command_line_defines, v);
    return true;
}

bool handle_undef(Job *job, const char *, const char *v)
{
    common::buffer_string_append(&job->command_line_defines, "#undef ");
    common::buffer_string_append(&job->command_line_defines, v);
    common::buffer_string_append(&job->command_line_defines, "\n");
    return true;
}

bool handle_macro_prefix_map(Job *job, const char *, const char *v)
{
    snprintf(job->prefix_map_buffer, sizeof(job->prefix_map_buffer), "%s", v);
    job->prefix_map = job->prefix_map_buffer;
    return true;
}

bool handle_crate_type(Job *job, const char *a, const char *val)
{
    job->rust_option = a;
    job->rust_library = !strcmp(val, "lib");
    job->rust_macros = !strcmp(val, "proc-macro");
    if (job->rust_library || job->rust_macros || !strcmp(val, "bin"))
        return true;
    dprintf(job->errfd, "error: invalid value '%s' in '--crate-type'\n", val);
    return false;
}

bool handle_rust_test(Job *job, const char *a, const char *)
{
    job->rust_option = a;
    job->rust_test = 1;
    return true;
}

/* 1: on, 2: off, 0: neither */
int on_or_off(std::string_view text)
{
    if (text.empty() || text == "=on" || text == "=yes" || text == "=true" ||
        text == "=y")
        return 1;
    if (text == "=off" || text == "=no" || text == "=false" || text == "=n")
        return 2;
    return 0;
}

/* rustc's -C and -Z options for what a program does */
bool handle_rust_codegen(Job *job, const char *a, const char *val)
{
    std::string_view value = val;
    bool is_known = false;
    job->rust_option = a;
    if (std::string_view(a).starts_with("-Cpanic")) {
        job->rust_panic_aborts = value == "=abort";
        is_known = value == "=abort" || value == "=unwind";
    } else {
        int *into = &job->rust_overflow_checks;
        if (std::string_view(a).starts_with("-Cdebug"))
            into = &job->rust_debug_assertions;
        else if (std::string_view(a).starts_with("-Zcontract"))
            into = &job->rust_contract_checks;
        else if (std::string_view(a).starts_with("-Zub"))
            into = &job->rust_ub_checks;
        *into = on_or_off(value);
        is_known = *into != 0;
    }
    if (!is_known)
        dprintf(job->errfd, "error: invalid value in '%s'\n", a);
    return is_known;
}

bool handle_configuration(Job *job, const char *a, const char *val)
{
    common::buffer_append(&job->rust_configuration, val, strlen(val) + 1);
    return true;
}

/* -Zfmt-debug=: what {:?} writes */
bool handle_debug_format(Job *job, const char *a, const char *val)
{
    static constexpr std::array<std::string_view, 3> names = {"full", "shallow",
                                                              "none"};
    job->rust_option = a;
    for (uint32_t i = 0; i < names.size(); i++)
        if (names[i] == val) {
            job->rust_debug_format = static_cast<int>(i);
            return true;
        }
    dprintf(job->errfd, "error: invalid value in '%s'\n", a);
    return false;
}

/* -Zon-broken-pipe=: what std does with SIGPIPE before main */
bool handle_broken_pipe(Job *job, const char *a, const char *val)
{
    const std::string_view value = val;
    if (value != "inherit" && value != "error" && value != "kill") {
        dprintf(job->errfd,
                "error: '%s': -Zon-broken-pipe takes =kill, =error or "
                "=inherit\n",
                a);
        return false;
    }
    job->rust_option = a;
    constexpr std::string_view name = "__on_broken_pipe=";
    common::buffer_append(&job->rust_configuration, name.data(), name.size());
    common::buffer_append(&job->rust_configuration, "\"", 1);
    common::buffer_append(&job->rust_configuration, val, value.size());
    common::buffer_append(&job->rust_configuration, "\"", 2);
    return true;
}

bool handle_crate_attribute(Job *job, const char *a, const char *val)
{
    job->rust_option = a;
    common::buffer_append(&job->rust_attributes, val, strlen(val) + 1);
    return true;
}

/* --extern, --extern-edition and --extern-cfg, kept in their order */
bool handle_extern(Job *job, const char *a, const char *val)
{
    const std::string_view option = a;
    auto kind = rust::ExternalOption::Path;
    if (option.starts_with("--extern-edition"))
        kind = rust::ExternalOption::Edition;
    else if (option.starts_with("--extern-cfg"))
        kind = rust::ExternalOption::Condition;
    const char first = static_cast<char>(kind);
    common::buffer_append(&job->rust_externals, &first, 1);
    common::buffer_append(&job->rust_externals, val, strlen(val) + 1);
    return true;
}

/* --allow, --warn, --deny, --forbid and --cap-lints, kept in their order */
bool handle_lint_level(Job *job, const char *a, const char *val)
{
    const std::string_view option = a;
    auto level = rust::LevelOption::Highest;
    if (option.starts_with("--allow"))
        level = rust::LevelOption::Allow;
    else if (option.starts_with("--warn"))
        level = rust::LevelOption::Warn;
    else if (option.starts_with("--deny"))
        level = rust::LevelOption::Deny;
    else if (option.starts_with("--forbid"))
        level = rust::LevelOption::Forbid;
    else if (option.starts_with("--force-warn"))
        level = rust::LevelOption::Always;
    job->rust_option = a;
    const char first = static_cast<char>(level);
    common::buffer_append(&job->rust_levels, &first, 1);
    common::buffer_append(&job->rust_levels, val, strlen(val) + 1);
    return true;
}

bool handle_edition(Job *job, const char *a, const char *val)
{
    if (strlen(val) == 4 && rust::is_edition(atoi(val))) {
        job->rust_edition = atoi(val);
        return true;
    }
    dprintf(job->errfd, "error: invalid value '%s' in '%s'\n", val, a);
    return false;
}

struct CxxStandard {
    const char *name;
    int year;
};

struct CStandard {
    const char *name;
    int year;
    const char *version = nullptr; /* __STDC_VERSION__ when not the year's */
};

bool handle_std(Job *job, const char *a, const char *val)
{
    if (!strncmp(val, "c++", 3) || !strncmp(val, "gnu++", 5)) {
        static constexpr auto cxx_stds = std::to_array<CxxStandard>({
            {.name = "98", .year = 98},
            {.name = "03", .year = 98},
            {.name = "11", .year = 11},
            {.name = "0x", .year = 11},
            {.name = "14", .year = 14},
            {.name = "1y", .year = 14},
            {.name = "17", .year = 17},
            {.name = "1z", .year = 17},
            {.name = "20", .year = 20},
            {.name = "2a", .year = 20},
            {.name = "23", .year = 23},
            {.name = "2b", .year = 23},
            {.name = "26", .year = 26},
            {.name = "2c", .year = 26},
        });
        const char *ver = val + 3;
        if (val[0] == 'g')
            ver = val + 5;
        for (const auto &entry : cxx_stds) {
            if (!strcmp(ver, entry.name)) {
                job->cxx = entry.year;
                job->cxx_given = 1;
                job->strict_standard = val[0] != 'g';
                return true;
            }
        }
        dprintf(job->errfd, "error: invalid value '%s' in '%s'\n", val, a);
        job->status = 1;
        return false;
    }

    static constexpr auto c_stds = std::to_array<CStandard>({
        {.name = "c89", .year = 89},
        {.name = "c90", .year = 89},
        {.name = "iso9899:1990", .year = 89},
        {.name = "iso9899:199409", .year = 89, .version = "199409L"},
        {.name = "gnu89", .year = 89},
        {.name = "gnu90", .year = 89},
        {.name = "c99", .year = 99},
        {.name = "iso9899:1999", .year = 99},
        {.name = "c9x", .year = 99},
        {.name = "iso9899:199x", .year = 99},
        {.name = "gnu99", .year = 99},
        {.name = "gnu9x", .year = 99},
        {.name = "c11", .year = 11},
        {.name = "iso9899:2011", .year = 11},
        {.name = "c1x", .year = 11},
        {.name = "iso9899:201x", .year = 11},
        {.name = "gnu11", .year = 11},
        {.name = "gnu1x", .year = 11},
        {.name = "c17", .year = 17},
        {.name = "iso9899:2017", .year = 17},
        {.name = "c18", .year = 17},
        {.name = "iso9899:2018", .year = 17},
        {.name = "gnu17", .year = 17},
        {.name = "gnu18", .year = 17},
        {.name = "c23", .year = 23},
        {.name = "iso9899:2024", .year = 23},
        {.name = "c2x", .year = 23},
        {.name = "gnu23", .year = 23},
        {.name = "gnu2x", .year = 23},
        {.name = "c2y", .year = 23, .version = "202400L"},
        {.name = "gnu2y", .year = 23, .version = "202400L"},
    });
    for (const auto &entry : c_stds) {
        if (!strcmp(val, entry.name)) {
            job->standard = entry.year;
            job->standard_version = entry.version;
            job->strict_standard = strncmp(val, "gnu", 3) != 0;
            return true;
        }
    }
    dprintf(job->errfd, "error: invalid value '%s' in '%s'\n", val, a);
    job->status = 1;
    return false;
}

bool handle_ansi(Job *job, const char *, const char *)
{
    job->standard = 89;
    job->strict_standard = 1;
    return true;
}

bool handle_strict_flex_arrays(Job *job, const char *, const char *val)
{
    if (val[0] < '0' || val[0] > '3' || val[1]) {
        dprintf(job->errfd,
                "vcc: error: invalid argument '%s' to -fstrict-flex-arrays=\n",
                val);
        job->status = 2;
        return false;
    }
    job->strict_flex_arrays = val[0] - '0';
    return true;
}

/* the one sanitizer there is, clang's array-bounds with a trap: whether
   `list`, separated by commas, has it (itself or in a group) */
bool names_array_bounds(const char *list)
{
    bool found = false;
    for (const char *at = list; at;) {
        size_t length = strcspn(at, ",");
        for (const char *name : {"array-bounds", "bounds", "undefined", "all"})
            found =
                found || (strlen(name) == length && !strncmp(at, name, length));
        at = strchr(at, ',');
        if (at)
            at++;
    }
    return found;
}

/* -fsanitize=, -fno-sanitize=, -fsanitize-trap= and -fno-sanitize-trap= */
bool handle_sanitize(Job *job, const char *a, const char *list)
{
    if (!names_array_bounds(list))
        return true;
    int on = static_cast<int>(strncmp(a, "-fno-", 5) != 0);
    if (strstr(a, "sanitize-trap="))
        job->sanitize_trap_array_bounds = on;
    else
        job->sanitize_array_bounds = on;
    return true;
}

bool handle_exceptions(Job *job, const char *a, const char *)
{
    bool off = a[2] == 'n';
    job->no_exceptions = static_cast<int>(off);
    if (!strcmp(a, "-fno-exceptions"))
        job->c_exceptions = 0;
    else if (!strcmp(a, "-fexceptions"))
        job->c_exceptions = 1;
    return true;
}

bool handle_fp_contract(Job *job, const char *, const char *val)
{
    job->no_fp_contract = !strcmp(val, "off");
    return true;
}

bool handle_fast_math(Job *job, const char *, const char *)
{
    job->fast_math = 1;
    job->rounding_math = job->strict_exceptions = 0;
    job->math_flags = (job->math_flags | 39) & ~16;
    return true;
}

bool handle_no_fast_math(Job *job, const char *, const char *)
{
    job->fast_math = 0;
    job->math_flags &= 8;
    return true;
}

bool handle_rounding_math(Job *job, const char *, const char *)
{
    job->fast_math = 0;
    job->rounding_math = 1;
    return true;
}

/* the program looks at the exceptions that are raised: as -ftrapping-math, clang's strict */
bool handle_trapping_math(Job *job, const char *, const char *)
{
    job->fast_math = 0;
    job->strict_exceptions = 1;
    return true;
}

bool handle_fp_exceptions(Job *job, const char *, const char *behavior)
{
    job->strict_exceptions = strcmp(behavior, "ignore") != 0;
    return true;
}

bool handle_fp_model(Job *job, const char *, const char *model)
{
    const bool strict = !strcmp(model, "strict"),
               precise = !strcmp(model, "precise");
    /* (precise leaves what was asked of the environment, as clang does) */
    if (!precise)
        job->rounding_math = job->strict_exceptions = strict;
    if (strict || precise)
        job->fast_math = 0;
    return true;
}

bool handle_no_math_errno(Job *job, const char *, const char *)
{
    job->math_flags = (job->math_flags | 2) & ~16;
    return true;
}

bool handle_math_errno(Job *job, const char *, const char *)
{
    job->math_flags = (job->math_flags & ~6) | 16;
    return true;
}

/* the first of a list's items */
std::string_view until_comma(std::string_view list)
{
    return {list.data(), std::min(list.find(','), list.size())};
}

/* -verify[=PREFIX,PREFIX...], as clang's front end takes it */
bool handle_verify(Job *job, const char *a, const char *list)
{
    pp::Opts &options = job->pp_options;
    std::string_view rest = "expected";
    if (a[strlen("-verify")] == '=')
        rest = list;
    while (true) {
        const std::string_view prefix = until_comma(rest);
        bool valid = !prefix.empty() &&
                     isalpha(static_cast<unsigned char>(prefix.front()));
        for (char c : prefix)
            valid = valid && (isalnum(static_cast<unsigned char>(c)) ||
                              c == '-' || c == '_');
        if (!valid) {
            dprintf(job->errfd,
                    "error: invalid value '%.*s' in '-verify='\nnote: -verify "
                    "prefixes must start with a letter and contain only "
                    "alphanumeric characters, hyphens, and underscores\n",
                    static_cast<int>(prefix.size()), prefix.data());
            job->status = 1;
            return false;
        }
        bool known = false;
        for (const char *each : job->verify_prefixes)
            known = known || prefix == each;
        if (!known)
            job->verify_prefixes.push_back(
                strndup(prefix.data(), prefix.size()));
        if (prefix.size() == rest.size())
            break;
        rest.remove_prefix(prefix.size() + 1);
    }
    options.verify_prefixes = job->verify_prefixes.data();
    options.verify_prefix_count = static_cast<int>(job->verify_prefixes.size());
    return true;
}

bool handle_verify_ignore(Job *job, const char *a, const char *list)
{
    constexpr auto levels =
        std::to_array<std::string_view>({"error", "warning", "remark", "note"});
    if (a[strlen("-verify-ignore-unexpected")] != '=') {
        job->pp_options.verify_ignored = 15;
        return true;
    }
    for (std::string_view rest = list;;) {
        const std::string_view level = until_comma(rest);
        bool known = false;
        for (unsigned i = 0; i < levels.size(); i++) {
            if (level != levels[i])
                continue;
            known = true;
            job->pp_options.verify_ignored |= 1u << i;
        }
        if (!known)
            job->bad_value_option = a;
        if (level.size() == rest.size())
            return true;
        rest.remove_prefix(level.size() + 1);
    }
}

bool handle_diag_format(Job *job, const char *, const char *f)
{
    if (!strcmp(f, "json"))
        job->diagnostic_format = diag::FormatJson;
    else if (!strcmp(f, "sarif"))
        job->diagnostic_format = diag::FormatSarif;
    else
        job->diagnostic_format = diag::FormatText;
    return true;
}

bool handle_diag_sarif(Job *job, const char *, const char *f)
{
    job->pp_options.sarif_file = f;
    return true;
}

bool handle_diag_html(Job *job, const char *, const char *f)
{
    job->pp_options.html_file = f;
    return true;
}

bool handle_diag_style(Job *job, const char *a, const char *f)
{
    if (!strcmp(f, "clang"))
        job->diagnostic_style = diag::StyleClang;
    else if (!strcmp(f, "narrated"))
        job->diagnostic_style = diag::StyleNarrated;
    else
        job->diagnostic_style = diag::StyleVcc;
    if (job->diagnostic_style == diag::StyleVcc && strcmp(f, "vcc"))
        job->bad_value_option = a;
    return true;
}

bool handle_diag_charset(Job *job, const char *a, const char *f)
{
    job->diagnostic_unicode = !strcmp(f, "unicode") || !strcmp(f, "emoji");
    if (!job->diagnostic_unicode && strcmp(f, "ascii") && strcmp(f, "none"))
        job->bad_value_option = a;
    return true;
}

bool handle_diag_parseable(Job *job, const char *a, const char *)
{
    job->pp_options.diag_parseable = (a[2] != 'n');
    return true;
}

bool handle_diag_patch(Job *job, const char *, const char *)
{
    job->pp_options.diag_patch = 1;
    return true;
}

bool handle_fix(Job *job, const char *, const char *)
{
    job->pp_options.fix_apply = 1;
    return true;
}

bool is_linux_gnu_triple(const char *target)
{
    /* (a triple with no environment, b2's "x86_64-pc-linux", is glibc's too, as in clang) */
    const char *os = strstr(target, "-linux");
    return os && (!strcmp(os, "-linux-gnu") || !strcmp(os, "-linux"));
}

/* the triple's architecture is NAME */
bool target_architecture_is(const char *triple, const char *name)
{
    size_t length = strcspn(triple, "-");

    return strlen(name) == length && !strncmp(triple, name, length);
}

/* vcc generates code for the target.  The preprocessor and the analysis take
   others (clang's tests name them), as the nearest target there is */
bool target_has_code(const char *triple)
{
    static constexpr std::array x64{"x86_64", "amd64"};
    static constexpr std::array arm64{"aarch64", "arm64"};
    static constexpr std::array others{
        "x32", "ilp32", /* (the ABIs with 32-bit pointers) */
        "cygwin", "cygnus", "uefi"};
    const char *system = triple + strcspn(triple, "-");
    bool windows = strstr(system, "mingw32") || strstr(system, "windows") ||
                   strstr(system, "win32");
    bool darwin = strstr(system, "darwin") || strstr(system, "apple");

    if (!strncmp(triple, "wasm32", 6) || !strncmp(triple, "wasm64", 6))
        return true;
    for (const char *other : others)
        if (strstr(system, other))
            return false;
    for (const char *name : x64)
        if (target_architecture_is(triple, name))
            return !darwin;
    for (const char *name : arm64)
        if (target_architecture_is(triple, name))
            /* (Windows on arm64: Microsoft's ABI alone) */
            return !windows || strstr(system, "msvc");
    return false;
}

bool handle_target(Job *job, const char *, const char *triple)
{
    if (!triple) {
        dprintf(job->errfd, "vcc: error: missing argument to '-target'\n");
        job->status = 1;
        return false;
    }
    job->target_name = triple;
    job->target_wasm = 0;
    if (strstr(triple, "wasm") && !driver::target_wasm_set(job, triple)) {
        dprintf(job->errfd, "vcc: error: unsupported target '%s'\n", triple);
        job->status = 1;
        return false;
    }
    job->darwin = !job->target_wasm &&
                  (strstr(triple, "darwin") || strstr(triple, "apple"));
    job->target_x64 =
        !job->target_wasm && !job->darwin &&
        (strstr(triple, "x86_64") || target_architecture_is(triple, "amd64"));
    job->target_without_code = !driver::target_has_code(triple);
    bool arm64_msvc = (target_architecture_is(triple, "aarch64") ||
                       target_architecture_is(triple, "arm64")) &&
                      strstr(triple, "windows") && strstr(triple, "msvc");
    job->target_windows =
        arm64_msvc || (job->target_x64 &&
                       (strstr(triple, "mingw32") ||
                        strstr(triple, "windows") || strstr(triple, "win32")));
    if (strstr(triple, "msvc") && !job->target_windows) {
        dprintf(job->errfd, "vcc: error: unsupported target '%s'\n", triple);
        job->status = 1;
        return false;
    }
    job->target_msvc = job->target_windows && strstr(triple, "msvc");
    /* the host's own triple, however its vendor is spelled, keeps the host's
       system headers, as clang does */
    job->hosted = 0;
    job->target_linux_gnu = is_linux_gnu_triple(triple);
#if defined(__x86_64__) && defined(__linux__)
    if (job->target_x64 && job->target_linux_gnu)
        job->hosted = 1;
#elif defined(__aarch64__) && defined(__linux__)
    if (!strncmp(triple, "aarch64-", 8) && job->target_linux_gnu)
        job->hosted = 1;
#endif
    const char *m = strstr(triple, "-macos");
    if (m && m[6] >= '0' && m[6] <= '9') {
        job->macos_minimum_version = m + 6;
        job->macos_minimum_source = 2;
    }
    return true;
}

bool handle_macos_min(Job *job, const char *, const char *val)
{
    if (job->macos_minimum_source < 2) {
        job->macos_minimum_version = val;
        job->macos_minimum_source = 1;
    }
    return true;
}

bool handle_march(Job *job, const char *, const char *val)
{
    int lse = driver::target_lse_detect(val, false);
    if (lse >= 0)
        job->march_has_lse = lse;
    return true;
}

bool handle_mcpu(Job *job, const char *, const char *val)
{
    int lse = driver::target_lse_detect(val, true);
    if (lse >= 0)
        job->mcpu_has_lse = lse;
    return true;
}

bool handle_sp_guard_reg(Job *job, const char *, const char *val)
{
    if (!strcmp(val, "gs"))
        job->stack_protector_guard_gs = 1;
    else if (!strcmp(val, "fs"))
        job->stack_protector_guard_gs = 0;
    else
        job->stack_protector_guard_register = val;
    return true;
}

bool handle_opt_level(Job *job, const char *a, const char *)
{
    job->optimization_level = driver::optimization_level(a + 2);
    job->optimize = 0;
    if (job->optimization_level)
        job->optimize = 2;
    job->optimize_size = !strcmp(a, "-Os") || !strcmp(a, "-Oz");
    job->optimize_minimum_size = !strcmp(a, "-Oz");
    return true;
}

bool handle_pie(Job *job, const char *a, const char *)
{
    job->pie = 1;
    if (a[2] == 'P')
        job->pie = 2;
    job->pic = 0;
    return true;
}

bool handle_pic(Job *job, const char *a, const char *)
{
    job->pic = 1;
    if (a[2] == 'P')
        job->pic = 2;
    job->pie = 0;
    return true;
}

bool handle_no_pic(Job *job, const char *, const char *)
{
    job->pic = 0;
    job->pie = 0;
    return true;
}

bool handle_tls_model(Job *job, const char *a, const char *val)
{
    if (!(job->tls_model = cc::tls_model_parse(val))) {
        dprintf(job->errfd, "vcc: error: invalid value '%s' in '%s'\n", val, a);
        job->status = 1;
        return false;
    }
    return true;
}

bool handle_visibility(Job *job, const char *a, const char *val)
{
    job->has_visibility = true;
    if (!strcmp(val, "default")) {
        job->default_visibility = obj::StvDefault;
    } else if (!strcmp(val, "hidden") || !strcmp(val, "internal")) {
        job->default_visibility = obj::StvHidden;
    } else if (!strcmp(val, "protected")) {
        job->default_visibility = obj::StvProtected;
    } else {
        dprintf(job->errfd, "vcc: error: invalid value '%s' in '%s'\n", val, a);
        job->status = 1;
        return false;
    }
    return true;
}

bool handle_no_builtin_name(Job *job, const char *, const char *name)
{
    cc::builtin_disable(job->disabled_builtins, name);
    return true;
}

bool handle_patchable_entry(Job *job, const char *, const char *val)
{
    job->patchable_entry_count = atoi(val);
    const char *comma = strchr(val, ',');
    job->patchable_entry_before = 0;
    if (comma)
        job->patchable_entry_before = atoi(comma + 1);
    return true;
}

bool handle_debug_flag(Job *job, const char *a, const char *)
{
    job->debug = 1;
    if (!strncmp(a, "-gdwarf-", 8) && a[8] >= '2' && a[8] <= '5' && !a[9])
        job->dwarf_version = a[8] - '0';
    return true;
}

/* -------------------------------------------------------------------------
 * Unified option table: group, spelling, metavar, help, hidden, arg kind,
 * and storage/handler all in one place.
 * ------------------------------------------------------------------------- */

static constexpr auto option_defs = std::to_array<OptionDef>({
    /* Compilation modes and output */
    opt_flag(OptionGroup::Modes, "-E", "Run only the preprocessor.",
             &Job::preprocess_explicit, 1),
    opt_flag(OptionGroup::Modes, "--preprocess", nullptr,
             &Job::preprocess_explicit, 1),
    opt_fn(OptionGroup::Modes, "-fsyntax-only", nullptr,
           "Check syntax and semantics without generating code.", ArgKind::Flag,
           handle_syntax_only),
    opt_fn(OptionGroup::Modes, "-S", nullptr, "Compile to assembly.",
           ArgKind::Flag, handle_emit_assembly),
    opt_flag(OptionGroup::Modes, "-c", "Compile and assemble to an object.",
             &Job::object_mode, 1),
    opt_str(OptionGroup::Modes, "-o", "PATH", "Write output to PATH.",
            ArgKind::JoinedOrSeparate, &Job::output_file),
    opt_fn(OptionGroup::Modes, "-x", "LANG",
           "Treat subsequent input files as language LANG.",
           ArgKind::JoinedOrSeparate, handle_language_x),
    opt_flag(OptionGroup::Modes, "-v",
             "Show version and target information (when no input is given).",
             &Job::verbose, 1),
    opt_flag(OptionGroup::Modes, "--version",
             "Print compiler version and target information.", &Job::version,
             1),
    opt_flag(OptionGroup::Modes, "-print-targets",
             "Print the processors code is generated for.", &Job::print_targets,
             1),
    opt_flag(OptionGroup::Modes, "-dumpmachine", "Print the target triple.",
             &Job::print_triple, 1),
    opt_flag(OptionGroup::Modes, "-print-target-triple",
             "Print the target triple.", &Job::print_triple, 1),
    opt_flag(OptionGroup::Modes, "-print-resource-dir",
             "Print the directory whose include/ has the compiler's headers.",
             &Job::print_resource_dir, 1),
    opt_flag(OptionGroup::Modes, "-Wl,--version", nullptr, &Job::linker_version,
             1, true),
    opt_flag(OptionGroup::Modes, "-Wl,--help", nullptr, &Job::linker_version, 2,
             true),
    opt_help(OptionGroup::Modes, "--explain", "ID",
             "Show a detailed explanation of diagnostic ID."),
    opt_fn(OptionGroup::Modes, "--fix", nullptr,
           "Apply fix-it hints directly to source files.", ArgKind::Flag,
           handle_fix),

    /* Preprocessor and include paths */
    opt_fn(OptionGroup::Preprocessor, "-I", "DIR",
           "Add DIR to the include search path.", ArgKind::JoinedOrSeparate,
           handle_include_dir),
    opt_fn(OptionGroup::Preprocessor, "-iquote", "DIR",
           "Add DIR to the quoted (#include \"...\") search path.",
           ArgKind::JoinedOrSeparate, handle_iquote),
    opt_fn(OptionGroup::Preprocessor, "-isystem", "DIR",
           "Add DIR to the system include search path.",
           ArgKind::JoinedOrSeparate, handle_isystem),
    opt_fn(OptionGroup::Preprocessor, "-idirafter", "DIR",
           "Add DIR to the end of the system include search path.",
           ArgKind::JoinedOrSeparate, handle_idirafter),
    opt_fn(OptionGroup::Preprocessor, "--embed-dir=", "DIR",
           "Add DIR to the #embed search path.", ArgKind::Equals,
           handle_embed_dir),
    opt_fn(OptionGroup::Preprocessor, "-D", "NAME[=VAL]",
           "Define macro NAME (default 1).", ArgKind::JoinedOrSeparate,
           handle_define),
    opt_fn(OptionGroup::Preprocessor, "-U", "NAME", "Undefine macro NAME.",
           ArgKind::JoinedOrSeparate, handle_undef),
    opt_fn(OptionGroup::Preprocessor, "-include", "FILE",
           "Include FILE before parsing the main input.",
           ArgKind::JoinedOrSeparate, handle_include),
    opt_fn(OptionGroup::Preprocessor, "-imacros", "FILE",
           "Include macros from FILE before parsing.",
           ArgKind::JoinedOrSeparate, handle_imacros),
    opt_flag(OptionGroup::Preprocessor, "-dM",
             "Print macro definitions in -E mode.", &Job::dump_macros, 1),
    opt_flag(OptionGroup::Preprocessor, "-dD",
             "Print macro definitions alongside preprocessed output.",
             &Job::dump_defines, 1),
    opt_flag(OptionGroup::Preprocessor, "-H",
             "Show header includes and nesting depth.", &Job::show_includes, 1),
    opt_flag(OptionGroup::Preprocessor, "--trace-includes", nullptr,
             &Job::show_includes, 1),
    opt_flag(OptionGroup::Preprocessor, "-fshow-skipped-includes",
             "With -H, show the includes a guard or #pragma once skips too.",
             &Job::show_skipped_includes, 1),
    opt_flag(OptionGroup::Preprocessor, "-C",
             "Preserve comments during preprocessing.", &Job::comments, 1),
    opt_flag(OptionGroup::Preprocessor, "-P",
             "Omit linemarker output in -E mode.", &Job::no_line_markers, 1),
    opt_flag(OptionGroup::Preprocessor, "-M",
             "Output make dependency rules (including system headers).",
             &Job::dependency_print_mode, 1),
    opt_flag(OptionGroup::Preprocessor, "-MM",
             "Output make dependency rules (excluding system headers).",
             &Job::dependency_print_mode, 2),
    opt_flag(OptionGroup::Preprocessor, "-MD",
             "Write make dependency file while compiling.",
             &Job::dependency_file_mode, 1),
    opt_flag(OptionGroup::Preprocessor, "-MMD",
             "Write make dependency file while compiling (no system headers).",
             &Job::dependency_file_mode, 2),
    opt_fn(OptionGroup::Preprocessor, "-Wp,-MD,", nullptr, nullptr,
           ArgKind::Prefix, handle_wp_depfile, true),
    opt_fn(OptionGroup::Preprocessor, "-Wp,-MMD,", nullptr, nullptr,
           ArgKind::Prefix, handle_wp_depfile, true),
    opt_fn(OptionGroup::Modes, "-Wa,", "OPTION,...",
           "Pass options to the assembler (--noexecstack).", ArgKind::Prefix,
           handle_assembler_options),
    opt_str(OptionGroup::Preprocessor, "-MF", "PATH",
            "Write dependency output to PATH.", ArgKind::Separate,
            &Job::depfile),
    opt_fn(OptionGroup::Preprocessor, "-MT", "TARGET",
           "Set dependency rule target.", ArgKind::Separate, handle_dep_target),
    opt_fn(OptionGroup::Preprocessor, "-MQ", "TARGET",
           "Set dependency rule target (quoting make metacharacters).",
           ArgKind::Separate, handle_dep_target),
    opt_flag(OptionGroup::Preprocessor, "-MP",
             "Emit phony targets for each dependency header.",
             &Job::dependency_phony, 1),
    opt_flag(OptionGroup::Preprocessor, "-nostdinc",
             "Do not search standard system include directories.",
             &Job::no_standard_includes, 1),
    opt_flag(OptionGroup::Preprocessor, "-nobuiltininc",
             "Do not search compiler built-in include directories.",
             &Job::no_builtin_includes, 1),
    opt_flag(OptionGroup::Preprocessor, "-undef",
             "Do not predefine any system-specific macros.",
             &Job::undefine_predefined, 1),
    opt_fn(OptionGroup::Preprocessor, "-fmacro-prefix-map=", "OLD=NEW",
           "Remap file source paths in __FILE__ and __BASE_FILE__.",
           ArgKind::Equals, handle_macro_prefix_map),
    opt_unsupported("-CC"),
    opt_unsupported("-traditional-cpp"),
    opt_unsupported("-traditional"),

    /* Common language standards and dialect */
    opt_fn(OptionGroup::Language, "-std=", "STD",
           "Language standard (c89..c23, gnu89..gnu23, c++98..c++26, "
           "gnu++98..26).",
           ArgKind::Equals, handle_std),
    opt_fn(OptionGroup::Language, "--edition", "YEAR",
           "Edition of a Rust crate: 2015, 2018, 2021 or 2024 (default).",
           ArgKind::EqualsOrSeparate, handle_edition),
    opt_fn(OptionGroup::Language, "--crate-type", "TYPE",
           "Compile a Rust crate as bin (default), as lib, which needs no "
           "main, or as proc-macro: a program that --extern can name.",
           ArgKind::EqualsOrSeparate, handle_crate_type),
    opt_fn(OptionGroup::Language, "--test", nullptr,
           "Make a program that runs a Rust crate's #[test] functions.",
           ArgKind::Flag, handle_rust_test),
    opt_fn(OptionGroup::Language, "-Cpanic", "=abort|=unwind",
           "What a Rust program's panic does: unwind (default) or abort.",
           ArgKind::Prefix, handle_rust_codegen),
    opt_fn(OptionGroup::Language, "-Coverflow-checks", "=on|=off",
           "Whether an overflow panics in a Rust program (default: at -O0).",
           ArgKind::Prefix, handle_rust_codegen),
    opt_fn(OptionGroup::Language, "-Cdebug-assertions", "=on|=off",
           "Whether a Rust program has its debug_assert! (default: at -O0).",
           ArgKind::Prefix, handle_rust_codegen),
    opt_fn(OptionGroup::Language, "-Zcontract-checks", "=yes|=no",
           "Whether a Rust program checks its functions' contracts.",
           ArgKind::Prefix, handle_rust_codegen),
    opt_fn(OptionGroup::Language, "-Zub-checks", "=yes|=no",
           "Whether the Rust library checks what its unsafe functions ask for "
           "(default: with -Cdebug-assertions).",
           ArgKind::Prefix, handle_rust_codegen),
    opt_fn(OptionGroup::Language, "-Zfmt-debug=", "full|shallow|none",
           "What {:?} writes in a Rust program.", ArgKind::Prefix,
           handle_debug_format),
    opt_fn(OptionGroup::Language, "-Zon-broken-pipe=", "kill|error|inherit",
           "What a Rust program does about SIGPIPE when it starts.",
           ArgKind::Prefix, handle_broken_pipe),
    opt_fn(OptionGroup::Language, "--cfg", "SPEC",
           "Set a condition of a Rust crate's #[cfg]: name or name=\"value\".",
           ArgKind::EqualsOrSeparate, handle_configuration),
    opt_fn(OptionGroup::Language, "-Zcrate-attr=", "ATTRIBUTE",
           "Give a Rust crate #![ATTRIBUTE], as if its file started with it.",
           ArgKind::Prefix, handle_crate_attribute),
    opt_fn(OptionGroup::Language, "--extern", "NAME=FILE",
           "Compile the Rust crate whose root is FILE with this one, which "
           "knows it as NAME.  A crate comes after those it uses.",
           ArgKind::EqualsOrSeparate, handle_extern),
    opt_fn(OptionGroup::Language, "--allow", "LINT",
           "Report nothing of a Rust lint, or of a group of them.",
           ArgKind::EqualsOrSeparate, handle_lint_level),
    opt_fn(OptionGroup::Language, "--warn", "LINT", "Set a Rust lint to warn.",
           ArgKind::EqualsOrSeparate, handle_lint_level),
    opt_fn(OptionGroup::Language, "--deny", "LINT",
           "Make what a Rust lint finds an error.", ArgKind::EqualsOrSeparate,
           handle_lint_level),
    opt_fn(OptionGroup::Language, "--forbid", "LINT",
           "As --deny, and no attribute changes it.", ArgKind::EqualsOrSeparate,
           handle_lint_level),
    opt_fn(OptionGroup::Language, "--force-warn", "LINT",
           "As --warn, and nothing else changes it.", ArgKind::EqualsOrSeparate,
           handle_lint_level),
    opt_fn(OptionGroup::Language, "--cap-lints", "LEVEL",
           "The highest level that a Rust lint has.", ArgKind::EqualsOrSeparate,
           handle_lint_level),
    opt_fn(OptionGroup::Language, "--extern-edition", "NAME=EDITION",
           "Set the edition of the crate that --extern named.",
           ArgKind::EqualsOrSeparate, handle_extern),
    opt_fn(OptionGroup::Language, "--extern-cfg", "NAME=SPEC",
           "Set a condition, as --cfg does, of the crate that --extern named.",
           ArgKind::EqualsOrSeparate, handle_extern),
    opt_fn(OptionGroup::Language, "-fexceptions", nullptr,
           "Enable exception handling.", ArgKind::Flag, handle_exceptions),
    opt_fn(OptionGroup::Language, "-fno-exceptions", nullptr,
           "Disable exception handling.", ArgKind::Flag, handle_exceptions),
    opt_flag(OptionGroup::Language, "-fignore-exceptions",
             "Accept try and throw, and generate no handlers.",
             &Job::ignore_exceptions, 1),
    opt_flag(OptionGroup::Language, "-fasync-exceptions", nullptr,
             &Job::async_exceptions, 1),
    opt_flag(OptionGroup::Language, "-fno-async-exceptions", nullptr,
             &Job::async_exceptions, 0),
    opt_flag(OptionGroup::Language, "-ftrigraphs", "Enable trigraph sequences.",
             &Job::trigraphs, 1),
    opt_flag(OptionGroup::Language, "-trigraphs", nullptr, &Job::trigraphs, 1),
    opt_flag(OptionGroup::Language, "-fno-trigraphs",
             "Disable trigraph sequences.", &Job::trigraphs, 0),
    opt_flag(OptionGroup::Language, "-fsigned-char", "Make 'char' signed.",
             &Job::unsigned_char, 0),
    opt_flag(OptionGroup::Language, "-fno-unsigned-char", nullptr,
             &Job::unsigned_char, 0),
    opt_flag(OptionGroup::Language, "-funsigned-char", "Make 'char' unsigned.",
             &Job::unsigned_char, 1),
    opt_flag(OptionGroup::Language, "-fno-signed-char", nullptr,
             &Job::unsigned_char, 1),
    opt_flag(OptionGroup::Language, "-fshort-wchar",
             "Force wchar_t to be 16-bit unsigned.", &Job::short_wchar, 1),
    opt_flag(OptionGroup::Language, "-fms-extensions",
             "Enable Microsoft language extensions.", &Job::ms_extensions, 1),
    opt_flag(OptionGroup::Language, "-fno-ms-extensions", nullptr,
             &Job::ms_extensions, -1),
    opt_flag(OptionGroup::Language, "-fms-anonymous-structs", nullptr,
             &Job::ms_anonymous_structs, 1),
    opt_bitor(OptionGroup::Language, "-pthread",
              "Support POSIX threads in generated code.", &Job::math_flags, 8),

    /* C-specific options */
    opt_fn(OptionGroup::C, "-ansi", nullptr, "Equivalent to -std=c89 for C.",
           ArgKind::Flag, handle_ansi),
    opt_flag(OptionGroup::C, "-fgnu89-inline", "Use GNU89 inline semantics.",
             &Job::gnu89_inline, 1),
    opt_flag(OptionGroup::C, "-fno-gnu89-inline", "Use C99 inline semantics.",
             &Job::gnu89_inline, 0),
    opt_fn(OptionGroup::C, "-fstrict-flex-arrays=", "N",
           "Control flexible array member bounds (0..3).", ArgKind::Equals,
           handle_strict_flex_arrays),
    opt_flag(OptionGroup::C, "-fvcc-kernel", nullptr, &Job::vcc_kernel, 1,
             true),

    /* C++-specific options */
    opt_flag(OptionGroup::Cxx, "-stdlib=libc++",
             "Use LLVM libc++ standard library.", &Job::cxx_libcxx, 1),
    opt_flag(OptionGroup::Cxx, "-stdlib=libstdc++",
             "Use GNU libstdc++ standard library.", &Job::cxx_libcxx, 0),
    opt_flag(OptionGroup::Cxx, "-stdlib=platform", nullptr, &Job::cxx_libcxx,
             0),
    opt_flag(OptionGroup::Cxx, "-nostdinc++",
             "Do not search standard C++ include directories.",
             &Job::no_standard_cxx_includes, 1),
    opt_flag(OptionGroup::Cxx, "-frtti", "Enable run-time type information.",
             &Job::no_rtti, 0),
    opt_flag(OptionGroup::Cxx, "-fno-rtti",
             "Disable run-time type information.", &Job::no_rtti, 1),
    opt_fn(OptionGroup::Cxx, "-fcxx-exceptions", nullptr, nullptr,
           ArgKind::Flag, handle_exceptions),
    opt_fn(OptionGroup::Cxx, "-fno-cxx-exceptions", nullptr, nullptr,
           ArgKind::Flag, handle_exceptions),

    /* Diagnostics and warnings */
    opt_help(OptionGroup::Diagnostics, "-w", nullptr, "Suppress all warnings."),
    opt_help(OptionGroup::Diagnostics, "-W[no-]GROUP", nullptr,
             "Enable or disable warning GROUP."),
    opt_help(OptionGroup::Diagnostics, "-Werror[=GROUP]", nullptr,
             "Treat warnings (or GROUP) as errors."),
    opt_help(OptionGroup::Diagnostics, "-pedantic[-errors]", nullptr,
             "Warn (or error) on language extensions."),
    opt_flag(OptionGroup::Diagnostics, "-Qunused-arguments",
             "Do not warn about options that have no effect.",
             &Job::unused_arguments_quiet, 1),
    opt_flag(OptionGroup::Diagnostics, "-fcolor-diagnostics",
             "Enable colored diagnostics.", &Job::diagnostic_color, 1),
    opt_flag(OptionGroup::Diagnostics, "-fdiagnostics-color", nullptr,
             &Job::diagnostic_color, 1),
    opt_flag(OptionGroup::Diagnostics, "-fdiagnostics-color=always", nullptr,
             &Job::diagnostic_color, 1),
    opt_flag(OptionGroup::Diagnostics, "-fno-color-diagnostics",
             "Disable colored diagnostics.", &Job::diagnostic_color, -1),
    opt_flag(OptionGroup::Diagnostics, "-fno-diagnostics-color", nullptr,
             &Job::diagnostic_color, -1),
    opt_flag(OptionGroup::Diagnostics, "-fdiagnostics-color=never", nullptr,
             &Job::diagnostic_color, -1),
    opt_flag(OptionGroup::Diagnostics, "-fdiagnostics-color=auto", nullptr,
             &Job::diagnostic_color, 0),
    opt_flag(OptionGroup::Diagnostics, "-fcaret-diagnostics",
             "Show source lines and carets in diagnostics.", &Job::no_caret, 0),
    opt_flag(OptionGroup::Diagnostics, "-fno-caret-diagnostics",
             "Hide source lines and carets in diagnostics.", &Job::no_caret, 1),
    opt_flag(OptionGroup::Diagnostics, "-fdiagnostics-show-id",
             "Show diagnostic IDs.", &Job::show_diagnostic_id, 1),
    opt_flag(OptionGroup::Diagnostics, "-fno-diagnostics-show-id", nullptr,
             &Job::show_diagnostic_id, 0),
    opt_fn(OptionGroup::Diagnostics, "-verify", nullptr,
           "Compare the diagnostics with the expected-* comments.",
           ArgKind::Flag, handle_verify),
    opt_fn(OptionGroup::Diagnostics, "-verify=", "PREFIXES",
           "... with the comments of these prefixes.", ArgKind::Equals,
           handle_verify),
    opt_fn(OptionGroup::Diagnostics, "-verify-ignore-unexpected", nullptr,
           "With -verify: diagnostics no comment expects are ignored.",
           ArgKind::Flag, handle_verify_ignore),
    opt_fn(OptionGroup::Diagnostics, "-verify-ignore-unexpected=", "LEVELS",
           "... of these levels (error, warning, remark, note).",
           ArgKind::Equals, handle_verify_ignore),
    opt_fn(OptionGroup::Diagnostics, "-fdiagnostics-format=", "FMT",
           "Diagnostic output format (text, json, sarif).", ArgKind::Equals,
           handle_diag_format),
    opt_fn(OptionGroup::Diagnostics, "-fdiagnostics-style=", "STYLE",
           "Diagnostic presentation style (vcc, clang, narrated).",
           ArgKind::Equals, handle_diag_style),
    opt_fn(OptionGroup::Diagnostics, "-fdiagnostics-add-output=sarif:file=",
           "PATH", "Write additional SARIF diagnostics to PATH.",
           ArgKind::Equals, handle_diag_sarif),
    opt_fn(OptionGroup::Diagnostics, "-fdiagnostics-add-output=html:file=",
           "PATH", "Write additional HTML diagnostics to PATH.",
           ArgKind::Equals, handle_diag_html),
    opt_fn(OptionGroup::Diagnostics, "-fdiagnostics-text-art-charset=", "SET",
           "Charset for diagnostic art (ascii, unicode, emoji, none).",
           ArgKind::Equals, handle_diag_charset),
    opt_fn(OptionGroup::Diagnostics, "-fdiagnostics-parseable-fixits", nullptr,
           nullptr, ArgKind::Flag, handle_diag_parseable),
    opt_fn(OptionGroup::Diagnostics, "-fno-diagnostics-parseable-fixits",
           nullptr, nullptr, ArgKind::Flag, handle_diag_parseable),
    opt_fn(OptionGroup::Diagnostics, "-fdiagnostics-generate-patch", nullptr,
           nullptr, ArgKind::Flag, handle_diag_patch),
    opt_limit(OptionGroup::Diagnostics, "-ferror-limit=", "N",
              "Stop emitting errors after N errors (0 for unlimited).",
              &Job::error_limit),
    opt_limit(OptionGroup::Diagnostics, "-fmacro-backtrace-limit=", "N",
              "Limit macro expansion backtrace entries.",
              &Job::macro_backtrace_limit),
    opt_limit(OptionGroup::Diagnostics, "-fspell-checking-limit=", "N",
              "Limit typo-correction suggestions.", &Job::spell_checking_limit),
    opt_flag(OptionGroup::Diagnostics, "-fno-spell-checking",
             "Disable typo-correction suggestions.", &Job::spell_checking_limit,
             -2),

    /* Optimization and code generation */
    opt_fn(OptionGroup::Optimization, "-O", "LEVEL",
           "Set optimization level (0, 1, 2, 3, s, z, g, fast).",
           ArgKind::Prefix, handle_opt_level),
    opt_fn(OptionGroup::Optimization, "-ffast-math", nullptr,
           "Allow aggressive floating-point optimizations.", ArgKind::Flag,
           handle_fast_math),
    opt_fn(OptionGroup::Optimization, "-fno-fast-math", nullptr,
           "Disable aggressive floating-point optimizations.", ArgKind::Flag,
           handle_no_fast_math),
    opt_bitor(OptionGroup::Optimization, "-ffinite-math-only", nullptr,
              &Job::math_flags, 1),
    opt_bitclr(OptionGroup::Optimization, "-fno-finite-math-only", nullptr,
               &Job::math_flags, 5),
    opt_fn(OptionGroup::Optimization, "-fno-math-errno", nullptr, nullptr,
           ArgKind::Flag, handle_no_math_errno),
    opt_fn(OptionGroup::Optimization, "-fmath-errno", nullptr, nullptr,
           ArgKind::Flag, handle_math_errno),
    opt_flag(OptionGroup::Optimization, "-fno-unsafe-math-optimizations",
             nullptr, &Job::fast_math, 0),
    opt_fn(OptionGroup::Optimization, "-frounding-math", nullptr, nullptr,
           ArgKind::Flag, handle_rounding_math),
    opt_flag(OptionGroup::Optimization, "-fsigned-zeros", nullptr,
             &Job::fast_math, 0),
    opt_flag(OptionGroup::Optimization, "-fno-rounding-math", nullptr,
             &Job::rounding_math, 0),
    opt_fn(OptionGroup::Optimization, "-ftrapping-math", nullptr, nullptr,
           ArgKind::Flag, handle_trapping_math),
    opt_flag(OptionGroup::Optimization, "-fno-trapping-math", nullptr,
             &Job::strict_exceptions, 0),
    opt_fn(OptionGroup::Optimization, "-ffp-exception-behavior=", "MODE",
           "Keep what raises floating-point exceptions in place (ignore, "
           "maytrap, strict).",
           ArgKind::Equals, handle_fp_exceptions),
    opt_flag(OptionGroup::Optimization, "-fsignaling-nans", nullptr,
             &Job::fast_math, 0),
    opt_flag(OptionGroup::Optimization, "-fno-approx-func", nullptr,
             &Job::fast_math, 0),
    opt_flag(OptionGroup::Optimization, "-fno-reciprocal-math", nullptr,
             &Job::fast_math, 0),
    opt_flag(OptionGroup::Optimization, "-fno-associative-math", nullptr,
             &Job::fast_math, 0),
    opt_flag(OptionGroup::Optimization, "-fhonor-infinities", nullptr,
             &Job::fast_math, 0),
    opt_flag(OptionGroup::Optimization, "-fhonor-nans", nullptr,
             &Job::fast_math, 0),
    opt_fn(OptionGroup::Optimization, "-ffp-model=", "MODEL", nullptr,
           ArgKind::Equals, handle_fp_model),
    opt_fn(OptionGroup::Optimization, "-ffp-contract=", "MODE",
           "Control fused multiply-add contraction (on, off, fast).",
           ArgKind::Equals, handle_fp_contract),
    opt_fn(OptionGroup::Optimization, "-fpie", nullptr,
           "Generate position-independent executable code.", ArgKind::Flag,
           handle_pie),
    opt_fn(OptionGroup::Optimization, "-fPIE", nullptr, nullptr, ArgKind::Flag,
           handle_pie),
    opt_fn(OptionGroup::Optimization, "-fpic", nullptr,
           "Generate position-independent code.", ArgKind::Flag, handle_pic),
    opt_fn(OptionGroup::Optimization, "-fPIC", nullptr, nullptr, ArgKind::Flag,
           handle_pic),
    opt_flag(OptionGroup::Optimization, "-fno-pie", nullptr, &Job::pie, 0),
    opt_flag(OptionGroup::Optimization, "-fno-PIE", nullptr, &Job::pie, 0),
    opt_fn(OptionGroup::Optimization, "-fno-pic", nullptr, nullptr,
           ArgKind::Flag, handle_no_pic),
    opt_fn(OptionGroup::Optimization, "-fno-PIC", nullptr, nullptr,
           ArgKind::Flag, handle_no_pic),
    opt_bitor(OptionGroup::Optimization, "-ffunction-sections",
              "Place each function in its own section.",
              &Job::function_data_sections, 1),
    opt_bitclr(OptionGroup::Optimization, "-fno-function-sections", nullptr,
               &Job::function_data_sections, 1),
    opt_bitor(OptionGroup::Optimization, "-fdata-sections",
              "Place each data item in its own section.",
              &Job::function_data_sections, 2),
    opt_bitclr(OptionGroup::Optimization, "-fno-data-sections", nullptr,
               &Job::function_data_sections, 2),
    opt_fn(OptionGroup::Optimization, "-ftls-model=", "MODEL",
           "Set thread-local storage model.", ArgKind::Equals,
           handle_tls_model),
    opt_fn(OptionGroup::Optimization, "-fvisibility=", "VIS",
           "Set default symbol visibility (default, hidden, protected).",
           ArgKind::Equals, handle_visibility),
    opt_flag(OptionGroup::Optimization, "-fvisibility-inlines-hidden",
             "Give inline C++ member functions hidden visibility.",
             &Job::inlines_hidden, 1),
    opt_flag(OptionGroup::Optimization, "-fno-visibility-inlines-hidden",
             nullptr, &Job::inlines_hidden, 0),
    opt_flag(OptionGroup::Optimization, "-fmerge-all-constants",
             "Let constant local objects of C++ share static storage.",
             &Job::merge_constants, 1),
    opt_flag(OptionGroup::Optimization, "-fno-merge-all-constants", nullptr,
             &Job::merge_constants, 0),
    opt_flag(OptionGroup::Optimization, "-ffreestanding",
             "Compile for a freestanding environment.", &Job::freestanding, 1),
    opt_flag(OptionGroup::Optimization, "-fno-builtin",
             "Disable implicit built-in function recognition.",
             &Job::no_builtin, 1),
    opt_fn(OptionGroup::Optimization, "-fno-builtin-", "NAME",
           "Disable implicit recognition of built-in NAME.", ArgKind::Equals,
           handle_no_builtin_name),
    opt_flag(OptionGroup::Optimization, "-fno-jump-tables",
             "Disable switch jump tables.", &Job::no_jump_tables, 1),
    opt_flag(OptionGroup::Optimization, "-fjump-tables",
             "Enable switch jump tables.", &Job::no_jump_tables, 0),
    opt_flag(OptionGroup::Optimization, "-finstrument-functions",
             "Generate instrumentation calls on function entry and exit.",
             &Job::instrument_functions, 1),
    opt_flag(OptionGroup::Optimization, "-fomit-frame-pointer",
             "Omit the frame pointer register.", &Job::omit_frame_pointer, 1),
    opt_flag(OptionGroup::Optimization, "-fno-omit-frame-pointer",
             "Keep the frame pointer register.", &Job::omit_frame_pointer, 0),
    opt_flag(OptionGroup::Optimization, "-foptimize-sibling-calls",
             "Enable tail-call optimization.", &Job::sibling_calls, 1),
    opt_flag(OptionGroup::Optimization, "-fno-optimize-sibling-calls",
             "Disable tail-call optimization.", &Job::sibling_calls, -1),
    opt_flag(OptionGroup::Optimization, "-fasynchronous-unwind-tables",
             "Generate unwind tables for all instructions.", &Job::cfi, 1),
    opt_flag(OptionGroup::Optimization, "-fno-asynchronous-unwind-tables",
             nullptr, &Job::cfi, 0),
    opt_flag(OptionGroup::Optimization, "-funwind-tables", nullptr,
             &Job::unwind_tables, 1),
    opt_flag(OptionGroup::Optimization, "-fno-unwind-tables", nullptr,
             &Job::unwind_tables, 0),
    opt_fn(OptionGroup::C, "-fsanitize=", "NAMES",
           "Check at run time: array-bounds, with -fsanitize-trap, in C++.",
           ArgKind::Equals, handle_sanitize),
    opt_fn(OptionGroup::C, "-fno-sanitize=", nullptr, nullptr, ArgKind::Equals,
           handle_sanitize),
    opt_fn(OptionGroup::C, "-fsanitize-trap=", "NAMES",
           "Trap where these checks fail.", ArgKind::Equals, handle_sanitize),
    opt_fn(OptionGroup::C, "-fno-sanitize-trap=", nullptr, nullptr,
           ArgKind::Equals, handle_sanitize),
    opt_flag(OptionGroup::C, "-fsanitize-trap", "Trap where any check fails.",
             &Job::sanitize_trap_array_bounds, 1),
    opt_flag(OptionGroup::C, "-fno-sanitize-trap", nullptr,
             &Job::sanitize_trap_array_bounds, 0),
    opt_flag(OptionGroup::C, "-fsanitize-undefined-trap-on-error", nullptr,
             &Job::sanitize_trap_array_bounds, 1),
    opt_flag(OptionGroup::C, "-fno-sanitize-undefined-trap-on-error", nullptr,
             &Job::sanitize_trap_array_bounds, 0),
    opt_flag(OptionGroup::Optimization, "-fwrapv",
             "Treat signed integer overflow as two's complement wrap.",
             &Job::wrapv, 1),
    opt_flag(OptionGroup::Optimization, "-fno-strict-overflow", nullptr,
             &Job::wrapv, 1),
    opt_flag(OptionGroup::Optimization, "-fno-wrapv", nullptr, &Job::wrapv, 0),
    opt_flag(OptionGroup::Optimization, "-fstrict-overflow", nullptr,
             &Job::wrapv, 0),
    opt_flag(OptionGroup::Optimization, "-ffinite-loops",
             "Assume loops without side effects terminate.", &Job::finite_loops,
             1),
    opt_flag(OptionGroup::Optimization, "-fno-finite-loops", nullptr,
             &Job::finite_loops, -1),
    opt_bitor(OptionGroup::Optimization, "-fcf-protection",
              "Enable control-flow protection (branch, full, return, none).",
              &Job::x64_hardening_flags, 1),
    opt_bitor(OptionGroup::Optimization, "-fcf-protection=branch", nullptr,
              &Job::x64_hardening_flags, 1),
    opt_bitor(OptionGroup::Optimization, "-fcf-protection=full", nullptr,
              &Job::x64_hardening_flags, 1),
    opt_bitclr(OptionGroup::Optimization, "-fcf-protection=none", nullptr,
               &Job::x64_hardening_flags, 1),
    opt_bitclr(OptionGroup::Optimization, "-fcf-protection=return", nullptr,
               &Job::x64_hardening_flags, 1),
    opt_fn(OptionGroup::Optimization, "-fpatchable-function-entry=", "N[,M]",
           "Generate N NOPs at function entry (M before entry point).",
           ArgKind::Equals, handle_patchable_entry),
    opt_flag(OptionGroup::Optimization, "-fstack-protector",
             "Enable stack smashing protection.", &Job::stack_protector, 1),
    opt_flag(OptionGroup::Optimization, "-fstack-protector-strong",
             "Enable strong stack smashing protection.", &Job::stack_protector,
             2),
    opt_flag(OptionGroup::Optimization, "-fstack-protector-all",
             "Enable stack smashing protection for all functions.",
             &Job::stack_protector, 3),
    opt_flag(OptionGroup::Optimization, "-fno-stack-protector", nullptr,
             &Job::stack_protector, 0),
    opt_flag(OptionGroup::Optimization, "-ftrivial-auto-var-init=zero",
             "Zero-initialize trivial automatic variables.",
             &Job::auto_variables_zero, 1),
    opt_flag(OptionGroup::Optimization, "-ftrivial-auto-var-init=uninitialized",
             nullptr, &Job::auto_variables_zero, 0),

    /* Target and architecture */
    opt_fn(OptionGroup::Target, "--target=", "TRIPLE",
           "Generate code for the given target triple.", ArgKind::Equals,
           handle_target),
    opt_fn(OptionGroup::Target, "-target", nullptr, nullptr, ArgKind::Separate,
           handle_target),
    opt_str(OptionGroup::Target, "--sysroot", "DIR",
            "Use DIR as the logical root directory for headers and libraries.",
            ArgKind::EqualsOrSeparate, &Job::sysroot),
    opt_str(OptionGroup::Target, "-isysroot", "DIR",
            "The same for headers: the SDK's directory on macOS.",
            ArgKind::JoinedOrSeparate, &Job::sysroot),
    opt_str(OptionGroup::Target, "-resource-dir", "DIR",
            "Directory for compiler resource headers.",
            ArgKind::EqualsOrSeparate, &Job::resource_dir),
    opt_fn(OptionGroup::Target, "-march=", "ARCH",
           "Target architecture or feature set.", ArgKind::Equals,
           handle_march),
    opt_fn(OptionGroup::Target, "-mcpu=", "CPU", "Target specific CPU.",
           ArgKind::Equals, handle_mcpu),
    opt_flag(OptionGroup::Target, "-mcmodel=tiny", "Use the tiny code model.",
             &Job::code_model_tiny, 1),
    opt_flag(OptionGroup::Target, "-mstrict-align",
             "Disallow unaligned memory accesses.", &Job::strict_align, 1),
    opt_flag(OptionGroup::Target, "-mgeneral-regs-only",
             "Generate code using only general-purpose registers.",
             &Job::general_regs_only, 1),
    opt_flag(OptionGroup::Target, "-mno-red-zone",
             "Disable the x86-64 red zone.", &Job::no_red_zone, 1),
    opt_flag(OptionGroup::Target, "-mred-zone", nullptr, &Job::no_red_zone, 0),
    opt_flag(OptionGroup::Target, "-mno-sse", "Disable SSE instructions.",
             &Job::no_sse, 1),
    opt_flag(OptionGroup::Target, "-msse", nullptr, &Job::no_sse, 0),
    opt_flag(OptionGroup::Target, "-mno-sse2", "Disable SSE2 instructions.",
             &Job::no_sse2, 1),
    opt_flag(OptionGroup::Target, "-msse2", nullptr, &Job::no_sse2, 0),
    opt_flag(OptionGroup::Target, "-mno-mmx", "Disable MMX instructions.",
             &Job::no_mmx, 1),
    opt_flag(OptionGroup::Target, "-mmmx", nullptr, &Job::no_mmx, 0),
    opt_fn(OptionGroup::Target, "-mmacos-version-min=", "VER",
           "Set minimum macOS deployment target version.", ArgKind::Equals,
           handle_macos_min),
    opt_fn(OptionGroup::Target, "-mmacosx-version-min=", nullptr, nullptr,
           ArgKind::Equals, handle_macos_min),
    opt_flag(OptionGroup::Target, "-mms-bitfields",
             "Use Microsoft struct bit-field layout.", &Job::ms_bitfields, 1),
    opt_flag(OptionGroup::Target, "-mno-ms-bitfields", nullptr,
             &Job::ms_bitfields, 0),
    opt_flag(OptionGroup::Target, "-municode",
             "Define UNICODE for Windows targets.", &Job::unicode, 1),
    opt_ignore(OptionGroup::Target, "-mllvm", ArgKind::Separate),
    opt_bitor(OptionGroup::Target, "-mfunction-return=thunk-extern", nullptr,
              &Job::x64_hardening_flags, 2),
    opt_bitclr(OptionGroup::Target, "-mfunction-return=keep", nullptr,
               &Job::x64_hardening_flags, 2),
    opt_bitor(OptionGroup::Target, "-mretpoline-external-thunk", nullptr,
              &Job::x64_hardening_flags, 4),
    opt_bitor(OptionGroup::Target, "-mindirect-branch-cs-prefix", nullptr,
              &Job::x64_hardening_flags, 8),
    opt_flag(OptionGroup::Target, "-mstack-protector-guard=sysreg", nullptr,
             &Job::stack_protector_guard_sysreg, 1),
    opt_flag(OptionGroup::Target, "-mstack-protector-guard=global", nullptr,
             &Job::stack_protector_guard_sysreg, 0),
    opt_atoi(OptionGroup::Target, "-mstack-protector-guard-offset=", nullptr,
             nullptr, &Job::stack_protector_guard_offset),
    opt_fn(OptionGroup::Target, "-mstack-protector-guard-reg=", nullptr,
           nullptr, ArgKind::Equals, handle_sp_guard_reg),
    opt_str(OptionGroup::Target, "-mstack-protector-guard-symbol=", nullptr,
            nullptr, ArgKind::Equals, &Job::stack_protector_guard_symbol),

    /* GCC-only options rejected to match clang cc-option probes */
    opt_gcc_only("--param"),
    opt_gcc_only("-fdiagnostics-show-context"),
    opt_gcc_only("-falign-jumps"),
    opt_gcc_only("-finline-stringops"),
    opt_gcc_only("-fno-allow-store-data-races"),
    opt_gcc_only("-fallow-store-data-races"),
    opt_gcc_only("-fzero-init-padding-bits"),
    opt_gcc_only("-fmin-function-alignment"),
    opt_gcc_only("-mnop-mcount"),
    opt_gcc_only("-mrecord-mcount"),
    opt_gcc_only("-fconserve-stack"),
    opt_gcc_only("-fno-var-tracking-assignments"),
    opt_gcc_only("-mpreferred-stack-boundary"),
    opt_gcc_only("-mindirect-branch=", ArgKind::Equals),
    opt_gcc_only("-mindirect-branch-register"),

    /* Debug information */
    opt_fn(OptionGroup::Debug, "-g", nullptr, "Generate debug information.",
           ArgKind::Flag, handle_debug_flag),
    opt_flag(OptionGroup::Debug, "-g0", "Disable debug information.",
             &Job::debug, 0),
    opt_fn(OptionGroup::Debug, "-g1", nullptr, nullptr, ArgKind::Flag,
           handle_debug_flag),
    opt_fn(OptionGroup::Debug, "-g2", nullptr, nullptr, ArgKind::Flag,
           handle_debug_flag),
    opt_fn(OptionGroup::Debug, "-g3", nullptr, nullptr, ArgKind::Flag,
           handle_debug_flag),
    opt_fn(OptionGroup::Debug, "-gline-tables-only", nullptr,
           "Emit debug line number tables only.", ArgKind::Flag,
           handle_debug_flag),
    opt_fn(OptionGroup::Debug, "-glldb", nullptr, nullptr, ArgKind::Flag,
           handle_debug_flag),
    opt_fn(OptionGroup::Debug, "-gfull", nullptr, nullptr, ArgKind::Flag,
           handle_debug_flag),
    opt_fn(OptionGroup::Debug, "-ggdb", nullptr, nullptr, ArgKind::Prefix,
           handle_debug_flag),
    opt_fn(OptionGroup::Debug, "-gdwarf", nullptr,
           "Generate DWARF debug information (-gdwarf-2..5).", ArgKind::Prefix,
           handle_debug_flag),
    opt_str(OptionGroup::Debug, "-fdebug-compilation-dir=", "DIR",
            "Set the compilation directory recorded in debug info.",
            ArgKind::Equals, &Job::debug_compilation_dir),
    opt_str(OptionGroup::Debug, "-dwarf-debug-producer", nullptr, nullptr,
            ArgKind::Separate, &Job::dwarf_producer, true),

    /* Precompiled headers */
    opt_fn(OptionGroup::Pch, "-emit-pch", nullptr,
           "Generate a precompiled header recipe.", ArgKind::Flag,
           handle_emit_pch),
    opt_str(OptionGroup::Pch, "-include-pch", "FILE",
            "Include a precompiled header file.", ArgKind::Separate,
            &Job::pch_path),
    opt_flag(OptionGroup::Pch, "-ignore-pch",
             "Ignore -include-pch and parse headers directly.",
             &Job::pch_ignore, 1),
    opt_flag(OptionGroup::Pch, "-fpch-validate-input-files-content", nullptr,
             &Job::pch_content, 1, true),
    opt_flag(OptionGroup::Pch, "-fno-validate-pch", nullptr,
             &Job::pch_no_validate, 1, true),
    /* (as -fmodules: a header is read as text) */
    opt_ignore(OptionGroup::Cxx, "-fcxx-modules"),
    opt_ignore(OptionGroup::Cxx, "-fno-cxx-modules"),
    opt_ignore(OptionGroup::Pch, "-fpch-codegen"),
    opt_ignore(OptionGroup::Pch, "-fpch-debuginfo"),
    opt_ignore(OptionGroup::Pch, "-fno-pch-codegen"),
    opt_ignore(OptionGroup::Pch, "-fno-pch-debuginfo"),
    opt_ignore(OptionGroup::Pch, "-building-pch-with-obj"),
    opt_ignore(OptionGroup::Pch, "-fpch-instantiate-templates"),
    opt_ignore(OptionGroup::Pch, "-fno-pch-timestamp"),

    /* C++20 modules (module-interface.cpp; the front end reads the first two
       itself: is_cxx_argument) */
    opt_help(OptionGroup::Cxx, "-fmodule-file=", "NAME=FILE",
             "Import module NAME from the module file FILE."),
    opt_help(OptionGroup::Cxx, "-fprebuilt-module-path=", "DIR",
             "Look for the module files of imports in DIR."),
    opt_flag(OptionGroup::Cxx, "--precompile",
             "Write only the module file of a module unit.", &Job::precompile,
             1),
    opt_fn(OptionGroup::Cxx, "-fmodule-output", nullptr,
           "Write the module file of a module unit beside its object.",
           ArgKind::Flag, handle_module_output),
    opt_fn(OptionGroup::Cxx, "-fmodule-output=", "FILE",
           "Write the module file of a module unit to FILE.", ArgKind::Equals,
           handle_module_output),

    /* Linker forwarding (parsed by vlink) */
    opt_help(OptionGroup::Link, "-Wl,ARG,...", nullptr,
             "Forward comma-separated arguments to the linker (vlink)."),
    opt_help(OptionGroup::Link, "-Xlinker", "ARG",
             "Forward ARG to the linker (vlink)."),
    opt_help(OptionGroup::Link, "-L", "DIR",
             "Add DIR to the linker library search path."),
    opt_help(OptionGroup::Link, "-l", "NAME", "Link with library NAME."),

    /* Developer and IR inspection (hidden; shown with --help-hidden) */
    opt_str(OptionGroup::Developer, "--cmp", "PATH",
            "Compare preprocessed token stream against PATH.",
            ArgKind::Separate, &Job::compare_file, true),
    opt_fn(OptionGroup::Developer, "--lint", nullptr,
           "Run front-end style and naming checks.", ArgKind::Flag, handle_lint,
           true),
    opt_fn(OptionGroup::Developer, "--vcc-layout-checks", nullptr,
           "Dump struct/union layout checks.", ArgKind::Flag,
           handle_layout_checks, true),
    opt_flag(OptionGroup::Developer, "--vcc-tokhash",
             "Compute and print preprocessed token hash.", &Job::token_hash, 1,
             true),
    opt_fn(OptionGroup::Developer, "--vcc-tokcount", nullptr,
           "Count preprocessed tokens without hashing.", ArgKind::Flag,
           handle_tokcount, true),
    opt_flag(OptionGroup::Developer, "--vcc-cmp-nocache",
             "Disable reference token-hash cache in --cmp mode.",
             &Job::compare_no_cache, 1, true),
    opt_flag(OptionGroup::Developer, "-fvcc-time",
             "Report job timing on stderr.", &Job::report_time, 1, true),
    opt_atoi(OptionGroup::Developer, "-fvcc-threads=", "N",
             "Set codegen helper thread count.", &Job::codegen_threads, true),
    opt_str(OptionGroup::Developer, "-fvcc-fail-walk=", "NAME",
            "Fail as out of memory in the walk of function NAME (for tests).",
            ArgKind::Equals, &Job::fail_walk, true),
    opt_help(OptionGroup::Developer, "-fcxx-dump=", "WHAT",
             "Dump C++ front-end phase output (-fcxx-dump=help lists them).",
             true),
    opt_help(OptionGroup::Developer, "-f[no-]vir-verify", nullptr,
             "Verify VIR invariants after passes.", true),
    opt_help(OptionGroup::Developer, "-f[no-]vir-reread", nullptr,
             "Generate code from the unit written as bytes and read back.",
             true),
    opt_help(OptionGroup::Developer, "-f[no-]vir-dump", nullptr,
             "Dump VIR before and after optimization.", true),
    opt_help(OptionGroup::Developer, "-fvir-passes=", "SPEC",
             "Select VIR optimization passes to run.", true),
    opt_help(OptionGroup::Developer, "-fvir-dump-after=", "PASS",
             "Dump VIR after PASS.", true),
    opt_help(OptionGroup::Developer, "-fvir-bisect-limit=", "N",
             "Bisect VIR transformations up to limit N.", true),
    opt_help(OptionGroup::Developer, "-fvir-probe=", "MASK",
             "Insert probe NOPs after allocator edits matching MASK.", true),
});

/* the exact-match Flag and Separate options, by spelling */

constexpr size_t spelling_length(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

constexpr common::FixedHashIndex<512> make_exact_index()
{
    common::FixedHashIndex<512> index;
    for (uint32_t i = 0; i < option_defs.size(); i++) {
        const OptionDef &opt = option_defs[i];
        if (opt.arg == ArgKind::Flag || opt.arg == ArgKind::Separate)
            index.insert(common::hash_spelling(opt.spelling,
                                               spelling_length(opt.spelling)),
                         i);
    }
    return index;
}

static constexpr auto exact_index = make_exact_index();

const OptionDef *exact_option_find(const char *arg)
{
    uint32_t at = exact_index.find(
        common::hash_spelling(arg, strlen(arg)),
        [&](uint32_t i) { return !strcmp(option_defs[i].spelling, arg); });
    if (at == common::no_index)
        return nullptr;
    return &option_defs[at];
}

/* Apply a matched OptionDef to job.  Returns false on error (job->status set). */
bool apply_option(Job *job, const OptionDef &opt, const char *arg,
                  const char *val)
{
    switch (opt.store) {
    case StoreKind::None:
        return true;
    case StoreKind::SetInt:
        job->*opt.int_field = opt.value;
        return true;
    case StoreKind::BitOr:
        job->*opt.int_field |= opt.value;
        return true;
    case StoreKind::BitClear:
        job->*opt.int_field &= ~opt.value;
        return true;
    case StoreKind::SetStr:
        job->*opt.str_field = val;
        return true;
    case StoreKind::SetAtoi:
        job->*opt.int_field = atoi(val);
        return true;
    case StoreKind::SetLimit: {
        int n = atoi(val);
        if (!n)
            n = -1;
        job->*opt.int_field = n;
        return true;
    }
    case StoreKind::Handler:
        return opt.handler(job, arg, val);
    case StoreKind::Unsupported:
        dprintf(job->errfd, "vcc: error: %s is not supported\n", arg);
        job->status = 2;
        return false;
    case StoreKind::RejectedGcc:
        dprintf(job->errfd, "clang: error: unknown argument: '%s'\n", arg);
        job->status = 1;
        return false;
    }
    return true;
}

/* the last word is an option whose value should follow */
void missing_value_report(Job *job, const char *a)
{
    dprintf(job->errfd,
            "vcc: error: argument to '%s' is missing (expected 1 value)\n", a);
    job->status = 1;
}

/* Match non-exact options (JoinedOrSeparate, Equals, EqualsOrSeparate, Prefix). */
int match_prefix_option(Job *job, const char *a, int &i, int argc, char **argv)
{
    for (const auto &opt : option_defs) {
        if (opt.arg == ArgKind::Flag || opt.arg == ArgKind::Separate ||
            opt.arg == ArgKind::HelpOnly)
            continue;
        size_t n = strlen(opt.spelling);
        if (strncmp(a, opt.spelling, n))
            continue;
        const char *val = nullptr;
        switch (opt.arg) {
        case ArgKind::Equals:
        case ArgKind::Prefix:
            val = a + n;
            break;
        case ArgKind::JoinedOrSeparate:
            if (a[n])
                val = a + n;
            else if (i + 1 < argc)
                val = argv[++i];
            else {
                missing_value_report(job, a);
                return -1;
            }
            break;
        case ArgKind::EqualsOrSeparate:
            if (a[n] == '=')
                val = a + n + 1;
            else if (a[n])
                continue;
            else if (i + 1 < argc)
                val = argv[++i];
            else {
                missing_value_report(job, a);
                return -1;
            }
            break;
        case ArgKind::Flag:
        case ArgKind::Separate:
        case ArgKind::HelpOnly:
            continue;
        }
        if (!apply_option(job, opt, a, val))
            return -1;
        return 1;
    }
    return 0;
}

/* -------------------------------------------------------------------------
 * Input file suffixes, warning forwarding, and C++ argument forwarding
 * ------------------------------------------------------------------------- */

/* the entry of `suffixes` that `path` ends in, after at least one byte, or
   nullptr */
template <size_t N>
const char *matching_suffix(const char *path,
                            const std::array<const char *, N> &suffixes)
{
    size_t l = strlen(path);
    for (const auto *entry : suffixes) {
        size_t n = strlen(entry);
        if (l > n && !strcmp(path + l - n, entry))
            return entry;
    }
    return nullptr;
}

} // namespace

bool has_module_suffix(const char *path)
{
    static constexpr auto module_sfx =
        std::to_array<const char *const>({".cppm", ".ccm", ".cxxm", ".c++m"});
    return matching_suffix(path, module_sfx) != nullptr;
}

bool has_module_file_suffix(const char *path)
{
    static constexpr auto module_file_sfx =
        std::to_array<const char *const>({".pcm"});
    return matching_suffix(path, module_file_sfx) != nullptr;
}

namespace
{

bool has_cxx_suffix(const char *path)
{
    if (has_module_suffix(path) || has_module_file_suffix(path))
        return true;
    static constexpr auto cxx_sfx = std::to_array<const char *const>(
        {".cpp", ".cp", ".cc", ".cxx", ".c++", ".C", ".hpp", ".hh", ".hxx",
         ".ii", ".mm", ".mii"});
    return matching_suffix(path, cxx_sfx) != nullptr;
}

bool input_is_source(const char *a)
{
    static constexpr auto sfx = std::to_array<const char *const>(
        {".c",  ".h",   ".i",  ".S",   ".s",   ".sx", ".dts",
         ".cp", ".cpp", ".cc", ".cxx", ".c++", ".C",  ".hpp",
         ".hh", ".hxx", ".ii", ".rs",  ".mm",  ".mii"});
    return has_module_suffix(a) || has_module_file_suffix(a) ||
           matching_suffix(a, sfx) != nullptr;
}

/* the C++ front end's own developer options; -fcxx-exceptions and
   -fcxx-modules are clang's, in the table */
bool is_front_end_option(const char *a)
{
    if (!strncmp(a, "-fmodule-file=", 14) ||
        !strncmp(a, "-fprebuilt-module-path=", 23))
        return true;
    return !strncmp(a, "-fcxx-", 6) && strcmp(a, "-fcxx-exceptions") != 0 &&
           strcmp(a, "-fcxx-modules") != 0;
}

bool is_cxx_argument(const char *a)
{
    static constexpr auto exact = std::to_array<const char *const>({
        "-w",
        "-pedantic",
        "--pedantic",
        "-pedantic-errors",
        "--pedantic-errors",
        "-fms-extensions",
        "-fno-ms-extensions",
        "-fms-compatibility",
        "-faligned-new",
        "-fno-aligned-new",
        "-faligned-allocation",
        "-fno-aligned-allocation",
        "-fsized-deallocation",
        "-fno-sized-deallocation",
        "-fcheck-uninstantiated-templates",
        "-fno-check-uninstantiated-templates",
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
           is_front_end_option(a) || cplusplus::limit_name_length(a) ||
           !strncmp(a, "-fsanitize-address-field-padding=", 33);
}

bool handle_warning_option(Job *job, const char *a, int argc)
{
    if (a[0] != '-' || /* (MWAWCell.cxx is an input) */
        !((a[1] == 'W' && a[2] && a[3] != ',') || !strcmp(a, "-w") ||
          strstr(a, "-pedantic") == a + (a[1] == '-')))
        return false;

    if (const std::string_view frame = "-Wframe-larger-than=";
        std::string_view(a).starts_with(frame)) {
        const char *number = a + frame.size();
        char *end = nullptr;
        errno = 0;
        job->frame_size_limit = strtoull(number, &end, 10);
        if (*number < '0' || *number > '9' || *end || errno) {
            dprintf(job->errfd, "vcc: error: invalid argument '%s' to '%s'\n",
                    number, frame.data());
            job->status = 2;
        }
        job->frame_size_limited = 1;
    }
    if (!job->warning_arguments)
        job->warning_arguments =
            static_cast<const char **>(calloc(static_cast<size_t>(argc) * 2 + 1,
                                              sizeof(*job->warning_arguments)));
    if (!strcmp(a, "-pedantic") || !strcmp(a, "--pedantic")) {
        job->warning_arguments[job->warning_argument_count++] = "-Wpedantic";
    } else if (!strcmp(a, "-pedantic-errors") ||
               !strcmp(a, "--pedantic-errors")) {
        job->warning_arguments[job->warning_argument_count++] = "-Wpedantic";
        job->warning_arguments[job->warning_argument_count++] =
            "-Werror=pedantic";
    } else if (a[1] == 'W' || a[1] == 'w') {
        job->warning_arguments[job->warning_argument_count++] = a;
    }

    if (!strcmp(a, "-Wno-implicit-int") ||
        !strcmp(a, "-Wno-error=implicit-int")) {
        job->allow_implicit_int = 1;
        return true;
    }
    if (!strcmp(a, "-Wno-implicit-function-declaration") ||
        !strcmp(a, "-Wno-error=implicit-function-declaration")) {
        job->allow_implicit_function = 1;
        return true;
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
    return true;
}

/* true: the argument is an input, and now the main file */
bool parse_input_file(Job *job, const char *a)
{
    if (!strcmp(a, "-")) {
        job->main_file = a;
        return true;
    }
    if (a[0] == '-' || !a[0] || (!job->language_given && !input_is_source(a)))
        return false;

    size_t l = strlen(a);
    job->main_file = a;
    if ((l > 2 && !strcmp(a + l - 2, ".S")) ||
        (l > 3 && !strcmp(a + l - 3, ".sx")))
        job->asm_mode = 1;
    if (l > 2 && !strcmp(a + l - 2, ".s") && job->raw_assembler < 0)
        job->raw_assembler = 1;
    if (!job->language_given)
        job->rust = l > 3 && !strcmp(a + l - 3, ".rs");
    if (!job->language_given)
        job->module_file_input = has_module_file_suffix(a);
    if (!job->language_given)
        job->module_unit =
            static_cast<int>(has_module_suffix(a) || job->module_file_input);
    if (!job->language_given)
        job->objective_cxx =
            static_cast<int>((l > 3 && !strcmp(a + l - 3, ".mm")) ||
                             (l > 4 && !strcmp(a + l - 4, ".mii")));
    if (!job->language_given && has_cxx_suffix(a) && !(job->cxx > 0))
        job->cxx = -1;
    return true;
}

void resolve_cxx_default_standard(Job *job)
{
    if (job->cxx < 0 || (job->cxx > 0 && !job->cxx_given)) {
        job->cxx = 20;
        job->strict_standard = 0;
    }
    if (job->cxx_given && job->cxx > 0 && !job->language_given &&
        job->main_file && job->main_file[0] != '-' &&
        !has_cxx_suffix(job->main_file))
        job->cxx = 0;
    job->pp_options.cxx = job->cxx;
}

/* -------------------------------------------------------------------------
 * --help table and printer (generated directly from option_defs)
 * ------------------------------------------------------------------------- */

struct GroupInfo {
    OptionGroup group;
    const char *title;
    bool hidden;
};

static constexpr auto option_groups = std::to_array<GroupInfo>({
    {.group = OptionGroup::Modes,
     .title = "Compilation modes and output",
     .hidden = false},
    {.group = OptionGroup::Preprocessor,
     .title = "Preprocessor and include paths",
     .hidden = false},
    {.group = OptionGroup::Language,
     .title = "Language standards and dialect (common)",
     .hidden = false},
    {.group = OptionGroup::C, .title = "C language options", .hidden = false},
    {.group = OptionGroup::Cxx,
     .title = "C++ language options",
     .hidden = false},
    {.group = OptionGroup::Diagnostics,
     .title = "Diagnostics and warnings",
     .hidden = false},
    {.group = OptionGroup::Optimization,
     .title = "Optimization and code generation",
     .hidden = false},
    {.group = OptionGroup::Target,
     .title = "Target and architecture",
     .hidden = false},
    {.group = OptionGroup::Debug,
     .title = "Debug information",
     .hidden = false},
    {.group = OptionGroup::Pch,
     .title = "Precompiled headers",
     .hidden = false},
    {.group = OptionGroup::Link,
     .title = "Link driver (Linux / MinGW)",
     .hidden = false},
    {.group = OptionGroup::Developer,
     .title = "Developer and IR inspection",
     .hidden = true},
});

bool help_use_color(FILE *out)
{
    int fd = fileno(out);
    if (fd < 0 || !isatty(fd))
        return false;
    const char *no_color = getenv("NO_COLOR");
    if (no_color && *no_color)
        return false;
    const char *term = getenv("TERM");
    return !term || strcmp(term, "dumb") != 0;
}

void print_option_line(FILE *out, const OptionHelp &opt, bool color)
{
    constexpr const char *c_flag = "\033[1;32m";
    constexpr const char *c_meta = "\033[33m";
    constexpr const char *c_reset = "\033[0m";

    size_t visible = 2 + strlen(opt.spelling);
    const char *sep = "";
    if (opt.metavar) {
        size_t len = strlen(opt.spelling);
        char last = '\0';
        if (len > 0)
            last = opt.spelling[len - 1];
        if (last != '=' && last != ',')
            sep = " ";
        visible += strlen(sep) + strlen(opt.metavar);
    }

    if (color) {
        fprintf(out, "  %s%s%s", c_flag, opt.spelling, c_reset);
        if (opt.metavar)
            fprintf(out, "%s%s%s%s", sep, c_meta, opt.metavar, c_reset);
    } else {
        fprintf(out, "  %s", opt.spelling);
        if (opt.metavar)
            fprintf(out, "%s%s", sep, opt.metavar);
    }

    if (visible < 34) {
        fprintf(out, "%*s %s\n", static_cast<int>(34 - visible), "",
                opt.description);
    } else {
        fprintf(out, "\n%34s %s\n", "", opt.description);
    }
}

struct HelpTable {
    std::array<OptionHelp, option_defs.size()> entries{};
    size_t count = 0;

    constexpr HelpTable()
    {
        for (const auto &opt : option_defs) {
            if (!opt.description)
                continue;
            entries[count++] = {.group = opt.group,
                                .spelling = opt.spelling,
                                .metavar = opt.metavar,
                                .description = opt.description,
                                .hidden = opt.hidden};
        }
    }
};

static constexpr HelpTable help_entries{};

} // namespace

const OptionHelp *compiler_options_table(size_t *count)
{
    if (count)
        *count = help_entries.count;
    return help_entries.entries.data();
}

void compiler_options_print(bool show_hidden, FILE *out)
{
    if (!out)
        out = stdout;
    bool color = help_use_color(out);
    constexpr const char *c_group = "\033[1;36m";
    constexpr const char *c_dim = "\033[2m";
    constexpr const char *c_reset = "\033[0m";

    for (const auto &grp : option_groups) {
        if (grp.hidden && !show_hidden)
            continue;
        if (color)
            fprintf(out, "\n%s%s:%s\n", c_group, grp.title, c_reset);
        else
            fprintf(out, "\n%s:\n", grp.title);
        for (size_t i = 0; i < help_entries.count; i++) {
            const auto &opt = help_entries.entries[i];
            if (opt.group != grp.group)
                continue;
            if (opt.hidden && !show_hidden)
                continue;
            print_option_line(out, opt, color);
        }
    }
    if (!show_hidden) {
        if (color)
            fprintf(out,
                    "\n%sUse --help-hidden to also show developer and IR "
                    "inspection options.%s\n",
                    c_dim, c_reset);
        else
            fputs("\nUse --help-hidden to also show developer and IR "
                  "inspection options.\n",
                  out);
    }
}

/* the target --version and -v name */
const char *selected_triple(const driver::Job &job)
{
    if (job.target_name)
        return job.target_name;
    if (job.target_x64)
        return "x86_64-unknown-linux-gnu";
    if (job.darwin)
        return "arm64-apple-darwin";
    return "aarch64-unknown-linux-gnu";
}

bool option_value_follows(const char *a)
{
    for (const auto &opt : option_defs)
        if ((opt.arg == ArgKind::Separate ||
             opt.arg == ArgKind::JoinedOrSeparate ||
             opt.arg == ArgKind::EqualsOrSeparate) &&
            !strcmp(a, opt.spelling))
            return true;
    return false;
}

/* 0 to continue; 1 to end the job (job->status is set). */
VNOINLINE int cmdline_parse(driver::Job *job, int argc, char **argv)
{
    /* Unwrap -Xclang X into X (CMake PCH passes -Xclang -include -Xclang F),
       and -Xpreprocessor X. */
    common::AutoFree unwrapped = static_cast<char **>(
        calloc(static_cast<size_t>(argc) + 1, sizeof(char *)));
    if (!unwrapped)
        common::out_of_memory();
    int unwrapped_count = 0;
    for (int k = 0; k < argc; k++) {
        if (k && k + 1 < argc &&
            (!strcmp(argv[k], "-Xclang") || !strcmp(argv[k], "-Xpreprocessor")))
            k++;
        unwrapped[unwrapped_count++] = argv[k];
    }
    argv = unwrapped;
    argc = unwrapped_count;
    if (job->input_words) {
        memcpy(job->input_words->words, argv,
               static_cast<size_t>(argc) * sizeof(*argv));
        job->input_words->count = argc;
    }

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        unimplemented_option_note(job, a);
        if (is_cxx_argument(a)) {
            if (!job->cxx_arguments)
                job->cxx_arguments = static_cast<const char **>(
                    calloc(static_cast<size_t>(argc) + 1,
                           sizeof(*job->cxx_arguments)));
            job->cxx_arguments[job->cxx_argument_count++] = a;
            /* the front end's own developer options: nothing here */
            if (is_front_end_option(a))
                continue;
            /* (the C++ front end reads it; a C file takes it and clang
               checks its value all the same) */
            if (size_t name = cplusplus::limit_name_length(a)) {
                uint32_t limit = 0;
                if (cplusplus::limit_value(a, limit))
                    continue;
                dprintf(2,
                        "vcc: error: invalid integral value '%s' in "
                        "'%.*s=%s'\n",
                        a + name + 1, static_cast<int>(name), a, a + name + 1);
                job->status = 1;
                return 1;
            }
        }

        /* 1. O(1) exact-match table lookup (Flag & Separate). */
        if (const OptionDef *opt = exact_option_find(a)) {
            const char *val = nullptr;
            if (opt->arg == ArgKind::Separate) {
                if (i + 1 >= argc) {
                    missing_value_report(job, a);
                    return 1;
                }
                val = argv[++i];
            }
            if (!apply_option(job, *opt, a, val))
                return 1;
            continue;
        }

        /* 2. Warning flags (-W*, -w, -pedantic*). */
        if (handle_warning_option(job, a, argc)) {
            if (job->status)
                return 1;
            continue;
        }

        /* 3. Prefix / =VALUE / JoinedOrSeparate options from the same table. */
        int first = i;
        int pm = match_prefix_option(job, a, i, argc, argv);
        if (pm < 0)
            return 1;
        if (pm > 0) {
            if (job->input_words && !strncmp(a, "-x", 2))
                for (int k = first; k <= i; k++)
                    job->input_words->kinds[k] = InputWordKind::Language;
            continue;
        }

        /* 4. VIR / optimization -f* flags (optimization.cpp). */
        if (driver::optimization_option(job, a))
            continue;

        /* 5. An option vcc does not know, with its value. */
        if (driver::option_takes_value(a)) {
            if (i + 1 >= argc) {
                missing_value_report(job, a);
                return 1;
            }
            i++;
            continue;
        }

        /* (job_run has read the response files there are) */
        if (a[0] == '@') {
            dprintf(job->errfd, "vcc: error: no such file or directory: '%s'\n",
                    a);
            job->status = 1;
            return 1;
        }

        if (a[0] == '-' && a[1] && !is_clang_option(a) && !is_cxx_argument(a)) {
            dprintf(job->errfd, "clang: error: unknown argument: '%s'\n", a);
            job->status = 1;
            return 1;
        }

        /* 6. Input file path or '-'. */
        if (parse_input_file(job, a) && job->input_words) {
            job->input_words->kinds[i] = InputWordKind::Input;
            job->input_words->inputs++;
        }
    }

    resolve_cxx_default_standard(job);
    return 0;
}

/* -print-resource-dir: -resource-dir's, or the one whose include/ this
   compiler searches (searchpath.cpp) */
static void resource_dir_print(driver::Job *job, int outfd)
{
    if (job->resource_dir) {
        dprintf(outfd, "%s\n", job->resource_dir);
        return;
    }
#ifdef VCC_RESDIR
    const char *include = VCC_RESDIR;
    dprintf(outfd, "%.*s\n", static_cast<int>(strrchr(include, '/') - include),
            include);
#else
    dprintf(job->errfd, "vcc: error: this compiler has no resource "
                        "directory\n");
    job->status = 1;
#endif
}

/* Check for invalid option values or missing input.  0 to continue; 1 to end. */
int cmdline_check(driver::Job *job, int outfd)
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
        const char *text = ld::version_text;
        if (job->linker_version == 2)
            text = ld::help_text;
        dprintf(outfd, "%s", text);
        job->status = 0;
        return 1;
    }
    if (job->print_triple) {
        dprintf(outfd, "%s\n", selected_triple(*job));
        job->status = 0;
        return 1;
    }
    if (job->print_targets) {
        /* (clang's form, which emcc reads for wasm32) */
        dprintf(outfd, "%s",
                "\n  Registered Targets:\n"
                "    aarch64 - AArch64 (little endian)\n"
                "    wasm32  - WebAssembly 32-bit\n"
                "    wasm64  - WebAssembly 64-bit\n"
                "    x86-64  - 64-bit X86: EM64T and AMD64\n");
        job->status = 0;
        return 1;
    }
    if (job->version || (!job->main_file && job->verbose)) {
        const char *selected = selected_triple(*job);
        /* (the same text, as clang: Emscripten's CMake reads the one of -v) */
        int to = job->errfd;
        if (job->version)
            to = outfd;
        dprintf(to,
                "vcc clang version 23.1.6 (vcc 1.0)\nTarget: %s\nThread "
                "model: posix\n",
                selected);
        job->status = 0;
        return 1;
    }
    if (job->print_resource_dir) {
        job->status = 0;
        resource_dir_print(job, outfd);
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

} // extern "C++"
