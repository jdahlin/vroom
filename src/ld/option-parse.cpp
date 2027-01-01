/* Command-line parsing (ld_arguments_parse) and library search. */
module;

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- main link ---------------- */

static void usage_error_report(ld::Context *ctx, const char *a)
{
    ld::error_report(ctx, "unknown argument: %s", a);
}

/* -lNAME: libNAME.a in the -L directories in order (only static archives: no
 * dynamic linking yet, so as lld under -Bstatic); -l:FILE takes FILE as is */
/* -L's, --version-script's and --wrap's arguments, in order */
static void path_append(ld::Vector<const char *> &paths, const char *path)
{
    paths.push_back(path);
}

const char *library_find(ld::Context *ctx, const char *name)
{
    for (const auto *library_directory : ctx->options.library_directories) {
        const char *d = library_directory;
        size_t n = strlen(d) + strlen(name) + 8;
        char *p = static_cast<char *>(ld::region_alloc(n));

        if (name[0] == ':')
            snprintf(p, n, "%s/%s", d, name + 1);
        else if (!ctx->options.static_libraries_only) {
            snprintf(p, n, "%s/lib%s.so", d, name);
            if (ld::input_is_there(ld::files_given, ctx->options.directory_fd,
                                   p))
                return p;
            snprintf(p, n, "%s/lib%s.a", d, name);
        } else
            snprintf(p, n, "%s/lib%s.a", d, name);
        if (ld::input_is_there(ld::files_given, ctx->options.directory_fd, p))
            return p;
    }
    return nullptr;
}

void options_reset(ld::Context *ctx)
{
    ctx->options.max_page_size =
        0; /* (default by machine once the inputs are read: arm64 64 KB, x86-64 4 KB, as lld) */
    ctx->options.relax = true;
    ctx->options.comment = "Linker: vld (vroom)";
}

void library_add(ld::Context *ctx, const char *name, bool whole)
{
    const char *f = ld::library_find(ctx, name);

    if (f)
        ld::input_add(ctx, f, whole);
    else
        ld::error_report(ctx, "unable to find library -l%s", name);
}

void input_add(ld::Context *ctx, const char *path, bool whole)
{
    ctx->options.inputs.push_back(
        VCC_LITERAL(ld::InputArgument, .path = path, .whole = whole,
                    .as_needed = ctx->options.as_needed,
                    .static_only = ctx->options.static_libraries_only,
                    .binary = ctx->options.inputs_are_data));
}

void run_path_add(ld::Context *ctx, const char *path)
{
    if (ctx->options.rpath) {
        size_t had = strlen(ctx->options.rpath), more = strlen(path);
        char *joined = static_cast<char *>(ld::region_alloc(had + more + 2));
        memcpy(joined, ctx->options.rpath, had);
        joined[had] = ':';
        memcpy(joined + had + 1, path, more + 1);
        path = joined;
    }
    ctx->options.rpath = path;
}

void options_finish(ld::Context *ctx)
{
    if (!ctx->options.output_path)
        ctx->options.output_path = "a.out";
    if (ctx->options.nmagic) /* lld: -n ignores -z max-page-size */
        ctx->options.max_page_size = 1;
}

bool arguments_parse(ld::Context *ctx, int argc, char **argv)
{
    bool whole = false;
    const char *single = nullptr; /* the option last given a second dash */
    ld::options_reset(ctx);
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = nullptr;
        if (a[0] != '-' || !a[1]) {
            ld::input_add(ctx, a, whole);
            continue;
        }
        if (!strcmp(a, "-o") && i + 1 < argc) {
            ctx->options.output_path = argv[++i];
            continue;
        }
        if (!strncmp(a, "-o", 2) && a[2]) {
            ctx->options.output_path = a + 2;
            continue;
        }
        if (!strcmp(a, "-r") || !strcmp(a, "--relocatable") ||
            !strcmp(a, "-i")) {
            ctx->options.relocatable = true;
            continue;
        }
        if (!strcmp(a, "-shared") || !strcmp(a, "--shared") ||
            !strcmp(a, "-Bshareable")) {
            ctx->options.shared = true;
            continue;
        }
        if (!strcmp(a, "-Bsymbolic") || !strcmp(a, "--Bsymbolic")) {
            ctx->options.bsymbolic = true;
            ctx->options.bsymbolic_functions = false;
            continue;
        }
        if (!strcmp(a, "-Bsymbolic-functions") ||
            !strcmp(a, "--Bsymbolic-functions")) {
            ctx->options.bsymbolic = false;
            ctx->options.bsymbolic_functions = true;
            continue;
        }
        if (!strcmp(a, "-Bno-symbolic") || !strcmp(a, "--Bno-symbolic")) {
            ctx->options.bsymbolic = false;
            ctx->options.bsymbolic_functions = false;
            continue;
        }
        if (!strcmp(a, "--noinhibit-exec") || !strcmp(a, "-noinhibit-exec")) {
            ctx->options.noinhibit_exec = true;
            continue;
        }
        if (!strcmp(a, "--whole-archive") || !strcmp(a, "-whole-archive")) {
            whole = true;
            continue;
        }
        if (!strcmp(a, "--no-whole-archive") ||
            !strcmp(a, "-no-whole-archive")) {
            whole = false;
            continue;
        }
        if (!strcmp(a, "--start-group") || !strcmp(a, "--end-group") ||
            !strcmp(a, "-(") || !strcmp(a, "-)"))
            continue;
        if (!strcmp(a, "--pic-veneer")) {
            ctx->options.pic_veneers = true;
            continue;
        }
        if (!strcmp(a, "--eh-frame-hdr")) {
            ctx->options.eh_frame_header = true;
            continue;
        }
        if (!strcmp(a, "--no-eh-frame-hdr")) {
            ctx->options.eh_frame_header = false;
            continue;
        }
        /* (--allow-shlib-undefined: a shared input's own undefined symbols
           are not checked) */
        if (!strcmp(a, "-EL") || !strcmp(a, "--no-undefined-version") ||
            !strcmp(a, "--allow-shlib-undefined"))
            continue;
        if (!strcmp(a, "--no-undefined") || !strcmp(a, "-zdefs")) {
            ctx->options.no_undefined = true;
            continue;
        }
        if (!strcmp(a, "-X") || !strcmp(a, "--discard-locals")) {
            ctx->options.discard_locals = true;
            continue;
        }
        if (!strcmp(a, "-x") || !strcmp(a, "--discard-all")) {
            ctx->options.discard_all = true;
            continue;
        }
        if (!strcmp(a, "-S") || !strcmp(a, "--strip-debug")) {
            ctx->options.strip_debug = true;
            continue;
        }
        /* (the debug sections and the local symbols go; the globals' .symtab stays,
           which lld drops too: TODO: #1878) */
        if (!strcmp(a, "-s") || !strcmp(a, "--strip-all")) {
            ctx->options.strip_debug = true;
            ctx->options.discard_all = true;
            continue;
        }
        if (!strcmp(a, "-n") || !strcmp(a, "--nmagic")) {
            ctx->options.nmagic = true;
            continue;
        }
        if (!strcmp(a, "--no-apply-dynamic-relocs")) {
            ctx->options.no_apply_dynamic_relocations = true;
            continue;
        }
        if (!strcmp(a, "--apply-dynamic-relocs")) {
            ctx->options.no_apply_dynamic_relocations = false;
            continue;
        }
        if (!strcmp(a, "--no-relax")) {
            ctx->options.relax = false;
            continue;
        }
        if (!strcmp(a, "--gc-sections")) {
            ctx->options.garbage_collect_sections = true;
            continue;
        }
        if (!strcmp(a, "--no-gc-sections")) {
            ctx->options.garbage_collect_sections = false;
            continue;
        }
        if (!strcmp(a, "--print-gc-sections")) {
            ctx->options.print_garbage_collected_sections = true;
            continue;
        }
        if (!strcmp(a, "--no-print-gc-sections")) {
            ctx->options.print_garbage_collected_sections = false;
            continue;
        }
        if (!strcmp(a, "--vroom-stubs")) {
            ctx->options.stubs = true;
            continue;
        }
        if (!strcmp(a, "--emit-relocs") || !strcmp(a, "-q")) {
            ctx->options.emit_relocations = true;
            continue;
        }
        if ((v = common::cmdlib_value("-m", argc, argv, &i)) ||
            (!strncmp(a, "-m", 2) && a[2] && (v = a + 2))) {
            /* lld's AArch64 little-endian emulations */
            if (strcmp(v, "aarch64elf") && strcmp(v, "aarch64linux") &&
                strcmp(v, "aarch64_elf64_le_vec") && strcmp(v, "elf_x86_64"))
                ld::error_report(ctx, "unknown emulation: %s", v);
            ctx->options.machine = strcmp(v, "elf_x86_64") ? 183 : 62;
            continue;
        }
        if (!strcmp(a, "--version") || !strcmp(a, "-v") || !strcmp(a, "-V")) {
            /* scripts/ld-version.sh takes the word after "LLD" */
            fputs(ld::version_text, ctx->out);
            if (argc == 2) {
                ctx->finished = true; /* (--version alone: nothing to link) */
                return true;
            }
            continue;
        }
        if (!strcmp(a, "--help")) {
            fputs(ld::help_text, ctx->out);
            ctx->finished = true;
            return true;
        }
        if (!strcmp(a, "-static") || !strcmp(a, "-Bstatic") ||
            !strcmp(a, "--Bstatic") || !strcmp(a, "-dn") ||
            !strcmp(a, "-non_shared")) {
            ctx->options.static_libraries_only = true;
            continue;
        }
        if (!strcmp(a, "-Bdynamic") || !strcmp(a, "--Bdynamic") ||
            !strcmp(a, "-dy") || !strcmp(a, "-call_shared")) {
            ctx->options.static_libraries_only = false;
            continue;
        }
        if (!strcmp(a, "-no-pie") || !strcmp(a, "--no-pie")) {
            ctx->options.pie = false;
            continue;
        }
        if (!strcmp(a, "-pie") || !strcmp(a, "--pie")) {
            ctx->options.pie = true;
            continue;
        }
        if ((v = common::cmdlib_value("--dynamic-linker", argc, argv, &i)) ||
            (v = common::cmdlib_value("-dynamic-linker", argc, argv, &i)) ||
            (v = common::cmdlib_value("-I", argc, argv, &i))) {
            ctx->options.dynlinker = v;
            continue;
        }
        if (!strcmp(a, "--no-dynamic-linker")) {
            ctx->options.no_dynlinker = true;
            continue;
        }
        /* ld.lld's -O<level> (rustc links its build scripts with -Wl,-O1):
           -O1, lld's default, merges identical mergeable strings, which
           vlink always does; -O2's tail merging of them is not done */
        if (!strcmp(a, "-O0") || !strcmp(a, "-O1") || !strcmp(a, "-O2") ||
            !strcmp(a, "-O3"))
            continue;
        if (!strcmp(a, "--as-needed") || !strcmp(a, "-as-needed")) {
            ctx->options.as_needed = true;
            continue;
        }
        if (!strcmp(a, "--no-as-needed") || !strcmp(a, "-no-as-needed")) {
            ctx->options.as_needed = false;
            continue;
        }
        if (!strcmp(a, "-E") || !strcmp(a, "--export-dynamic") ||
            !strcmp(a, "-export-dynamic")) {
            ctx->options.export_dynamic = true;
            continue;
        }
        if (!strcmp(a, "--no-export-dynamic")) {
            ctx->options.export_dynamic = false;
            continue;
        }
        if (!strcmp(a, "--fatal-warnings")) {
            ctx->options.fatal_warnings = true;
            continue;
        }
        if (!strcmp(a, "--no-fatal-warnings")) {
            ctx->options.fatal_warnings = false;
            continue;
        }
        if (!strcmp(a, "--disable-new-dtags")) {
            ctx->options.old_dtags = true;
            continue;
        }
        if (!strcmp(a, "--enable-new-dtags")) {
            ctx->options.old_dtags = false;
            continue;
        }
        /* Identical code folding only makes the output smaller, and vld has
         * none: the unfolded link is a correct one.  The other three ask for
         * what vld does anyway. */
        if (!strcmp(a, "--icf=all") || !strcmp(a, "--icf=safe") ||
            !strcmp(a, "--icf=none") || !strcmp(a, "--color-diagnostics") ||
            !strcmp(a, "--undefined-version") ||
            !strcmp(a, "--no-call-graph-profile-sort"))
            continue;
        if ((v = common::cmdlib_value("--hash-style", argc, argv, &i))) {
            if (strcmp(v, "gnu") && strcmp(v, "sysv") && strcmp(v, "both"))
                ld::error_report(ctx, "unknown --hash-style: %s", v);
            continue;
        }

        if ((v = common::cmdlib_value("--library-path", argc, argv, &i)) ||
            (v = common::cmdlib_value("-L", argc, argv, &i)) ||
            (!strncmp(a, "-L", 2) && a[2] && (v = a + 2))) {
            path_append(ctx->options.library_directories, v);
            continue;
        }
        if ((v = common::cmdlib_value("--library", argc, argv, &i)) ||
            (v = common::cmdlib_value("-l", argc, argv, &i)) ||
            (!strncmp(a, "-l", 2) && a[2] && (v = a + 2))) {
            ld::library_add(ctx, v, whole);
            continue;
        }
        if ((v = common::cmdlib_value("--format", argc, argv, &i)) ||
            (v = common::cmdlib_value("-b", argc, argv, &i))) {
            ctx->options.inputs_are_data = !strcmp(v, "binary");
            if (!ctx->options.inputs_are_data && strcmp(v, "elf") &&
                strcmp(v, "default"))
                ld::error_report(ctx,
                                 "unknown --format value: %s (supported "
                                 "formats: elf, default, binary)",
                                 v);
            continue;
        }
        if ((v = common::cmdlib_value("--wrap", argc, argv, &i))) {
            path_append(ctx->options.wrapped, v);
            continue;
        }
        if ((v = common::cmdlib_value("--dynamic-list", argc, argv, &i))) {
            path_append(ctx->options.dynamic_lists, v);
            continue;
        }
        if ((v = common::cmdlib_value("--exclude-libs", argc, argv, &i)) ||
            (v = common::cmdlib_value("-exclude-libs", argc, argv, &i))) {
            path_append(ctx->options.excluded_archives, v);
            continue;
        }
        if ((v = common::cmdlib_value("--export-dynamic-symbol", argc, argv,
                                      &i))) {
            path_append(ctx->options.dynamic_symbols, v);
            continue;
        }
        if ((v = common::cmdlib_value("--export-dynamic-symbol-list", argc,
                                      argv, &i))) {
            path_append(ctx->options.dynamic_lists, v);
            continue;
        }
        if ((v = common::cmdlib_value("--sysroot", argc, argv, &i))) {
            ctx->options.sysroot = v;
            continue;
        }
        if ((v = common::cmdlib_value("--version-script", argc, argv, &i))) {
            path_append(ctx->options.version_scripts, v);
            continue;
        }
        if ((v = common::cmdlib_value("--script", argc, argv, &i)) ||
            (v = common::cmdlib_value("-T", argc, argv, &i))) {
            ctx->options.script = v;
            continue;
        }
        if (!strncmp(a, "-T", 2) && a[2]) {
            ctx->options.script = a + 2;
            continue;
        }
        if ((v = common::cmdlib_value("--entry", argc, argv, &i)) ||
            (v = common::cmdlib_value("-e", argc, argv, &i))) {
            ctx->options.entry = v;
            continue;
        }
        if (!strncmp(a, "-e", 2) && a[2]) {
            ctx->options.entry = a + 2;
            continue;
        }
        /* (where a shared input's own dependencies would be searched for:
           they are not read, as in lld, which ignores the option) */
        if (common::cmdlib_value("-rpath-link", argc, argv, &i) ||
            common::cmdlib_value("--rpath-link", argc, argv, &i))
            continue;
        if ((v = common::cmdlib_value("-rpath", argc, argv, &i)) ||
            (v = common::cmdlib_value("--rpath", argc, argv, &i))) {
            ld::run_path_add(ctx, v);
            continue;
        }
        if ((v = common::cmdlib_value("-soname", argc, argv, &i)) ||
            (v = common::cmdlib_value("--soname", argc, argv, &i)) ||
            (v = common::cmdlib_value("-h", argc, argv, &i))) {
            ctx->options.soname = v;
            continue;
        }
        if (!strncmp(a, "--build-id=", 11) && (v = a + 11)) {
            if (strcmp(v, "none")) {
                ctx->options.build_id = v;
            } else {
                ctx->options.build_id = nullptr;
            }
            continue;
        }
        if (!strcmp(a, "--build-id")) {
            ctx->options.build_id = "fast";
            continue;
        }
        if ((v = common::cmdlib_value("--orphan-handling", argc, argv, &i))) {
            if (!strcmp(v, "place"))
                ctx->options.orphan_handling = 0;
            else if (!strcmp(v, "warn"))
                ctx->options.orphan_handling = 1;
            else if (!strcmp(v, "error"))
                ctx->options.orphan_handling = 2;
            else
                ld::error_report(ctx, "unknown --orphan-handling mode: %s", v);
            continue;
        }
        if ((v = common::cmdlib_value("--error-limit", argc, argv, &i))) {
            ctx->diagnostics.error_limit = atoi(v);
            continue;
        }
        if ((v = common::cmdlib_value("--threads", argc, argv, &i))) {
            if (atoi(v) > 0) {
                ld::thread_count = atoi(v);
            } else {
                ld::thread_count = 1;
            }
            continue;
        }
        if ((v = common::cmdlib_value("-Map", argc, argv, &i)) ||
            (v = common::cmdlib_value("--Map", argc, argv, &i))) {
            ctx->options.map = v;
            continue;
        }
        if ((v = common::cmdlib_value("--vroom-comment", argc, argv, &i))) {
            ctx->options.comment = v;
            continue;
        }
        if ((v = common::cmdlib_value("-z", argc, argv, &i)) ||
            (!strncmp(a, "-z", 2) && a[2] && (v = a + 2))) {
            if (!strcmp(v, "defs"))
                ctx->options.no_undefined = true;
            else if (!strcmp(v, "notext"))
                ctx->options.notext = true;
            else if (!strcmp(v, "norelro"))
                ctx->options.no_relro = true;
            else if (!strcmp(v, "relro"))
                ctx->options.no_relro = false;
            else if (!strcmp(v, "now"))
                ctx->options.znow = true;
            else if (!strcmp(v, "nodelete"))
                ctx->options.znodelete = true;
            else if (!strcmp(v, "lazy"))
                ctx->options.znow = false;
            else if (!strcmp(v, "max-page-size") ||
                     !strncmp(v, "max-page-size=", 14))
                ctx->options.max_page_size = strtoull(v + 14, nullptr, 0);
            else if (strcmp(v, "norelro") && strcmp(v, "noexecstack") &&
                     strcmp(v, "relro") && strcmp(v, "text") &&
                     strcmp(v, "now") && strcmp(v, "lazy") &&
                     strcmp(v, "nodefaultlib"))
                ld::warning_report(ctx, "ignoring -z %s", v);
            continue;
        }
        /* (a long option is one after a single dash too, as lld's: but for
           -oFILE) */
        if (a[1] != '-' && a[1] != 'o' && a[2]) {
            const size_t length = strlen(a) + 1;
            auto *twice = static_cast<char *>(ld::region_alloc(length + 1));

            twice[0] = '-';
            memcpy(twice + 1, a, length);
            argv[i--] = twice;
            single = a;
            continue;
        }
        if (single && !strcmp(a + 1, single))
            a = single;
        ld::usage_error_report(ctx, a);
    }
    ld::options_finish(ctx);
    return true;
}

} // namespace ld

} // extern "C++"
