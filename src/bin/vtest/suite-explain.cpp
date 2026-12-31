/*
 * The explain suite: the `vcc --explain` pages (doc/diag/ID.md, the old src/scripts/vcc-explain.py).  For every
 * page: ID is a diagnostic id vcc has (diag/diagnostic-ids.h, or a string the C front end passes); the
 * page has one `c wrong` and one `c fixed` example; v++ gives the wrong one a diagnostic with that id
 * (-fdiagnostics-show-id) and the fixed one none with it, and no error; `v++ --explain ID` prints the
 * page (the compiled-in table, src/tools/gen-explain.py, is up to date).  Both examples use the page's
 * `<!-- flags: ... -->` options.
 */
#include "check.h"
#include "collector.h"
#include <array>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

/* the fixture: the work directory and the table of ids the pages are checked against */
struct Context {
    char *root = nullptr, *work = nullptr, *ids = nullptr;
    size_t ids_size = 0;
};

Host suite_host; /* (the suite's host: the setup of `workspace` reads it) */
FixtureRef<Context> workspace;

const char *workspace_up(FixtureFrame &, Context &context)
{
    const Host &h = suite_host;
    context.root = text_dup(h.source_root);
    context.work = text_format("%s/build/vtest-explain", h.source_root);
    mkdir(text_format("%s/build", h.source_root), 0777);
    mkdir(context.work, 0777);
    context.ids =
        file_text(text_format("%s/src/diag/diagnostic-ids.h", h.source_root),
                  &context.ids_size);
    if (!context.ids)
        context.ids = text_dup("");
    return nullptr;
}

bool word_char(char c)
{
    return isalnum(static_cast<unsigned char>(c)) || c == '_';
}

/* TEXT has the whole word WORD after `prefix` */
bool has_word(const char *text, const char *prefix, const char *word)
{
    size_t n = strlen(word);
    for (const char *p = text; (p = strstr(p, prefix)) != nullptr; p++) {
        const char *q = p + strlen(prefix);
        if (!strncmp(q, word, n) && !word_char(q[n]))
            return true;
    }
    return false;
}

/* the ids the code sets itself are strings of the C front end's files */
bool known_id(const Context *c, const char *id)
{
    if (has_word(c->ids, "{.name = \"", id))
        return true;
    static constexpr std::array<const char *, 2> suffixes = {".c", ".cpp"};
    char *dir = text_format("%s/src/frontend/cplusplus/c", c->root);
    common::vector<char *> files;
    files_below(dir, suffixes.data(), 2, &files);
    char *quoted = text_format("\"%s\"", id);
    for (int i = 0; i < std::ssize(files); i++) {
        size_t n = 0;
        char *text = file_text(text_format("%s/%s", dir, files[i]), &n);
        bool found = text && strstr(text, quoted);
        free(text);
        if (found)
            return true;
    }
    return false;
}

/* the body of the fence "```c KIND\n" ... "```", or null; *twice set when there are two */
char *example(const char *page, const char *kind, bool *twice)
{
    char *fence = text_format("```c %s\n", kind);
    const char *p = strstr(page, fence);
    if (!p)
        return nullptr;
    p += strlen(fence);
    const char *end = strstr(p, "```");
    if (!end)
        return nullptr;
    if (strstr(end, fence))
        *twice = true;
    return text_format("%.*s", static_cast<int>(end - p), p);
}

bool shows_id(const char *err, const char *id)
{
    char *tail = text_format(" [%s]", id);
    size_t n = strlen(tail);
    for (const char *p = err; (p = strstr(p, tail)) != nullptr; p += n)
        if (p[n] == '\n' || p[n] == 0)
            return true;
    return false;
}

char *judge(void *, const Instance &instance)
{
    const Context *c = &instance.get(workspace);
    const char *id = instance.id;
    char *path = text_format("%s/doc/diag/%s.md", c->root, id);
    size_t length = 0;
    char *page = file_text(path, &length);
    if (!page)
        return text_format("cannot read %s", path);
    char *why = nullptr;
    if (!known_id(c, id))
        why = text_dup("not an id vcc gives");
    common::vector<char *> flags;
    const char *f = strstr(page, "<!--");
    if (f) {
        f += 4;
        while (*f == ' ')
            f++;
        if (!strncmp(f, "flags:", 6)) {
            const char *close = strstr(f, "-->");
            if (close) {
                char *list =
                    text_format("%.*s", static_cast<int>(close - f - 6), f + 6);
                for (char *w = strtok(list, " \t\n"); w;
                     w = strtok(nullptr, " \t\n"))
                    flags.push_back(text_dup(w));
            }
        }
    }
    for (const char *kind : {"wrong", "fixed"}) {
        bool twice = false;
        char *body = example(page, kind, &twice);
        if (twice)
            why = text_format("%stwo `c %s` examples; ", text_or_empty(why),
                              kind);
        if (!body) {
            why =
                text_format("%sno `c %s` example; ", text_or_empty(why), kind);
            continue;
        }
        char *source = text_format("%s/%s-%s.c", c->work, id, kind);
        FILE *out = fopen(source, "wb");
        if (!out)
            return text_dup("cannot write the example");
        fputs(body, out);
        fclose(out);
        common::vector<char *> a;
        a.push_back(text_dup("--target=aarch64-linux-gnu"));
        a.push_back(text_dup("-fsyntax-only"));
        a.push_back(text_dup("-fno-color-diagnostics"));
        a.push_back(text_dup("-fdiagnostics-show-id"));
        for (int i = 0; i < std::ssize(flags); i++)
            a.push_back(flags[i]);
        a.push_back(source);
        char *err = nullptr;
        compile_capture(c->work, a.data(), static_cast<int>(a.size()), &err,
                        nullptr);
        bool has = shows_id(text_or_empty(err), id);
        if (!strcmp(kind, "wrong") && !has)
            why = text_format("%sthe wrong example does not give it; ",
                              text_or_empty(why));
        if (!strcmp(kind, "fixed")) {
            if (has)
                why = text_format("%sthe fixed example still gives it; ",
                                  text_or_empty(why));
            if (strstr(text_or_empty(err), ": error: ") ||
                strstr(text_or_empty(err), ": fatal error: "))
                why = text_format("%sthe fixed example has an error; ",
                                  text_or_empty(why));
        }
    }
    common::vector<char *> a;
    a.push_back(text_dup("--explain"));
    a.push_back(text_dup(id));
    char *err = nullptr, *printed = nullptr;
    int status = compile_capture(c->work, a.data(), static_cast<int>(a.size()),
                                 &err, &printed);
    if (status || !printed || strcmp(printed, page))
        why = text_format("%svpp --explain does not print it (run "
                          "src/tools/gen-explain.py); ",
                          text_or_empty(why));
    return why;
}

int run_suite(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    char *dir = text_format("%s/doc/diag", h.source_root);
    static constexpr std::array<const char *, 1> suffixes = {".md"};
    common::vector<char *> pages;
    files_below(dir, suffixes.data(), 1, &pages);
    for (int i = 0; i < std::ssize(pages); i++) {
        char *name = pages[i];
        size_t n = strlen(name);
        if (n < 4 || strchr(name, '/') ||
            !islower(static_cast<unsigned char>(name[0])))
            continue;
        name[n - 3] = 0;
        collector.test(name).uses({workspace});
    }
    return collector_run("explain", collector, judge, nullptr, o, true);
}

Suite explain_suite = {.name = "explain",
                       .covers = "src/diag",
                       .about = "the `vcc --explain` pages: wrong example "
                                "gives the id, fixed one nothing",
                       .run = run_suite};
SuiteRegistration explain_registration(&explain_suite);

} // namespace

} // namespace vtest_suite
