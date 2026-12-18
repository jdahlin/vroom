/*
 * The diag suite: src/test/diag, vcc's diagnostics on small broken inputs.  A case's NAME.c.stderr
 * is the text vcc writes (the snapshot is how its locations, levels and -W flags are held: it
 * is clang's order unless the case's comment says why not).  Comments steer a case:
 *   diag-flags: F...       more flags
 *   diag-vxx-flags: F...   the same (the clang runs this replaced took only diag-flags)
 *   diag-mode: -c          compile instead of -fsyntax-only (errors from code generation)
 *   diag-formats           also NAME.json, .sarif and .narrated: the renderers' text
 *   diag-xfail: ITEM       a known failure (TODO.md): a pass is an error
 *   diag-fix               --fix on a copy, repeated, gives NAME.fixed and settles
 * Every diagnostic of a C case also carries an id (-fdiagnostics-show-id), and the exit status
 * is non-zero exactly when an error is reported.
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

void words_push(Array<char *> *flags, const char *text)
{
    char *copy = text_dup(text);
    char *rest = copy;
    for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
        if (*w)
            flags->add() = text_dup(w);
    free(copy);
}

void collect_diag(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/diag", h.source_root);
    char **c_names = nullptr;
    char **cpp_names = nullptr;
    int nc = directory_names(dir, ".c", &c_names);
    int ncpp = directory_names(dir, ".cpp", &cpp_names);
    for (int i = 0; i < nc + ncpp; i++) {
        const char *file = c_names[0];
        if (i < nc)
            file = c_names[i];
        else
            file = cpp_names[i - nc];
        bool cplusplus = i >= nc;
        char *path = text_format("%s/%s", dir, file);
        size_t length = 0;
        char *source = file_text(path, &length);
        Array<char *> flags;
        flags.add() = text_dup("v++");
        flags.add() = text_dup("--target=aarch64-linux-gnu");
        char *mode = directive_text(source, "diag-mode");
        if (mode && strstr(mode, "-c")) {
            flags.add() = text_dup("-c");
            flags.add() = text_dup("-o");
            flags.add() = text_dup(port::NULL_DEVICE);
        } else
            flags.add() = text_dup("-fsyntax-only");
        flags.add() = text_dup("-fno-color-diagnostics");
        if (char *extra = directive_text(source, "diag-flags"))
            words_push(&flags, extra);
        if (char *extra = directive_text(source, "diag-vxx-flags"))
            words_push(&flags, extra);
        flags.add() = text_dup(file);
        Case &c = case_add(out, "diag", file, path, o);
        for (char *p = c.id; *p; p++)
            if (*p == '.')
                *p = '_';
        unsigned checks = check_exit_matches_errors;
        if (!cplusplus) /* (the C++ front end's diagnostics have no ids, JSON, SARIF or fix-its) */
            checks |= check_every_diagnostic_has_id;
        char *stderr_path = text_format("%s.stderr", path);
        probe_add(&c, flags.v, flags.n, stderr_path).checks = checks;
        if (!cplusplus && strstr(source, "diag-formats")) {
            const std::array<const char *, 3> names = {
                "-fdiagnostics-format=json", "-fdiagnostics-format=sarif",
                "-fdiagnostics-style=narrated"};
            const std::array<const char *, 3> suffixes = {"json", "sarif",
                                                          "narrated"};
            for (size_t k = 0; k < names.size(); k++) {
                Array<char *> more;
                more.add() = flags.v[0];
                more.add() = text_dup(names[k]);
                for (int a = 1; a < flags.n; a++)
                    more.add() = flags.v[a];
                char *expect = text_format("%s.%s", path, suffixes[k]);
                probe_add(&c, more.v, more.n, expect);
            }
        }
        if (!cplusplus && strstr(source, "diag-fix")) {
            char *fixed = text_format("%s.fixed", path);
            probe_add(&c, flags.v, flags.n, fixed).checks = check_fix_converges;
        }
        c.xfail = directive_text(source, "diag-xfail");
        free(source);
    }
    free(dir);
}

Suite diag_suite = {
    .name = "diag",
    .covers = "src/diag src/test/diag",
    .about =
        "vcc's diagnostics (src/test/diag): snapshots, ids, renderers, --fix",
    .collect = collect_diag,
    .snapshot = true};
SuiteRegistration diag_registration(&diag_suite);

} // namespace

} // namespace vtest_suite
