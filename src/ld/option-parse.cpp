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
#define LD_ARGUMENT_IS(name) (!strcmp(a, name))
#define LD_ARGUMENT_VALUE(name) common::cmdlib_value(name, argc, argv, &i)
        const char *v = nullptr;
        if (a[0] != '-' || !a[1]) {
            ld::input_add(ctx, a, whole);
            continue;
        }
        if (LD_ARGUMENT_IS("-o") && i + 1 < argc) {
            ctx->options.output_path = argv[++i];
            continue;
        }
        if (!strncmp(a, "-o", 2) && a[2]) {
            ctx->options.output_path = a + 2;
            continue;
        }
        if (LD_ARGUMENT_IS("-r") || LD_ARGUMENT_IS("--relocatable") ||
            LD_ARGUMENT_IS("-i")) {
            ctx->options.relocatable = true;
            continue;
        }
        if (LD_ARGUMENT_IS("-shared") || LD_ARGUMENT_IS("--shared") ||
            LD_ARGUMENT_IS("-Bshareable")) {
            ctx->options.shared = true;
            continue;
        }
        if (LD_ARGUMENT_IS("-Bsymbolic") || LD_ARGUMENT_IS("--Bsymbolic")) {
            ctx->options.bsymbolic = true;
            ctx->options.bsymbolic_functions = false;
            continue;
        }
        if (LD_ARGUMENT_IS("-Bsymbolic-functions") ||
            LD_ARGUMENT_IS("--Bsymbolic-functions")) {
            ctx->options.bsymbolic = false;
            ctx->options.bsymbolic_functions = true;
            continue;
        }
        if (LD_ARGUMENT_IS("-Bno-symbolic") ||
            LD_ARGUMENT_IS("--Bno-symbolic")) {
            ctx->options.bsymbolic = false;
            ctx->options.bsymbolic_functions = false;
            continue;
        }
        if (LD_ARGUMENT_IS("--noinhibit-exec") ||
            LD_ARGUMENT_IS("-noinhibit-exec")) {
            ctx->options.noinhibit_exec = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--whole-archive") ||
            LD_ARGUMENT_IS("-whole-archive")) {
            whole = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-whole-archive") ||
            LD_ARGUMENT_IS("-no-whole-archive")) {
            whole = false;
            continue;
        }
        if (LD_ARGUMENT_IS("--start-group") || LD_ARGUMENT_IS("--end-group") ||
            LD_ARGUMENT_IS("-(") || LD_ARGUMENT_IS("-)"))
            continue;
        if (LD_ARGUMENT_IS("--pic-veneer")) {
            ctx->options.pic_veneers = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--eh-frame-hdr")) {
            ctx->options.eh_frame_header = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-eh-frame-hdr")) {
            ctx->options.eh_frame_header = false;
            continue;
        }
        /* (--allow-shlib-undefined: a shared input's own undefined symbols
           are not checked) */
        if (LD_ARGUMENT_IS("-EL") || LD_ARGUMENT_IS("--no-undefined-version") ||
            LD_ARGUMENT_IS("--allow-shlib-undefined"))
            continue;
        if (LD_ARGUMENT_IS("--no-undefined") || LD_ARGUMENT_IS("-zdefs")) {
            ctx->options.no_undefined = true;
            continue;
        }
        if (LD_ARGUMENT_IS("-X") || LD_ARGUMENT_IS("--discard-locals")) {
            ctx->options.discard_locals = true;
            continue;
        }
        if (LD_ARGUMENT_IS("-x") || LD_ARGUMENT_IS("--discard-all")) {
            ctx->options.discard_all = true;
            continue;
        }
        if (LD_ARGUMENT_IS("-S") || LD_ARGUMENT_IS("--strip-debug")) {
            ctx->options.strip_debug = true;
            continue;
        }
        /* (the debug sections and the local symbols go; the globals' .symtab stays,
           which lld drops too: TODO.md T-vlink-strip-all) */
        if (LD_ARGUMENT_IS("-s") || LD_ARGUMENT_IS("--strip-all")) {
            ctx->options.strip_debug = true;
            ctx->options.discard_all = true;
            continue;
        }
        if (LD_ARGUMENT_IS("-n") || LD_ARGUMENT_IS("--nmagic")) {
            ctx->options.nmagic = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-apply-dynamic-relocs")) {
            ctx->options.no_apply_dynamic_relocations = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--apply-dynamic-relocs")) {
            ctx->options.no_apply_dynamic_relocations = false;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-relax")) {
            ctx->options.relax = false;
            continue;
        }
        if (LD_ARGUMENT_IS("--gc-sections")) {
            ctx->options.garbage_collect_sections = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-gc-sections")) {
            ctx->options.garbage_collect_sections = false;
            continue;
        }
        if (LD_ARGUMENT_IS("--print-gc-sections")) {
            ctx->options.print_garbage_collected_sections = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-print-gc-sections")) {
            ctx->options.print_garbage_collected_sections = false;
            continue;
        }
        if (LD_ARGUMENT_IS("--vroom-stubs")) {
            ctx->options.stubs = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--emit-relocs") || LD_ARGUMENT_IS("-q")) {
            ctx->options.emit_relocations = true;
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("-m")) ||
            (!strncmp(a, "-m", 2) && a[2] && (v = a + 2))) {
            /* lld's AArch64 little-endian emulations */
            if (strcmp(v, "aarch64elf") && strcmp(v, "aarch64linux") &&
                strcmp(v, "aarch64_elf64_le_vec") && strcmp(v, "elf_x86_64"))
                ld::error_report(ctx, "unknown emulation: %s", v);
            ctx->options.machine = strcmp(v, "elf_x86_64") ? 183 : 62;
            continue;
        }
        if (LD_ARGUMENT_IS("--version") || LD_ARGUMENT_IS("-v") ||
            LD_ARGUMENT_IS("-V")) {
            /* scripts/ld-version.sh takes the word after "LLD" */
            fputs(ld::version_text, ctx->out);
            if (argc == 2) {
                ctx->finished = true; /* (--version alone: nothing to link) */
                return true;
            }
            continue;
        }
        if (LD_ARGUMENT_IS("--help")) {
            fputs(ld::help_text, ctx->out);
            ctx->finished = true;
            return true;
        }
        if (LD_ARGUMENT_IS("-static") || LD_ARGUMENT_IS("-Bstatic") ||
            LD_ARGUMENT_IS("--Bstatic") || LD_ARGUMENT_IS("-dn") ||
            LD_ARGUMENT_IS("-non_shared")) {
            ctx->options.static_libraries_only = true;
            continue;
        }
        if (LD_ARGUMENT_IS("-Bdynamic") || LD_ARGUMENT_IS("--Bdynamic") ||
            LD_ARGUMENT_IS("-dy") || LD_ARGUMENT_IS("-call_shared")) {
            ctx->options.static_libraries_only = false;
            continue;
        }
        if (LD_ARGUMENT_IS("-no-pie") || LD_ARGUMENT_IS("--no-pie")) {
            ctx->options.pie = false;
            continue;
        }
        if (LD_ARGUMENT_IS("-pie") || LD_ARGUMENT_IS("--pie")) {
            ctx->options.pie = true;
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--dynamic-linker")) ||
            (v = LD_ARGUMENT_VALUE("-dynamic-linker")) ||
            (v = LD_ARGUMENT_VALUE("-I"))) {
            ctx->options.dynlinker = v;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-dynamic-linker")) {
            ctx->options.no_dynlinker = true;
            continue;
        }
        /* ld.lld's -O<level> (rustc links its build scripts with -Wl,-O1):
           -O1, lld's default, merges identical mergeable strings, which
           vlink always does; -O2's tail merging of them is not done */
        if (LD_ARGUMENT_IS("-O0") || LD_ARGUMENT_IS("-O1") ||
            LD_ARGUMENT_IS("-O2") || LD_ARGUMENT_IS("-O3"))
            continue;
        if (LD_ARGUMENT_IS("--as-needed") || LD_ARGUMENT_IS("-as-needed")) {
            ctx->options.as_needed = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-as-needed") ||
            LD_ARGUMENT_IS("-no-as-needed")) {
            ctx->options.as_needed = false;
            continue;
        }
        if (LD_ARGUMENT_IS("-E") || LD_ARGUMENT_IS("--export-dynamic") ||
            LD_ARGUMENT_IS("-export-dynamic")) {
            ctx->options.export_dynamic = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-export-dynamic")) {
            ctx->options.export_dynamic = false;
            continue;
        }
        if (LD_ARGUMENT_IS("--fatal-warnings")) {
            ctx->options.fatal_warnings = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--no-fatal-warnings")) {
            ctx->options.fatal_warnings = false;
            continue;
        }
        if (LD_ARGUMENT_IS("--disable-new-dtags")) {
            ctx->options.old_dtags = true;
            continue;
        }
        if (LD_ARGUMENT_IS("--enable-new-dtags")) {
            ctx->options.old_dtags = false;
            continue;
        }
        /* Identical code folding only makes the output smaller, and vld has
         * none: the unfolded link is a correct one.  The other three ask for
         * what vld does anyway. */
        if (LD_ARGUMENT_IS("--icf=all") || LD_ARGUMENT_IS("--icf=safe") ||
            LD_ARGUMENT_IS("--icf=none") ||
            LD_ARGUMENT_IS("--color-diagnostics") ||
            LD_ARGUMENT_IS("--undefined-version") ||
            LD_ARGUMENT_IS("--no-call-graph-profile-sort"))
            continue;
        if ((v = LD_ARGUMENT_VALUE("--hash-style"))) {
            if (strcmp(v, "gnu") && strcmp(v, "sysv") && strcmp(v, "both"))
                ld::error_report(ctx, "unknown --hash-style: %s", v);
            continue;
        }

        if ((v = LD_ARGUMENT_VALUE("--library-path")) ||
            (v = LD_ARGUMENT_VALUE("-L")) ||
            (!strncmp(a, "-L", 2) && a[2] && (v = a + 2))) {
            path_append(ctx->options.library_directories, v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--library")) ||
            (v = LD_ARGUMENT_VALUE("-l")) ||
            (!strncmp(a, "-l", 2) && a[2] && (v = a + 2))) {
            ld::library_add(ctx, v, whole);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--format")) ||
            (v = LD_ARGUMENT_VALUE("-b"))) {
            ctx->options.inputs_are_data = !strcmp(v, "binary");
            if (!ctx->options.inputs_are_data && strcmp(v, "elf") &&
                strcmp(v, "default"))
                ld::error_report(ctx,
                                 "unknown --format value: %s (supported "
                                 "formats: elf, default, binary)",
                                 v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--wrap"))) {
            path_append(ctx->options.wrapped, v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--dynamic-list"))) {
            path_append(ctx->options.dynamic_lists, v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--exclude-libs")) ||
            (v = LD_ARGUMENT_VALUE("-exclude-libs"))) {
            path_append(ctx->options.excluded_archives, v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--export-dynamic-symbol"))) {
            path_append(ctx->options.dynamic_symbols, v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--export-dynamic-symbol-list"))) {
            path_append(ctx->options.dynamic_lists, v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--sysroot"))) {
            ctx->options.sysroot = v;
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--version-script"))) {
            path_append(ctx->options.version_scripts, v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--script")) ||
            (v = LD_ARGUMENT_VALUE("-T"))) {
            ctx->options.script = v;
            continue;
        }
        if (!strncmp(a, "-T", 2) && a[2]) {
            ctx->options.script = a + 2;
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--entry")) ||
            (v = LD_ARGUMENT_VALUE("-e"))) {
            ctx->options.entry = v;
            continue;
        }
        if (!strncmp(a, "-e", 2) && a[2]) {
            ctx->options.entry = a + 2;
            continue;
        }
        /* (where a shared input's own dependencies would be searched for:
           they are not read, as in lld, which ignores the option) */
        if (LD_ARGUMENT_VALUE("-rpath-link") ||
            LD_ARGUMENT_VALUE("--rpath-link"))
            continue;
        if ((v = LD_ARGUMENT_VALUE("-rpath")) ||
            (v = LD_ARGUMENT_VALUE("--rpath"))) {
            ld::run_path_add(ctx, v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("-soname")) ||
            (v = LD_ARGUMENT_VALUE("--soname")) ||
            (v = LD_ARGUMENT_VALUE("-h"))) {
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
        if (LD_ARGUMENT_IS("--build-id")) {
            ctx->options.build_id = "fast";
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--orphan-handling"))) {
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
        if ((v = LD_ARGUMENT_VALUE("--error-limit"))) {
            ctx->diagnostics.error_limit = atoi(v);
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--threads"))) {
            if (atoi(v) > 0) {
                ld::thread_count = atoi(v);
            } else {
                ld::thread_count = 1;
            }
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("-Map")) ||
            (v = LD_ARGUMENT_VALUE("--Map"))) {
            ctx->options.map = v;
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("--vroom-comment"))) {
            ctx->options.comment = v;
            continue;
        }
        if ((v = LD_ARGUMENT_VALUE("-z")) ||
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
