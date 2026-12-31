/*
 * The diag suite: src/test/diag, vcc's diagnostics on small broken inputs.  A case's NAME.c.stderr
 * is the text vcc writes (the snapshot is how its locations, levels and -W flags are held: it
 * is clang's order unless the case's comment says why not).  Comments steer a case:
 *   diag-flags: F...       more flags
 *   diag-vxx-flags: F...   the same (the clang runs this replaced took only diag-flags)
 *   diag-mode: -c          compile instead of -fsyntax-only (errors from code generation)
 *   diag-formats           also NAME.json, .sarif and .narrated: the renderers' text
 *   diag-xfail: #ISSUE     a known failure: a pass is an error
 *   diag-fix               --fix on a copy, repeated, gives NAME.fixed and settles
 * Every diagnostic of a C case also carries an id (-fdiagnostics-show-id), and the exit status
 * is non-zero exactly when an error is reported.
 */
#include "collect.h"
#include "collector.h"
#include "directive.h"
#include "port/fd.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

void words_push(common::vector<char *> *flags, const char *text)
{
    char *copy = text_dup(text);
    char *rest = copy;
    for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
        if (*w)
            flags->push_back(text_dup(w));
    free(copy);
}

void collect_diag(const Host &h, const Options &o, Collected *out)
{
    char *dir = text_format("%s/src/test/diag", h.source_root);
    char **c_names = nullptr;
    char **cpp_names = nullptr;
    int nc = directory_names(dir, ".c", &c_names);
    int ncpp = directory_names(dir, ".cpp", &cpp_names);
    Collector collector;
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
        common::vector<char *> flags;
        flags.push_back(text_dup("v++"));
        flags.push_back(text_dup("--target=aarch64-linux-gnu"));
        /* (the snapshots are of every template's definition and of every
           error; a test's own flags follow and may say otherwise) */
        size_t path_length = strlen(path);
        if (path_length > 4 && !strcmp(path + path_length - 4, ".cpp")) {
            flags.push_back(text_dup("-fcheck-uninstantiated-templates"));
            flags.push_back(text_dup("-ferror-limit=0"));
        }
        char *mode = directive_text(source, "diag-mode");
        if (mode && strstr(mode, "-c")) {
            flags.push_back(text_dup("-c"));
            flags.push_back(text_dup("-o"));
            flags.push_back(text_dup(port::NULL_DEVICE));
        } else
            flags.push_back(text_dup("-fsyntax-only"));
        flags.push_back(text_dup("-fno-color-diagnostics"));
        if (char *extra = directive_text(source, "diag-flags"))
            words_push(&flags, extra);
        if (char *extra = directive_text(source, "diag-vxx-flags"))
            words_push(&flags, extra);
        /* the `//%` directives (directive.h): flags, requires, xfail; the tags `formats` and `fix` are diag-formats and diag-fix */
        DirectiveSpec spec;
        char *directive_error = nullptr;
        if (!directives_parse(source, path, &spec, &directive_error)) {
            fprintf(stderr, "vtest: collection error: %s\n", directive_error);
            exit(2);
        }
        if (char *unmet = directive_unmet(spec, h, o)) {
            collector.drop(text_format("%s: %s", file, unmet));
            free(source);
            continue;
        }
        bool want_formats = strstr(source, "diag-formats") != nullptr;
        bool want_fix = strstr(source, "diag-fix") != nullptr;
        for (char *tag : spec.tags) {
            want_formats |= !strcmp(tag, "formats");
            want_fix |= !strcmp(tag, "fix");
        }
        directive_row_flags(spec, 0, &flags);
        flags.push_back(text_dup(file));
        Test &test = collector.test(file).source(path);
        for (char *tag : spec.tags)
            test.tag(tag);
        unsigned checks = check_exit_matches_errors;
        if (!cplusplus) /* (the C++ front end's diagnostics have no ids, JSON, SARIF or fix-its) */
            checks |= check_every_diagnostic_has_id;
        test.probe({.argv = {},
                    .expectation = text_format("%s.stderr", path),
                    .checks = checks});
        for (char *f : flags)
            test.probe_argument(f);
        if (!cplusplus && want_formats) {
            const std::array<const char *, 3> names = {
                "-fdiagnostics-format=json", "-fdiagnostics-format=sarif",
                "-fdiagnostics-style=narrated"};
            const std::array<const char *, 3> suffixes = {"json", "sarif",
                                                          "narrated"};
            for (size_t k = 0; k < names.size(); k++) {
                test.probe(
                    {.argv = {},
                     .expectation = text_format("%s.%s", path, suffixes[k])});
                test.probe_argument(flags[0]);
                test.probe_argument(names[k]);
                for (int a = 1; a < std::ssize(flags); a++)
                    test.probe_argument(flags[a]);
            }
        }
        if (!cplusplus && want_fix) {
            test.probe({.argv = {},
                        .expectation = text_format("%s.fixed", path),
                        .checks = check_fix_converges});
            for (char *f : flags)
                test.probe_argument(f);
        }
        if (char *xfail = directive_text(source, "diag-xfail"))
            test.xfail(xfail);
        else
            test.xfail(spec, h, o);
        free(source);
    }
    collector_cases("diag", collector, h, o, out);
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
