/*
 * The vlink-wasm suite: vlink's WebAssembly links against wasm-ld's (src/test/vlink-wasm).
 * cases.txt has one link a line, `NAME: ARGUMENTS`, over the objects and archives of the
 * directory (clang's, from the sources in its src/); the link runs in this process
 * (ld::ld_main as wasm-ld, in that directory) with `-o NAME.wasm` in a scratch directory.
 * NAME.expect is what wasm-ld 24 gave: the module's SHA-256 and size, or `failed` and its
 * messages.  Every bad-* file is a corrupt object or archive: its link must fail with an
 * error and no crash, so the suite is one for the ASan build too.
 */
#include "check.h"
#include "collect.h"
#include "collector.h"
#include "common/digest.h"
#include "ld/ld.h"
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
    char *got = nullptr;
    if (status) {
        got = text_format("failed\n%s", messages);
    } else {
        size_t length = 0;
        char *bytes = file_text(output, &length);
        if (!bytes)
            return text_dup("the link wrote no module");
        std::array<uint8_t, 32> digest = {};
        common::digest_sha256(bytes, length, digest.data());
        got = text_dup("sha256 ");
        for (uint8_t b : digest)
            got = text_format("%s%02x", got, b);
        got = text_format("%s %zu\n%s", got, length, messages);
        free(bytes);
        unlink(output);
    }
    size_t expect_length = 0;
    char *expect = file_text(text_format("%s/%s.expect", c.directory, k->name),
                             &expect_length);
    if (!expect)
        return error("no .expect file");
    if (strcmp(got, expect) != 0)
        return text_format("expected:\n%sgot:\n%s", expect, got);
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    Context context;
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
    .about = "WebAssembly links = wasm-ld's (SHA-256 checked in), corrupt "
             "inputs fail cleanly (src/test/vlink-wasm)",
    .run = run_suite};
SuiteRegistration vlink_wasm_registration(&vlink_wasm_suite);

} // namespace

} // namespace vtest_suite
