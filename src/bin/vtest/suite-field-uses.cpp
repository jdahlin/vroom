/*
 * The field-uses suite: src/test/field-uses, VCC_FIELD_USES (frontend/c/field-uses.cpp,
 * doc/quality/DESIGN-field-uses.md): the uses of selected struct fields v++ reports.  A case's
 * first comments name the fields (`select: OWNER.FIELD [NEW]`, a line each; `flags: F...` adds
 * flags); standard output, `exit N` and the diagnostics must be NAME.expect.  The refusals (not
 * -fsyntax-only, one of the three variables missing) and the mode off are cases of their own.
 */
#include "collect.h"
#include "port/fd.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

constexpr std::array<const char *, 3> variables = {"VCC_EAGER=1", "VCC_NODC=1",
                                                   "VXX_NOHC=1"};

void environment_add(Probe &p, const char *left_out)
{
    size_t length = strlen(left_out);
    for (const char *v : variables)
        if (!length || strncmp(v, left_out, length))
            p.environment.add() = text_dup(v);
}

void collect_field_uses(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/field-uses", h.source_root);
    /* the front end reads these three once, from this process's environment, and the job checks the
       environment it is given: a probe without one gets the refusal, the process behaves as for all */
    for (const char *v : variables) {
        char *copy = text_dup(v);
        char *value = strchr(copy, '=');
        *value = 0;
        setenv(copy, value + 1, 1);
    }
    char **names = nullptr;
    int n = directory_names(dir, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        Case &c = case_add(out, "field-uses", names[i], path, o, true);
        for (char *p = c.id; *p; p++)
            if (*p == '.')
                *p = '_';
        Array<char *> flags;
        flags.add() = text_dup("v++");
        flags.add() = text_dup("--target=aarch64-linux-gnu");
        flags.add() = text_dup("-fsyntax-only");
        flags.add() = text_dup("-fno-color-diagnostics");
        flags.add() = text_dup("-w");
        if (char *extra = directive_text(source, "flags")) {
            char *rest = extra;
            for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
                if (*w)
                    flags.add() = text_dup(w);
        }
        flags.add() = text_dup(names[i]);
        /* the selection: every `select:` comment, a line each */
        char *selection = text_dup("");
        for (const char *at = source; (at = strstr(at, "select:"));) {
            const char *end = strstr(at, "*/");
            if (!end)
                break;
            const char *start = at + 7;
            while (*start == ' ')
                start++;
            const char *stop = end;
            while (stop > start && stop[-1] == ' ')
                stop--;
            selection = text_format("%s%.*s\n", selection,
                                    static_cast<int>(stop - start), start);
            at = end;
        }
        char *expect = text_format("%.*s.expect",
                                   static_cast<int>(strlen(path) - 2), path);
        Probe &p = probe_add(&c, flags.v, flags.n, expect);
        p.format = ProbeFormat::Report;
        p.selection_text = selection;
        environment_add(p, "");
        free(source);
    }
    /* the refusals: a selection with -S, then with each variable missing; and the mode off prints nothing */
    const char *basic = "basic.c";
    {
        Case &c = case_add(out, "field-uses", "refuse-S",
                           text_format("%s/%s", dir, basic), o, true);
        c.id = text_dup("field-uses__refuse-S");
        const std::array<const char *, 6> argv = {
            "v++", "--target=aarch64-linux-gnu", "-S", "-o", port::NULL_DEVICE,
            basic};
        Probe &p =
            probe_add(&c, argv.data(), static_cast<int>(argv.size()), nullptr);
        p.selection_text = text_dup("A.n\n");
        environment_add(p, "");
        p.checks = check_refused | check_no_output;
        p.error_contains = text_dup("VCC_FIELD_USES needs -fsyntax-only");
    }
    for (const char *missing : variables) {
        char *name = text_format("refuse-without-%s", missing);
        *strchr(name, '=') = 0;
        Case &c = case_add(out, "field-uses", name,
                           text_format("%s/%s", dir, basic), o, true);
        const std::array<const char *, 6> argv = {"v++",
                                                  "--target=aarch64-linux-gnu",
                                                  "-fsyntax-only",
                                                  "-fno-color-diagnostics",
                                                  "-w",
                                                  basic};
        Probe &p =
            probe_add(&c, argv.data(), static_cast<int>(argv.size()), nullptr);
        p.selection_text = text_dup("A.n\n");
        char *left_out = text_dup(missing);
        *strchr(left_out, '=') = 0;
        environment_add(p, left_out);
        p.checks = check_refused | check_no_output;
        p.error_contains = text_dup("needs VCC_EAGER=1 VCC_NODC=1 VXX_NOHC=1");
    }
    {
        Case &c = case_add(out, "field-uses", "mode-off",
                           text_format("%s/%s", dir, basic), o, true);
        const std::array<const char *, 6> argv = {"v++",
                                                  "--target=aarch64-linux-gnu",
                                                  "-fsyntax-only",
                                                  "-fno-color-diagnostics",
                                                  "-w",
                                                  basic};
        Probe &p =
            probe_add(&c, argv.data(), static_cast<int>(argv.size()), nullptr);
        environment_add(p, "");
        p.checks = check_silent;
    }
    free(dir);
}

Suite field_uses_suite = {
    .name = "field-uses",
    .about =
        "VCC_FIELD_USES: uses of selected struct fields (src/test/field-uses)",
    .collect = collect_field_uses,
    .snapshot = true};
SuiteRegistration field_uses_registration(&field_uses_suite);

} // namespace

} // namespace vtest_suite
