/*
 * The directives suite (doc/SEP-3.md, S3): src/test/directives/NAME.c (or .vir) is parsed by directive.h and
 * what it declares, or the error it is refused with, is compared with NAME.expect.  Host-independent: the
 * `requires` and `xfail when=` of a file are evaluated for a fixed host, so the expectations hold anywhere.
 */
#include "check.h"
#include "collector.h"
#include "directive.h"
#include <port/fd.h>
#include <stdio.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Context {
    const char *dir;
    const Options *o;
};

const char *or_text(const char *value, const char *fallback)
{
    if (value)
        return value;
    return fallback;
}

/* BUG or WHY, and @STAGE when it names one */
const char *describe_xfail(const DirectiveXfail *xfail)
{
    if (!xfail)
        return "none";
    const char *reason = or_text(xfail->bug, xfail->why);
    if (!xfail->stage)
        return reason;
    return text_format("%s@%s", reason, xfail->stage);
}

char *describe(const DirectiveSpec &spec)
{
    const Host h = {
        .cpu = "x86_64", .os = "linux", .native_triple = "x86_64-linux-gnu"};
    const Options at2 = {.level = "-O2"};
    const Options at0 = {.level = "-O0"};
    char *text = text_format("kind=%s\ntags=", or_text(spec.kind, ""));
    for (int i = 0; i < std::ssize(spec.tags); i++) {
        const char *comma = ",";
        if (!i)
            comma = "";
        text = text_format("%s%s%s", text, comma, spec.tags[i]);
    }
    text = text_format("%s\nrows=%d\n", text, spec.rows());
    for (int r = 0; r < spec.rows() || r == 0; r++) {
        common::vector<char *> flags;
        directive_row_flags(spec, r, &flags);
        text = text_format("%scase%s:", text, directive_row_suffix(spec, r));
        for (char *f : flags)
            text = text_format("%s [%s]", text, f);
        text = text_format("%s\n", text);
    }
    char *unmet = directive_unmet(spec, h, at2);
    text = text_format("%sunmet=%s\n", text, or_text(unmet, "none"));
    return text_format("%sxfail-O2=%s\nxfail-O0=%s\n", text,
                       describe_xfail(directive_xfail(spec, h, at2)),
                       describe_xfail(directive_xfail(spec, h, at0)));
}

char *judge(void *context, const Instance &instance)
{
    auto *ctx = static_cast<Context *>(context);
    char *path = text_format("%s/%s", ctx->dir, instance.test);
    size_t length = 0;
    char *source = file_text(path, &length);
    if (!source)
        return text_format("%s: unreadable", path);
    DirectiveSpec spec;
    char *error = nullptr;
    char *got = nullptr;
    if (directives_parse(source, instance.test, &spec, &error))
        got = describe(spec);
    else
        got = text_format("error: %s\n", error);
    char *expect_path = text_format("%s.expect", path);
    if (ctx->o->bless) {
        char *temporary = text_format("%s.tmp", expect_path);
        FILE *f = fopen(temporary, "w");
        if (!f)
            return text_format("%s: cannot write", expect_path);
        bool wrote = fputs(got, f) >= 0;
        if (fclose(f) != 0 || !wrote ||
            port::path_rename(temporary, expect_path) != 0) {
            remove(temporary);
            return text_format("%s: cannot write", expect_path);
        }
        return nullptr;
    }
    size_t expect_length = 0;
    char *expect = file_text(expect_path, &expect_length);
    if (!expect || strcmp(expect, got))
        return text_format("%s differs:\n--- expected\n%s--- got\n%s",
                           expect_path, or_text(expect, "(none)\n"), got);
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    Context context = {
        .dir = text_format("%s/src/test/directives", h.source_root), .o = &o};
    Collector collector;
    char **names = nullptr;
    for (const char *suffix : {".c", ".vir"}) {
        int n = directory_names(context.dir, suffix, &names);
        for (int i = 0; i < n; i++)
            collector.test(names[i]);
    }
    return collector_run("directives", collector, judge, &context, o);
}

Suite directives_suite = {
    .name = "directives",
    .covers = "src/bin/vtest src/test/directives",
    .about = "the //% directives of test files: what they declare, and the "
             "errors with file:line (src/test/directives)",
    .run = run_suite};
SuiteRegistration directives_registration(&directives_suite);

} // namespace

} // namespace vtest_suite
