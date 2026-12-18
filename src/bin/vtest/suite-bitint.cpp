/*
 * The bitint suite: wide _BitInt arithmetic, conversions to and from floating point, static values
 * and the calling convention, built by vcc for this host and run (doc/PLAN-tests.md T7).
 *   ops/W, float/W-FP, constants   src/test/bitint/generated: callers whose expected values were written
 *                                  once by an independent integer oracle, linked with operations.c,
 *                                  float-runtime.c or values.c, counts.c
 *   abi/W-sS-aA                    src/test/bitint-abi: caller and callee both by vcc (the other
 *                                  compiler's side is no longer built at test time)
 *   extint/W                      src/test/extint: the legacy spelling, called across two files
 *   c90/MODE                       src/test/c90/modes.c in each language mode
 * A case exits 0 and prints nothing.
 */
#include "collect.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* one more source of a case: the native flags, FLAGS, the vflags, the file */
void source_add(const Host &h, const Options &o, Case *c,
                const Array<char *> &flags_in, const char *path)
{
    Array<char *> flags;
    c_native_flags(h, o, &flags, false);
    for (int i = 0; i < flags_in.n; i++)
        flags.add() = flags_in.v[i];
    for (int k = 0; k < o.vflags.n; k++)
        flags.add() = text_dup(o.vflags.v[k]);
    flags.add() = text_dup(path);
    compile_add(c, flags.v, flags.n);
}

void collect_bitint(const Host &h, const Options &o, Collected *out)
{
    char *generated =
        text_format("%s/src/test/bitint/generated", h.source_root);
    char *fixtures = text_format("%s/src/test/bitint", h.source_root);
    char *counts = text_format("%s/counts.c", fixtures);
    char **names = nullptr;
    int n = directory_names(generated, ".c", &names);
    for (int i = 0; i < n; i++) {
        const char *file = names[i];
        char *stem = text_dup(file);
        stem[strlen(stem) - 2] = 0;
        char *path = text_format("%s/%s", generated, file);
        Array<char *> flags;
        flags.add() = text_dup("-std=c23");
        if (!strncmp(stem, "ops-", 4)) {
            char *name = text_format("ops/%s", stem + 4);
            Case &c =
                native_case_add(h, o, out, "bitint", name, path, flags, false);
            Array<char *> more = flags;
            more.add() = text_format("-DWIDTH=%s", stem + 4);
            char *operations = text_format("%s/operations.c", fixtures);
            source_add(h, o, &c, more, operations);
            source_add(h, o, &c, flags, counts);
        } else if (!strncmp(stem, "float-", 6)) {
            char *width = text_dup(stem + 6);
            char *dash = strchr(width, '-');
            *dash = 0;
            char *format = text_dup(dash + 1);
            if (!strcmp(format, "long_double"))
                format[4] = ' ';
            char *name =
                text_format("float/%s-%s", width, stem + 6 + strlen(width) + 1);
            const bool x86 = !strcmp(h.cpu, "x86_64");
            if (!x86 && !strcmp(format, "__float128")) {
                case_drop(out, name, "__float128 is an x86-64 type");
                continue;
            }
            Case &c =
                native_case_add(h, o, out, "bitint", name, path, flags, false);
            if (!x86 && !strcmp(format, "long double"))
                c.xfail = text_dup("TODO.md arm64 under vtest: _BitInt <-> "
                                   "binary128 long double conversions");
            Array<char *> more = flags;
            more.add() = text_format("-DWIDTH=%s", width);
            more.add() = text_format("-DFP=%s", format);
            char *runtime = text_format("%s/float-runtime.c", fixtures);
            source_add(h, o, &c, more, runtime);
        } else if (!strcmp(stem, "constants-caller")) {
            Case &c = native_case_add(h, o, out, "bitint", "constants", path,
                                      flags, false);
            char *values = text_format("%s/constants-values.c", generated);
            Array<char *> more = flags;
            more.add() = text_dup("-w");
            source_add(h, o, &c, more, values);
        }
        free(path);
        free(stem);
    }
    /* _ExtInt, the legacy spelling: identity with _BitInt and a call across two files */
    char *extint = text_format("%s/src/test/extint", h.source_root);
    char *extint_caller = text_format("%s/caller.c", extint);
    char *extint_callee = text_format("%s/callee.c", extint);
    for (int width : {6, 14, 29, 58, 120, 310}) {
        char *name = text_format("extint/%d", width);
        Array<char *> flags;
        flags.add() = text_dup("-std=gnu17");
        flags.add() = text_dup("-Wno-deprecated-type");
        flags.add() = text_format("-DWIDTH=%d", width);
        Case &c = native_case_add(h, o, out, "bitint", name, extint_caller,
                                  flags, false);
        source_add(h, o, &c, flags, extint_callee);
    }
    /* C90/C94/C99 statement scopes and digraphs, one case per language mode */
    struct Mode {
        const char *standard, *name;
        int digraphs, c99;
    };
    static constexpr std::array<Mode, 7> modes = {
        {{.standard = "c89", .name = "c89", .digraphs = 0, .c99 = 0},
         {.standard = "c90", .name = "c90", .digraphs = 0, .c99 = 0},
         {.standard = "iso9899:1990",
          .name = "iso9899_1990",
          .digraphs = 0,
          .c99 = 0},
         {.standard = "iso9899:199409",
          .name = "iso9899_199409",
          .digraphs = 1,
          .c99 = 0},
         {.standard = "gnu89", .name = "gnu89", .digraphs = 1, .c99 = 0},
         {.standard = "gnu90", .name = "gnu90", .digraphs = 1, .c99 = 0},
         {.standard = "c99", .name = "c99", .digraphs = 1, .c99 = 1}}};
    char *c90 = text_format("%s/src/test/c90/modes.c", h.source_root);
    for (const Mode &m : modes) {
        char *name = text_format("c90/%s", m.name);
        Array<char *> flags;
        flags.add() = text_format("-std=%s", m.standard);
        flags.add() = text_dup("-pedantic-errors");
        flags.add() = text_format("-DDIGRAPHS=%d", m.digraphs);
        flags.add() = text_format("-DC99=%d", m.c99);
        native_case_add(h, o, out, "bitint", name, c90, flags, false);
    }
    /* the calling convention: widths with partial storage words, limb boundaries, Kefir500's shape */
    char *abi = text_format("%s/src/test/bitint-abi", h.source_root);
    char *caller = text_format("%s/caller.c", abi);
    char *callee = text_format("%s/callee.c", abi);
    static constexpr std::array<int, 11> widths = {129, 130, 191, 192, 193, 255,
                                                   256, 257, 500, 512, 513};
    static constexpr std::array<int, 2> signs = {0, 1};
    for (int width : widths)
        for (int sign : signs)
            for (int align : {8, 32}) {
                if (align == 32 && width != 500)
                    continue;
                const char *signedness = "unsigned";
                if (sign)
                    signedness = "signed";
                char *name =
                    text_format("abi/%d-%s-align%d", width, signedness, align);
                Array<char *> flags;
                flags.add() = text_dup("-std=c23");
                flags.add() = text_format("-DWIDTH=%d", width);
                flags.add() = text_format("-DSIGNED=%d", sign);
                flags.add() = text_format("-DTYPE_ALIGN=%d", align);
                flags.add() = text_dup("-I");
                flags.add() = text_dup(abi);
                Case &c = native_case_add(h, o, out, "bitint", name, caller,
                                          flags, false);
                source_add(h, o, &c, flags, callee);
                if (align == 32 && !strcmp(h.cpu, "x86_64"))
                    c.xfail = text_dup("TODO.md: _BitInt remaining operations: "
                                       "a 32-aligned _BitInt(500) argument on "
                                       "the stack is not 32-aligned");
            }
}

Suite bitint_suite = {
    .name = "bitint",
    .covers = "src/frontend/c src/test/bitint src/test/bitint-abi "
              "src/test/bitint/generated src/test/c90 src/test/extint",
    .about = "wide _BitInt operations, float conversions, "
             "static values and calling convention",
    .collect = collect_bitint,
    .native_c = true};
SuiteRegistration bitint_registration(&bitint_suite);

} // namespace

} // namespace vtest_suite
