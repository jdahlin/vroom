/*
 * The vlink-wasm suite: vlink's WebAssembly links (src/test/vlink-wasm; doc/SPEC-wasm-linker.md).
 * cases.txt has one link a line, `NAME: ARGUMENTS`, over the objects and archives of the
 * directory (clang's, from the sources in its src/); the link runs in this process
 * (ld::ld_main as wasm-ld, in that directory) with `-o NAME.wasm` in a scratch directory.
 * NAME.expect is what a loader sees of the module wasm-ld 24 made (wasm-module.h), or `failed`;
 * then a line `says TEXT` for each thing a message has to hold: a symbol, a file, an option.
 * How a message is worded and the order of what is in a module are the linker's own.
 * --bless writes what a module is, and leaves the `says` lines.  Every bad-* file is a corrupt
 * object or archive: its link must fail with an error and no crash, so the suite is one for
 * the ASan build too.
 */
#include "check.h"
#include "collect.h"
#include "collector.h"
#include "ld/ld.h"
#include "wasm-module.h"
#include "port/fd.h"
#include "port/tree.h"
#include <algorithm>
#include <array>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct LinkCase {
    char *name = nullptr;
    char *arguments = nullptr; /* null: a bad input, named by `name` */
};

struct Context {
    char *directory = nullptr; /* src/test/vlink-wasm */
    char *scratch = nullptr;
    bool bless = false;
    common::vector<LinkCase> cases;
};

char *scratch_make(const char *root)
{
    std::array<char, PATH_MAX> directory = {};
    snprintf(directory.data(), directory.size(), "%s/build/vlink-wasm-XXXXXX",
             root);
    char *made = mkdtemp(directory.data());
    if (!made) {
        char *build = text_format("%s/build", root);
        mkdir(build, 0777);
        free(build);
        made = mkdtemp(directory.data());
    }
    if (!made)
        return nullptr;
    return text_dup(made);
}

/* the link's status; its messages in *messages */
int link_run(const Context &c, common::vector<char *> *argv, char **messages)
{
    FILE *err = tmpfile();
    if (!err)
        return -1;
    port::Directory directory(c.directory);
    int status = -1;
    if (directory)
        status = ld::ld_main(static_cast<int>(argv->size()), argv->data(),
                             directory.dir(), err);
    long size = ftell(err);
    size = std::max<long>(size, 0);
    rewind(err);
    auto *text = static_cast<char *>(calloc(static_cast<size_t>(size) + 1, 1));
    if (text && fread(text, 1, static_cast<size_t>(size), err) !=
                    static_cast<size_t>(size))
        text[0] = 0;
    fclose(err);
    *messages = text;
    return status;
}

/* `text`'s next line at *cursor that is not a function's name, null at the end */
char *next_fact(const char **cursor)
{
    while (**cursor) {
        const char *line = *cursor, *end = strchr(line, '\n');
        if (!end)
            end = line + strlen(line);
        *cursor = end;
        if (*end)
            *cursor = end + 1;
        if (strncmp(line, "function ", 9) != 0)
            return text_format("%.*s", static_cast<int>(end - line), line);
    }
    return nullptr;
}

/* the same facts, and every function expected is there: those that the linker makes itself have
   names of its own choice */
bool same_but_functions(const char *expected, const char *got)
{
    const char *a = expected, *b = got;
    for (;;) {
        const char *one = next_fact(&a), *other = next_fact(&b);
        if (!one || !other) {
            if (one != other)
                return false;
            break;
        }
        if (strcmp(one, other) != 0)
            return false;
    }
    for (const char *line = expected; line && *line;) {
        const char *end = strchr(line, '\n');
        if (!end)
            return false;
        char *whole =
            text_format("%.*s", static_cast<int>(end + 1 - line), line);
        if (!strncmp(line, "function ", 9) && !strstr(got, whole))
            return false;
        line = end + 1;
    }
    return true;
}

char *judge(void *context, const Instance &instance)
{
    const Context &c = *static_cast<Context *>(context);
    const LinkCase *k = nullptr;
    for (const LinkCase &candidate : c.cases)
        if (!strcmp(candidate.name, instance.id))
            k = &candidate;
    if (!k)
        return error("no such case");
    char *output = text_format("%s/%s.wasm", c.scratch, k->name);
    common::vector<char *> argv;
    argv.push_back(text_dup("wasm-ld"));
    if (!k->arguments) {
        for (const char *a : {"-m", "wasm32", "--no-entry", "--allow-undefined",
                              "--export-all", "--whole-archive", "-Bdynamic"})
            argv.push_back(text_dup(a));
        argv.push_back(k->name);
    } else {
        char *copy = text_dup(k->arguments);
        for (char *rest = copy, *word = nullptr; (word = strsep(&rest, " "));)
            if (*word)
                argv.push_back(word);
    }
    argv.push_back(text_dup("-o"));
    argv.push_back(output);
    char *messages = nullptr;
    int status = link_run(c, &argv, &messages);
    if (status < 0 || !messages)
        return error("the link could not run");
    if (!k->arguments) {
        if (!status)
            return text_dup("a corrupt input linked");
        if (!strstr(messages, "error:"))
            return text_format("failed without an error: %s", messages);
        return nullptr;
    }
    char *got = text_dup("failed\n");
    if (!status) {
        size_t length = 0;
        char *bytes = file_text(output, &length);
        if (!bytes)
            return text_dup("the link wrote no module");
        got = wasm_module_describe(
            static_cast<uint8_t *>(static_cast<void *>(bytes)), length);
        free(bytes);
        unlink(output);
    }
    size_t expect_length = 0;
    char *path = text_format("%s/%s.expect", c.directory, k->name);
    char *expect = file_text(path, &expect_length);
    char *facts = text_dup(""), *says = text_dup("");
    for (char *rest = expect, *line = nullptr; (line = strsep(&rest, "\n"));) {
        if (!strncmp(line, "says ", 5)) {
            says = text_format("%s%s\n", says, line);
            if (!strstr(messages, line + 5))
                return text_format("no message holds `%s`:\n%s", line + 5,
                                   messages);
        } else if (*line) {
            facts = text_format("%s%s\n", facts, line);
        }
    }
    if (c.bless) {
        FILE *f = fopen(path, "w");
        if (!f)
            return error("the .expect file cannot be written");
        fprintf(f, "%s%s", got, says);
        fclose(f);
        return nullptr;
    }
    if (!expect)
        return error("no .expect file");
    if (*messages && !*says)
        return text_format("a message where none is expected: %s", messages);
    if (strcmp(got, facts) != 0 && !same_but_functions(facts, got))
        return text_format("expected:\n%sgot:\n%s%s", facts, got, messages);
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    Context context;
    context.bless = o.bless;
    context.directory = text_format("%s/src/test/vlink-wasm", h.source_root);
    context.scratch = scratch_make(h.source_root);
    if (!context.scratch) {
        fprintf(stderr, "vlink-wasm: no scratch directory\n");
        return 2;
    }
    size_t length = 0;
    char *table =
        file_text(text_format("%s/cases.txt", context.directory), &length);
    if (!table) {
        fprintf(stderr, "vlink-wasm: no cases.txt\n");
        return 2;
    }
    Collector collector;
    for (char *rest = table, *line = nullptr; (line = strsep(&rest, "\n"));) {
        char *colon = strchr(line, ':');
        if (!*line || *line == '#' || !colon)
            continue;
        *colon = 0;
        context.cases.push_back({.name = line, .arguments = colon + 1});
        collector.test(line);
    }
    for (const char *suffix : {".o", ".a", ".so"}) {
        char **names = nullptr;
        int n = directory_names(context.directory, suffix, &names);
        for (int i = 0; i < n; i++) {
            if (strncmp(names[i], "bad-", 4) != 0)
                continue;
            context.cases.push_back({.name = names[i], .arguments = nullptr});
            collector.test(names[i]);
        }
    }
    int status =
        collector_run("vlink-wasm", collector, judge, &context, o, false);
    port::tree_remove(context.scratch);
    return status;
}

Suite vlink_wasm_suite = {
    .name = "vlink-wasm",
    .covers = "src/platform/wasm src/test/vlink-wasm",
    .about = "WebAssembly links give what a loader sees of wasm-ld's, corrupt "
             "inputs fail cleanly (src/test/vlink-wasm)",
    .run = run_suite};
SuiteRegistration vlink_wasm_registration(&vlink_wasm_suite);

} // namespace

} // namespace vtest_suite
