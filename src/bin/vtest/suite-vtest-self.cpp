/*
 * The vtest-self suite: vtest itself (compile, vlink, run in one process each) on src/test/vtest, the old
 * src/scripts/vtest-test.py.  The first line of each case is a "vtest: STATUS CODE" comment, vtest's result for
 * it: exit through exit(), a signal, a timeout, a compile error.  Every case is built by one `vtest build`
 * and run by one `vtest run`, both children of this process (its own file); x86-64 Linux hosts only.
 */
#include "check.h"
#include "collector.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

/* the fixture: the host the programs are built for */
struct Context {
    const Host *host = nullptr;
};

Host suite_host;
FixtureRef<Context> workspace;

const char *workspace_up(FixtureFrame &, Context &c)
{
    c.host = &suite_host;
    return nullptr;
}

int shell(const char *command)
{
    return system(command);
}

/* the words after "vtest:" in the first line of the case's source: STATUS CODE */
bool wanted(const char *text, char *status, size_t cap, char *code,
            size_t code_cap)
{
    const char *p = strstr(text, "vtest:");
    if (!p)
        return false;
    p += 6;
    while (*p == ' ')
        p++;
    size_t n = 0;
    while (p[n] && p[n] != ' ')
        n++;
    if (n >= cap)
        return false;
    memcpy(status, p, n);
    status[n] = 0;
    p += n;
    while (*p == ' ')
        p++;
    n = 0;
    while (p[n] && p[n] != ' ' && p[n] != '*')
        n++;
    if (n >= code_cap)
        return false;
    memcpy(code, p, n);
    code[n] = 0;
    return true;
}

/* a suite's process is judged by its exit status: words of a failure's log do not make it a skip */
char *judge_outcome()
{
    struct Row {
        int status;
        const char *last_line;
        SuiteOutcome outcome;
    };
    static constexpr std::array<Row, 7> rows = {{
        {.status = 0,
         .last_line = "x: 3 passed, 0 failed",
         .outcome = SuiteOutcome::Passed},
        {.status = 0,
         .last_line = "x: needs x86-64 Linux with glibc",
         .outcome = SuiteOutcome::Skipped},
        {.status = 1,
         .last_line = "x: 3 passed, 1 failed",
         .outcome = SuiteOutcome::Failed},
        {.status = 1,
         .last_line = "a.c: needs a declaration",
         .outcome = SuiteOutcome::Failed},
        {.status = 1,
         .last_line = "no work: src/scripts/fetch-testsuites.sh llvm",
         .outcome = SuiteOutcome::Failed},
        {.status = 128 + 5,
         .last_line = "x: no case collected (0 dropped)",
         .outcome = SuiteOutcome::Failed},
        {.status = exit_nothing_run,
         .last_line = "x: no case collected (2 dropped)",
         .outcome = SuiteOutcome::Skipped},
    }};
    char *bad = nullptr;
    for (const Row &row : rows)
        if (suite_outcome(row.status, row.last_line) != row.outcome)
            bad = text_format("%sstatus %d, \"%s\"; ", text_or_empty(bad),
                              row.status, row.last_line);
    return bad;
}

char *judge(void *, const Instance &instance)
{
    if (!strcmp(instance.test, "suite-outcome"))
        return judge_outcome();
    const Context *c = &instance.get(workspace);
    const Host &h = *c->host;
    char *self = own_executable();
    if (!self)
        return text_dup("cannot find the vtest executable");
    char *dir = text_format("%s/src/test/vtest", h.source_root);
    char *out = text_format("%s/build/vtest-self", h.source_root);
    shell(text_format("rm -rf '%s'", out));
    mkdir(text_format("%s/build", h.source_root), 0777);
    mkdir(out, 0777);
    char *manifest = text_format("%s/manifest", out);
    FILE *m = fopen(manifest, "wb");
    if (!m)
        return text_dup("cannot write the manifest");
    static constexpr std::array<const char *, 1> suffixes = {".c"};
    common::vector<char *> files;
    files_below(dir, suffixes.data(), 1, &files);
    common::vector<char *> names, status, codes;
    for (int i = 0; i < std::ssize(files); i++) {
        char *path = text_format("%s/%s", dir, files[i]);
        size_t n = 0;
        char *text = file_text(path, &n);
        std::array<char, 32> st{}, code{};
        if (!text ||
            !wanted(text, st.data(), st.size(), code.data(), code.size()))
            return text_format("%s: no `vtest: STATUS CODE` comment", files[i]);
        char *name = text_dup(files[i]);
        name[strlen(name) - 2] = 0;
        names.push_back(name);
        status.push_back(text_dup(st.data()));
        codes.push_back(text_dup(code.data()));
        fprintf(m,
                "%s\x1f%s\x1f--target=x86_64-linux-gnu\x1f-fPIE\x1f-O2\x1f-"
                "fexceptions\x1f%s\n",
                name, dir, path);
    }
    fclose(m);
    char *libvcc = text_format(
        "%.*s/libvcc.a", static_cast<int>(strrchr(self, '/') - self), self);
    char *build =
        text_format("'%s' --internal build '%s' -d '%s/o' --link '%s' --link "
                    "'%s' --link '%s' > '%s/build.log' 2>&1",
                    self, manifest, out, h.libm, h.libc, libvcc, out);
    if (shell(build))
        return text_format("vtest build failed (see %s/build.log)", out);
    char *run = text_format(
        "'%s' --internal run -d '%s/o' --timeout 500 > '%s/run.log' 2>&1", self,
        out, out);
    if (shell(run))
        return text_format("vtest run failed (see %s/run.log)", out);
    size_t length = 0;
    char *results = file_text(text_format("%s/o/results.tsv", out), &length);
    if (!results)
        return text_dup("no results.tsv");
    char *bad = nullptr;
    for (int i = 0; i < std::ssize(names); i++) {
        char *line = text_format("%s\t%s\t%s", names[i], status[i], codes[i]);
        bool found = false;
        for (const char *p = results; *p;) {
            const char *end = strchr(p, '\n');
            size_t len = strlen(p);
            if (end)
                len = static_cast<size_t>(end - p);
            if (len >= strlen(line) && !strncmp(p, line, strlen(line)) &&
                (len == strlen(line) || p[strlen(line)] == '\t'))
                found = true;
            if (!end)
                break;
            p = end + 1;
        }
        if (!found)
            bad = text_format("%s%s: want %s %s; ", text_or_empty(bad),
                              names[i], status[i], codes[i]);
    }
    char *libm_out = file_text(text_format("%s/o/exit-libm.out", out), &length);
    if (!libm_out || strcmp(libm_out, "hi 1.414214\n"))
        bad = text_format("%sexit-libm: output; ", text_or_empty(bad));
    char *bad_err = file_text(text_format("%s/o/bad.err", out), &length);
    if (!bad_err || !strstr(bad_err, "error"))
        bad = text_format("%sbad: no diagnostic; ", text_or_empty(bad));
    return bad;
}

int run_suite(const Host &h, const Options &o)
{
    if (!host_has_runtime(h) || !h.libm || !h.libc) {
        fprintf(stderr, "vtest-self: needs x86-64 Linux with glibc\n");
        return 0;
    }
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    collector.test("build-and-run").uses({workspace});
    collector.test("suite-outcome");
    return collector_run("vtest-self", collector, judge, nullptr, o, true);
}

Suite vtest_self_suite = {.name = "vtest-self",
                          .covers = "src/bin/vtest src/test/vtest",
                          .about = "vtest's own build and run: exit status, "
                                   "libm, signals, a hang, a compile error; "
                                   "a suite failed or skipped",
                          .run = run_suite};
SuiteRegistration vtest_self_registration(&vtest_self_suite);

} // namespace

} // namespace vtest_suite
