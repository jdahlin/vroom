/*
 * The vir-diff suite (doc/SEP-3.md, S3): every pass fixture of src/test/vir/pass converts to the complete diff
 * form and projects back to the legacy input and expected output byte for byte; the diff is smaller than the
 * two texts together; a marker at the start of a legacy line is refused, and a changed `+` line projects to
 * a different expectation.
 */
#include "check.h"
#include "collector.h"
#include "vir-diff.h"
#include "vir/diff-form.h"
#include <stdio.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Context {
    const char *dir;
};

char *judge_fixture(const char *path)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("%s: unreadable", path);
    if (vir::diff_form_is(
            text)) /* already in diff form: vir-diff's own check is the projection of what virtest reads */
        return nullptr;
    char *input = nullptr, *expected = nullptr, *error = nullptr,
         *diff = nullptr;
    if (!vir_legacy_split(text, &input, &expected, &error))
        return text_format("%s: %s", path, error);
    if (!vir_diff_make(input, expected, &diff, &error))
        return text_format("%s: %s", path, error);
    char *in2 = nullptr, *ex2 = nullptr;
    if (!vir_diff_project(diff, &in2, &ex2, &error))
        return text_format("%s: %s", path, error);
    if (strcmp(in2, input))
        return text_format("%s: the input does not project back", path);
    if (strcmp(ex2, expected))
        return text_format("%s: the expected output does not project back",
                           path);
    if (strlen(diff) >= strlen(input) + strlen(expected))
        return text_format("%s: the diff is not smaller than the two texts",
                           path);
    return nullptr;
}

char *judge_markers()
{
    char *diff = nullptr, *error = nullptr;
    if (vir_diff_make("-x\n", "y\n", &diff, &error))
        return text_dup("a marker in the input was accepted");
    if (vir_diff_make("x\n", "+y\n", &diff, &error))
        return text_dup("a marker in the expected output was accepted");
    return nullptr;
}

char *judge_mutation()
{
    char *diff = nullptr, *error = nullptr, *in = nullptr, *ex = nullptr,
         *in2 = nullptr, *ex2 = nullptr;
    if (!vir_diff_make("a\nb\nc\n", "a\nB\nc\n", &diff, &error))
        return error;
    if (strcmp(diff, "a\n-b\n+B\nc\n"))
        return text_format("unexpected diff: %s", diff);
    vir_diff_project(diff, &in, &ex, &error);
    char *changed = text_dup(diff);
    *strchr(changed, 'B') = 'X';
    vir_diff_project(changed, &in2, &ex2, &error);
    if (strcmp(in, in2) || !strcmp(ex, ex2))
        return text_dup("a changed + line must change the expectation only");
    return nullptr;
}

char *judge(void *context, const Instance &instance)
{
    auto *ctx = static_cast<Context *>(context);
    if (!strcmp(instance.test, "markers"))
        return judge_markers();
    if (!strcmp(instance.test, "mutation"))
        return judge_mutation();
    return judge_fixture(text_format("%s/%s", ctx->dir, instance.test));
}

int run_suite(const Host &h, const Options &o)
{
    static Context context;
    context.dir = text_format("%s/src/test/vir/pass", h.source_root);
    Collector collector;
    collector.test("markers");
    collector.test("mutation");
    char **dirs = nullptr;
    int nd = directory_names(context.dir, "", &dirs);
    for (int d = 0; d < nd; d++) {
        if (dirs[d][0] == '.')
            continue;
        char **names = nullptr;
        char *sub = text_format("%s/%s", context.dir, dirs[d]);
        int n = directory_names(sub, ".vir", &names);
        for (int i = 0; i < n; i++)
            collector.test(text_format("%s/%s", dirs[d], names[i]));
    }
    return collector_run("vir-diff", collector, judge, &context, o);
}

Suite vir_diff_suite = {.name = "vir-diff",
                        .covers = "src/bin/vtest src/test/vir/pass",
                        .about = "the complete diff form of the pass fixtures: "
                                 "legacy to diff to legacy, byte for byte",
                        .run = run_suite};
SuiteRegistration vir_diff_registration(&vir_diff_suite);

} // namespace

} // namespace vtest_suite
