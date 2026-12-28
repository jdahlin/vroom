/*
 * The x86-objects suite: the direct object `v++ -c` writes is byte for byte the object of its own
 * assembly text (`v++ -S`, then `v++ -c` of the .s: the assembler and the record path agree).  Over
 * the tests of src/test/vcc, x86-64 Linux, in this process, no other compiler.  A test neither path
 * compiles (it needs headers this host lacks) is not counted.
 */
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include "collect.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

/* the fixture: the host, the options and the scratch directory of the objects */
struct ObjectsContext {
    Host host = {};
    Options options;
    char *directory = nullptr;
};

Host suite_host;
Options suite_options;
FixtureRef<ObjectsContext> workspace;

const char *workspace_up(FixtureFrame &, ObjectsContext &c)
{
    c.host = suite_host;
    c.options = suite_options;
    c.directory = text_format("%s/build/vtest-x86-objects%s",
                              suite_host.source_root, suite_options.level);
    if (!port::tree_remove(c.directory) || !port::tree_make(c.directory))
        return "cannot make the scratch directory";
    return nullptr;
}

void flags_of(const ObjectsContext &c, const char *source,
              common::vector<char *> *flags)
{
    c_native_flags(c.host, c.options, flags, false, true, false);
    flags->push_back(text_dup(
        "--target=x86_64-linux-gnu")); /* (the target, whatever the host is) */
    for (const char *at = source; (at = strstr(at, "vcc-flags:"));) {
        at += strlen("vcc-flags:");
        const char *end = strstr(at, "*/");
        if (!end)
            break;
        char *text = text_format("%.*s", static_cast<int>(end - at), at);
        char *rest = text;
        for (char *w = nullptr; (w = strsep(&rest, " \t\n"));)
            if (*w)
                flags->push_back(text_dup(w));
        free(text);
    }
}

char *judge_objects(void *, const Instance &instance)
{
    const ObjectsContext *c = &instance.get(workspace);
    const char *name = instance.test;
    char *path = text_format("%s/src/test/vcc/%s.c", c->host.source_root, name);
    char *dir = text_format("%s/src/test/vcc", c->host.source_root);
    size_t length = 0;
    char *source = file_text(path, &length);
    if (char *needs = directive_text(source, "vcc-requires")) {
        if (strstr(needs, "cpu=") && !strstr(needs, "cpu=x86_64"))
            return nullptr; /* another CPU's test */
        if (strstr(needs, "os=emscripten"))
            return nullptr; /* WebAssembly's */
    }
    common::vector<char *> flags;
    flags_of(*c, source, &flags);
    char *file = text_format("%s.c", name);
    char *scratch = text_format("%s/%s", c->directory, name);
    mkdir(scratch, 0777);
    char *asm_file = text_format("%s/text.s", scratch);
    char *via_text = text_format("%s/via-text.o", scratch);
    char *direct = text_format("%s/direct.o", scratch);

    /* the assembly text */
    common::vector<char *> args;
    for (int i = 0; i < std::ssize(flags); i++)
        args.push_back(flags[i]);
    args.push_back(text_dup("-S"));
    args.push_back(file);
    args.push_back(text_dup("-o"));
    args.push_back(asm_file);
    char *diagnostics = nullptr;
    if (compile_capture(dir, args.data(), static_cast<int>(args.size()),
                        &diagnostics)) {
        free(diagnostics);
        free(source);
        return nullptr; /* not compiled on this host: not counted */
    }
    free(diagnostics);
    diagnostics = nullptr;
    common::vector<char *> assemble;
    assemble.push_back(text_dup("--target=x86_64-linux-gnu"));
    assemble.push_back(text_dup("-c"));
    assemble.push_back(asm_file);
    assemble.push_back(text_dup("-o"));
    assemble.push_back(via_text);
    if (compile_capture(scratch, assemble.data(),
                        static_cast<int>(assemble.size()), &diagnostics)) {
        char *p = text_format("%s: the assembler refuses vcc's own text: %s",
                              name, diagnostics);
        free(diagnostics);
        free(source);
        return p;
    }
    free(diagnostics);
    diagnostics = nullptr;
    common::vector<char *> direct_args;
    for (int i = 0; i < std::ssize(flags); i++)
        direct_args.push_back(flags[i]);
    direct_args.push_back(text_dup("-c"));
    direct_args.push_back(file);
    direct_args.push_back(text_dup("-o"));
    direct_args.push_back(direct);
    if (compile_capture(dir, direct_args.data(),
                        static_cast<int>(direct_args.size()), &diagnostics)) {
        char *p = text_format("%s: -c fails where -S succeeds: %s", name,
                              diagnostics);
        free(diagnostics);
        free(source);
        return p;
    }
    free(diagnostics);
    size_t a = 0, b = 0;
    char *text_object = file_text(via_text, &a);
    char *direct_object = file_text(direct, &b);
    char *problem = nullptr;
    if (!text_object || !direct_object || a != b ||
        memcmp(text_object, direct_object, a))
        problem = text_format("%s: the direct object (%zu bytes) differs from "
                              "the assembled text's (%zu bytes)",
                              name, b, a);
    free(text_object);
    free(direct_object);
    free(source);
    return problem;
}

int run_objects(const Host &h, const Options &o)
{
    suite_host = h;
    suite_options = o;
    Collector collector;
    workspace = collector.fixtures().add<ObjectsContext, workspace_up>(
        "workspace", FixtureSuite);
    char *dir = text_format("%s/src/test/vcc", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 2] = 0;
        /* x86_pcmpstr (256 repetitive switch cases, 60% of CPU) and init_large
           (350 MB initializer) are covered by suite vcc; --full includes them here too */
        if (!o.full && o.filters.empty() && o.nodes.empty() && !o.replay &&
            (!strcmp(stem, "x86_pcmpstr") || !strcmp(stem, "init_large"))) {
            free(stem);
            continue;
        }
        collector.test(stem).uses({workspace});
    }
    return collector_run("x86-objects", collector, judge_objects, nullptr, o,
                         true);
}

Suite objects_suite = {
    .name = "x86-objects",
    .covers = "src/arch/x64 src/test/vcc",
    .about = "v++ -c = the object of v++ -S's text (src/test/vcc)",
    .run = run_objects};
SuiteRegistration objects_registration(&objects_suite);

} // namespace

} // namespace vtest_suite
