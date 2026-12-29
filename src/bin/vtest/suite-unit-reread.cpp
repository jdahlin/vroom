/*
 * A unit as an object for link-time optimization holds it (doc/PLAN-lto.md, L2): each C++ program of
 * src/test/cxx/run compiled for x86-64 twice, from the unit the front end made and, with -fvir-reread, from the same
 * unit written as bytes and read back.  The two objects are the same bytes, with -g too.  The programs with
 * directives (options or conditions of their own) are left out.
 */
#include "check.h"
#include "collector.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

struct Context {
    char *root = nullptr, *work = nullptr;
    const char *intrinsics = nullptr;
};

char *compile(const Context *c, const char *flags, bool reread,
              const char *source, const char *output)
{
    common::vector<char *> a;
    a.push_back(text_dup("--target=x86_64-linux-gnu"));
    a.push_back(text_dup("-nostdinc"));
    a.push_back(text_dup("-I"));
    a.push_back(text_format("%s/src/test/rt/include", c->root));
    a.push_back(text_dup("-isystem"));
    a.push_back(text_format("%s/src/headers/freestanding", c->root));
    if (c->intrinsics) {
        a.push_back(text_dup("-isystem"));
        a.push_back(text_dup(c->intrinsics));
    }
    a.push_back(text_dup("-std=c++20"));
    a.push_back(text_dup("-w"));
    /* "O2-g": the level, then what comes with it */
    a.push_back(text_format("-%.2s", flags));
    if (flags[2])
        a.push_back(text_dup(flags + 2));
    if (reread)
        a.push_back(text_dup("-fvir-reread"));
    a.push_back(text_dup("-c"));
    a.push_back(text_dup(source));
    a.push_back(text_dup("-o"));
    a.push_back(text_dup(output));
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("does not compile: %.300s", text_or_empty(err));
    return nullptr;
}

char *judge(void *context, const Instance &instance)
{
    const auto *c = static_cast<const Context *>(context);
    const char *name = instance.value("program");
    const char *flags = instance.value("options");
    char *source = text_format("%s/src/test/cxx/run/%s", c->root, name);
    char *plain = text_format("%s/%s.%s.plain.o", c->work, name, flags);
    char *reread = text_format("%s/%s.%s.reread.o", c->work, name, flags);
    char *why = compile(c, flags, false, source, plain);
    if (!why)
        why = compile(c, flags, true, source, reread);
    if (why)
        return why;
    size_t plain_size = 0, reread_size = 0;
    const char *plain_bytes = file_text(plain, &plain_size);
    const char *reread_bytes = file_text(reread, &reread_size);
    if (!plain_bytes || !reread_bytes || !plain_size)
        return text_dup("no object");
    if (plain_size != reread_size ||
        memcmp(plain_bytes, reread_bytes, plain_size) != 0)
        return text_format("-fvir-reread changes the object: %s and %s", plain,
                           reread);
    remove(plain);
    remove(reread);
    return nullptr;
}

/* options or conditions of its own (cxx-run-flags:, //% flags and the like) */
bool has_directives(const char *path)
{
    size_t size = 0;
    char *text = file_text(path, &size);
    if (!text)
        return true;
    const bool has = strstr(text, "cxx-run-") || strstr(text, "//%");
    free(text);
    return has;
}

int run_suite(const Host &h, const Options &o)
{
    static Context c;
    c.root = text_dup(h.source_root);
    c.intrinsics = h.intrinsics_include;
    mkdir(text_format("%s/build", c.root), 0777);
    c.work = text_format("%s/build/vtest-unit-reread", c.root);
    mkdir(c.work, 0777);
    char **names = nullptr;
    const int count = directory_names(
        text_format("%s/src/test/cxx/run", c.root), ".cpp", &names);
    common::vector<const char *> programs;
    for (int i = 0; i < count; i++)
        if (!has_directives(
                text_format("%s/src/test/cxx/run/%s", c.root, names[i])))
            programs.push_back(names[i]);
    Collector collector;
    collector.test("same")
        .parametrize("program", programs.data(),
                     static_cast<int>(programs.size()))
        .parametrize("options", {"O0", "O2-g"});
    return collector_run("unit-reread", collector, judge, &c, o, true);
}

Suite reread_suite = {
    .name = "unit-reread",
    .covers = "src/test/cxx/run",
    .about = "a C++ unit written and read back compiles to the same object",
    .run = run_suite};
SuiteRegistration reread_registration(&reread_suite);

} // namespace

} // namespace vtest_suite
