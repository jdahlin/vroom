/*
 * The vir-vectorize suite: src/test/vectorize, C in, VIR checked.  A file's header lists functions as
 * ` * VECTOR: name`, ` * SCALAR: name` or ` * XFAIL: name` (see basic.c: a function that should vectorize and
 * does not yet); every file is compiled at -O3 with -fvir-dump for x86-64 and arm64, and a function is
 * vectorized when its VIR has a vector type (i32x4, f64x2, ...).  One case per file and target.
 */
#include "check.h"
#include "collector.h"
#include "port/fd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct VectorSuite {
    char *directory = nullptr;
    char *root = nullptr;
};

bool word_character(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') || c == '_';
}

/* a type such as i32x4 or f64x2 as a word of the line */
bool has_vector_type(const char *line)
{
    for (const char *p = line; *p; p++) {
        if ((*p != 'i' && *p != 'f') || (p > line && word_character(p[-1])))
            continue;
        const char *q = p + 1;
        int digits = 0;
        while (*q >= '0' && *q <= '9') {
            q++;
            digits++;
        }
        if (!digits || *q != 'x')
            continue;
        q++;
        int lanes = 0;
        while (*q >= '0' && *q <= '9') {
            q++;
            lanes++;
        }
        if (lanes && !word_character(*q))
            return true;
    }
    return false;
}

Host suite_host;
FixtureRef<VectorSuite> workspace;

const char *workspace_up(FixtureFrame &, VectorSuite &s)
{
    s.root = text_dup(suite_host.source_root);
    s.directory = text_format("%s/src/test/vectorize", suite_host.source_root);
    return nullptr;
}

char *judge_vector(void *, const Instance &instance)
{
    const VectorSuite *s = &instance.get(workspace);
    char *name = text_dup(instance.test);
    const char *target = instance.value("target");
    char *path = text_format("%s/%s", s->directory, name);
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    common::vector<char *> args;
    args.push_back(text_format("--target=%s-linux-gnu", target));
    args.push_back(text_dup("-O3"));
    args.push_back(text_dup("-fvir-dump"));
    args.push_back(text_dup("-S"));
    args.push_back(text_dup(path));
    args.push_back(text_dup("-o"));
    args.push_back(text_dup(port::NULL_DEVICE));
    Capture capture;
    capture_begin(&capture);
    char *diagnostics = nullptr;
    int status = compile_capture(s->root, args.data(),
                                 static_cast<int>(args.size()), &diagnostics);
    char *out = nullptr, *dump = nullptr;
    size_t out_length = 0, dump_length = 0;
    capture_end(&capture, &out, &out_length, &dump, &dump_length);
    if (status)
        return text_format("%s: does not compile:\n%s", name, diagnostics);
    /* the functions found: `; NAME` starts one, a vector type in a later line marks it */
    common::vector<char *> names;
    common::vector<bool> vectors;
    for (char *line = dump; *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        if (line[0] == ';' && line[1] == ' ') {
            names.push_back(line + 2);
            vectors.push_back(false);
        } else if (!names.empty() && has_vector_type(line))
            vectors.back() = true;
        if (!end)
            break;
        line = end + 1;
    }
    char *problems = text_dup("");
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        const char *kind = nullptr;
        if (!strncmp(line, " * VECTOR: ", 11))
            kind = "VECTOR";
        else if (!strncmp(line, " * SCALAR: ", 11))
            kind = "SCALAR";
        else if (!strncmp(line, " * XFAIL: ", 10))
            kind = "XFAIL";
        if (kind) {
            const char *function = line + 10;
            if (kind[0] != 'X')
                function = line + 11;
            int found = -1;
            for (int i = 0; i < std::ssize(names); i++)
                if (!strcmp(names[i], function))
                    found = i;
            const char *why = nullptr;
            if (found < 0)
                why = "no VIR for it";
            else if (vectors[found] != (kind[0] == 'V')) {
                if (kind[0] == 'V')
                    why = "not vectorized";
                else if (kind[0] == 'S')
                    why = "vectorized";
                else
                    why = "XPASS: change the line to VECTOR";
            }
            if (why) {
                char *more = text_format("%s%s: %s (%s)\n", problems, function,
                                         why, target);
                free(problems);
                problems = more;
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
    if (!problems[0])
        return nullptr;
    return problems;
}

int run_vector(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<VectorSuite, workspace_up>(
        "workspace", FixtureSuite);
    char *directory = text_format("%s/src/test/vectorize", h.source_root);
    const std::array<const char *, 1> suffixes = {".c"};
    common::vector<char *> files;
    files_below(directory, suffixes.data(), 1, &files);
    for (char *file : files)
        collector.test(file)
            .parametrize("target", {"x86_64", "aarch64"})
            .uses({workspace});
    return collector_run("vir-vectorize", collector, judge_vector, nullptr, o,
                         true);
}

Suite vector_suite = {.name = "vir-vectorize",
                      .covers = "src/test/vectorize src/vir",
                      .about = "the loop vectorizer: functions that must "
                               "(VECTOR) or must not (SCALAR) vectorize",
                      .run = run_vector};
SuiteRegistration vector_registration(&vector_suite);

} // namespace

} // namespace vtest_suite
