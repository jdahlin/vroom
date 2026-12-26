/*
 * The check-accounting suite (SEP-3 S1): check_run accounts for every selected case.  A case that -x
 * stopped before, or that no worker judged, is "not run": it is not a pass, and the suite fails with it.
 * Each case runs the runner on six cases of which the third fails, with -x and one job, over the plain pool
 * and over forked workers, and reads the summary line and the status.
 */
#include "check.h"
#include "collector.h"
#include "run-record.h"
#include "port/tree.h"
#include <signal.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

CheckCases outer;

bool crash_second =
    false; /* set in the forked outer child before the inner run */

char *inner_judge(void *, int index)
{
    if (crash_second && index == 1)
        raise(SIGSEGV);
    if (index == 2)
        return text_dup(R"j(fails <on> & "purpose")j");
    return nullptr;
}

/* the inner runner's summary line and exit status, its stdout captured */
char *run_inner(bool forked, bool first, const char *want_summary,
                bool want_failure)
{
    CheckCases inner;
    inner.suite = "accounting-inner";
    for (int i = 0; i < 6; i++)
        inner.names.push_back(text_format("case-%d", i));
    inner.judge = inner_judge;
    inner.forked = forked;
    Options o;
    o.jobs = 1;
    o.first = first;
    o.quiet = true;
    Capture c;
    capture_begin(&c);
    int status = check_run(&inner, o);
    char *out = nullptr, *err = nullptr;
    size_t out_length = 0, err_length = 0;
    capture_end(&c, &out, &out_length, &err, &err_length);
    if (!strstr(out, want_summary))
        return text_format(R"j(expected "%s" in: %s)j", want_summary, out);
    if ((status != 0) != want_failure)
        return text_format("exit status %d", status);
    return nullptr;
}

/* the verdict table of suite.cpp: a lost run is never an expected failure */
char *judge_kinds(void *, int)
{
    struct Row {
        bool passed, xfail, infrastructure;
        const char *kind;
    };
    static constexpr std::array<Row, 6> rows = {{{.passed = true,
                                                  .xfail = false,
                                                  .infrastructure = false,
                                                  .kind = "pass"},
                                                 {.passed = false,
                                                  .xfail = false,
                                                  .infrastructure = false,
                                                  .kind = "fail"},
                                                 {.passed = false,
                                                  .xfail = true,
                                                  .infrastructure = false,
                                                  .kind = "xfail"},
                                                 {.passed = true,
                                                  .xfail = true,
                                                  .infrastructure = false,
                                                  .kind = "xpass"},
                                                 {.passed = false,
                                                  .xfail = true,
                                                  .infrastructure = true,
                                                  .kind = "fail"},
                                                 {.passed = false,
                                                  .xfail = false,
                                                  .infrastructure = true,
                                                  .kind = "fail"}}};
    for (const Row &r : rows) {
        const char *got = outcome_kind(r.passed, r.xfail, r.infrastructure);
        if (strcmp(got, r.kind))
            return text_format("passed=%d xfail=%d lost=%d: %s, expected %s",
                               r.passed, r.xfail, r.infrastructure, got,
                               r.kind);
    }
    return nullptr;
}

const char *record_root = nullptr;

/* run the six-case inner suite with --record; the archive's directory */
char *record_inner(const char *name)
{
    char *dir = text_format("%s/%s", record_root, name);
    CheckCases inner;
    inner.suite = "accounting-inner";
    for (int i = 0; i < 6; i++)
        inner.names.push_back(text_format("case-%d", i));
    inner.judge = inner_judge;
    Options o;
    o.jobs = 1;
    o.quiet = true;
    o.record = dir;
    Capture c;
    capture_begin(&c);
    check_run(&inner, o);
    char *out = nullptr, *err = nullptr;
    size_t a = 0, b = 0;
    capture_end(&c, &out, &a, &err, &b);
    return dir;
}

/* the archive with line number DROP (1-based) removed, or cut LEAVE bytes short when DROP is 0 */
void damage(const char *dir, int drop, size_t leave)
{
    char *path = text_format("%s/run.jsonl", dir);
    size_t n = 0;
    char *text = file_text(path, &n);
    FILE *f = fopen(path, "wb");
    int line = 1;
    if (drop <
        0) { /* -1: the last line (the end record), -2 the one before it */
        int lines = 0;
        for (size_t i = 0; i < n; i++)
            if (text[i] == '\n')
                lines++;
        drop = lines + 1 + drop;
    }
    size_t end = n - leave;
    for (size_t i = 0; i < end; i++) {
        if (line != drop)
            fputc(text[i], f);
        if (text[i] == '\n')
            line++;
    }
    fclose(f);
}

char *judge_record(int which)
{
    char *dir = record_inner(text_format("archive-%d", which));
    RunSummary s;
    if (which == 0) {
        if (!run_record_read(dir, &s) || !s.complete || s.cases != 6 ||
            s.pass != 5 || s.fail != 1)
            return text_format("a complete run: %d cases, %d passed, %d "
                               "failed, complete=%d, problem=%s",
                               s.cases, s.pass, s.fail, s.complete,
                               text_or_empty(s.problem));
        return nullptr;
    }
    if (which == 1)
        damage(dir, -1, 0); /* the end record */
    if (which == 2)
        damage(dir, 10,
               0); /* the first result (line 9 is its start); the end stays */
    if (which == 3)
        damage(dir, 0, 12); /* the end record cut off mid-line */
    if (!run_record_read(dir, &s))
        return text_dup("cannot read the damaged archive");
    if (s.complete || !s.problem)
        return text_format("damage %d went unnoticed (complete=%d)", which,
                           s.complete);
    return nullptr;
}

/* JUnit from the archive: counts, escaping, and an incomplete run that cannot look green */
char *judge_junit(int which)
{
    char *dir = record_inner(text_format("junit-%d", which));
    if (which == 1)
        damage(dir, -1, 0); /* the end record */
    char *xml = text_format("%s/report.xml", dir);
    std::array<char *, 3> argv = {dir, const_cast<char *>("--junit-xml"), xml};
    if (run_record_report(3, argv.data()))
        return text_dup("the report was not written");
    size_t n = 0;
    char *text = file_text(xml, &n);
    if (!text)
        return text_dup("no report");
    if (which == 0 &&
        (!strstr(text, R"j(tests="6" failures="1" errors="0" skipped="0")j") ||
         !strstr(text, "fails &lt;on&gt; &amp; &quot;purpose&quot;")))
        return text_format("a complete run's report: %s", text);
    if (which == 1 &&
        (!strstr(text, R"j(errors="1")j") || !strstr(text, "run-complete")))
        return text_format("an incomplete run looks green: %s", text);
    return nullptr;
}

/* a worker that dies on its case: that case is CRASH, the others still get verdicts */
char *judge_crash()
{
    crash_second = true;
    char *dir = text_format("%s/crash", record_root);
    CheckCases inner;
    inner.suite = "accounting-inner";
    for (int i = 0; i < 6; i++)
        inner.names.push_back(text_format("case-%d", i));
    inner.judge = inner_judge;
    inner.forked = true;
    Options o;
    o.jobs = 1;
    o.quiet = true;
    o.record = dir;
    Capture c;
    capture_begin(&c);
    int status = check_run(&inner, o);
    crash_second =
        false; /* (the outer worker runs the next case: no leaking into it) */
    char *out = nullptr, *err = nullptr;
    size_t a = 0, b = 0;
    capture_end(&c, &out, &a, &err, &b);
    RunSummary s;
    if (!run_record_read(dir, &s) || !s.complete)
        return text_format("the archive after a crash: %s",
                           text_or_empty(s.problem));
    bool crashed = false;
    for (int i = 0; i < std::ssize(s.results_list); i++)
        if (!strcmp(s.results_list[i].id, "case-1"))
            crashed = !strcmp(s.results_list[i].outcome, "CRASH");
    if (!crashed || status == 0)
        return text_format("case-1 not recorded as CRASH (status %d): %s",
                           status, out);
    if (s.results != 6 || s.pass + s.fail + s.not_run != 6)
        return text_format("every case needs one outcome: %s", out);
    return nullptr;
}

/* rerun: a recorded failure that passes now exits 0, an unknown case 2; show --case prints the command */
char *judge_rerun()
{
    char *dir = text_format("%s/rerun", record_root);
    port::tree_make(dir);
    char *path = text_format("%s/run.jsonl", dir);
    FILE *f = fopen(path, "wb");
    if (!f)
        return text_dup("cannot write the archive");
    std::array<char, 4096> self = {};
    if (readlink("/proc/self/exe", self.data(), self.size() - 1) <= 0)
        return text_dup("cannot find this program");
    fprintf(
        f,
        "{\"seq\":0,\"kind\":\"run\",\"version\":1,\"suite\":\"check-"
        "accounting\","
        "\"level\":\"-O2\",\"seed\":0,\"argv\":[\"%s\",\"suite\","
        "\"check-accounting\",\"-q\"],\"tool_xxh3\":\"%s\"}\n"
        "{\"seq\":1,\"kind\":\"case\",\"id\":\"first-plain\"}\n"
        "{\"seq\":2,\"kind\":\"result\",\"id\":\"first-plain\",\"outcome\":"
        "\"FAIL\","
        "\"elapsed_ns\":1,\"stage\":\"judge\",\"detail\":\"it failed once\"}\n"
        "{\"seq\":3,\"kind\":\"end\",\"complete\":true}\n",
        self.data(), run_record_tool_digest());
    fclose(f);
    std::array<char *, 3> argv = {dir, const_cast<char *>("--case"),
                                  const_cast<char *>("first-plain")};
    Capture c;
    capture_begin(&c);
    int status = run_record_rerun(3, argv.data());
    char *out = nullptr, *err = nullptr;
    size_t a = 0, b = 0;
    capture_end(&c, &out, &a, &err, &b);
    if (status != 0)
        return text_format("a failure that passes now: status %d: %s", status,
                           out);
    /* the archive of another build of vtest: no exact rerun */
    char *other = text_format("%s/rerun-other", record_root);
    port::tree_make(other);
    char *other_path = text_format("%s/run.jsonl", other);
    FILE *g = fopen(other_path, "wb");
    if (!g)
        return text_dup("cannot write the second archive");
    fprintf(
        g,
        "{\"seq\":0,\"kind\":\"run\",\"version\":1,\"suite\":\"check-"
        "accounting\","
        "\"level\":\"-O2\",\"seed\":0,\"argv\":[\"%s\",\"suite\",\"check-"
        "accounting\"],"
        "\"tool_xxh3\":\"0000000000000000\"}\n"
        "{\"seq\":1,\"kind\":\"case\",\"id\":\"first-plain\"}\n"
        "{\"seq\":2,\"kind\":\"result\",\"id\":\"first-plain\",\"outcome\":"
        "\"FAIL\","
        "\"elapsed_ns\":1}\n{\"seq\":3,\"kind\":\"end\",\"complete\":true}\n",
        self.data());
    fclose(g);
    std::array<char *, 3> other_argv = {other, const_cast<char *>("--case"),
                                        const_cast<char *>("first-plain")};
    capture_begin(&c);
    status = run_record_rerun(3, other_argv.data());
    capture_end(&c, &out, &a, &err, &b);
    if (status != 2 || !strstr(out, "not the vtest that made the archive"))
        return text_format("a rerun with another vtest: status %d: %s", status,
                           out);
    /* the checkout moved: the recorded root has no vtest, --root points at one */
    char *moved = text_format("%s/moved", record_root);
    port::tree_make(moved);
    unlink(text_format("%s/vtest", moved));
    if (symlink(self.data(), text_format("%s/vtest", moved)) != 0)
        return text_dup("cannot link the moved vtest");
    char *old_root = text_format("%s/never-existed", record_root);
    char *relocated = text_format("%s/relocated", record_root);
    port::tree_make(relocated);
    FILE *h = fopen(text_format("%s/run.jsonl", relocated), "wb");
    if (!h)
        return text_dup("cannot write the third archive");
    fprintf(
        h,
        "{\"seq\":0,\"kind\":\"run\",\"version\":1,\"suite\":\"check-"
        "accounting\","
        "\"level\":\"-O2\",\"seed\":0,\"argv\":[\"%s/"
        "vtest\",\"suite\",\"check-accounting\",\"-q\"],"
        "\"cwd\":\"%s\",\"tool_xxh3\":\"%s\"}\n"
        "{\"seq\":1,\"kind\":\"case\",\"id\":\"first-plain\"}\n"
        "{\"seq\":2,\"kind\":\"result\",\"id\":\"first-plain\",\"outcome\":"
        "\"FAIL\","
        "\"elapsed_ns\":1}\n{\"seq\":3,\"kind\":\"end\",\"complete\":true}\n",
        old_root, old_root, run_record_tool_digest());
    fclose(h);
    std::array<char *, 3> plain = {relocated, const_cast<char *>("--case"),
                                   const_cast<char *>("first-plain")};
    capture_begin(&c);
    status = run_record_rerun(3, plain.data());
    capture_end(&c, &out, &a, &err, &b);
    if (status != 2)
        return text_format("a rerun in a root that is gone: status %d", status);
    std::array<char *, 5> moved_argv = {relocated, const_cast<char *>("--case"),
                                        const_cast<char *>("first-plain"),
                                        const_cast<char *>("--root"), moved};
    capture_begin(&c);
    status = run_record_rerun(5, moved_argv.data());
    capture_end(&c, &out, &a, &err, &b);
    if (status != 0)
        return text_format("a rerun under --root: status %d: %s", status, out);
    argv[2] = const_cast<char *>(
        "no-such-case"); // const_cast: the archive tools take a mutable argv
    capture_begin(&c);
    status = run_record_rerun(3, argv.data());
    capture_end(&c, &out, &a, &err, &b);
    if (status != 2)
        return text_format("an unknown case: status %d", status);
    struct Cover {
        const char *declared, *stage;
        bool covered;
    };
    static constexpr std::array<Cover, 10> covers = {
        {{.declared = nullptr, .stage = "output", .covered = true},
         {.declared = nullptr, .stage = "exit", .covered = true},
         {.declared = nullptr, .stage = "signal", .covered = false},
         {.declared = nullptr, .stage = "timeout", .covered = false},
         {.declared = nullptr, .stage = "lost", .covered = false},
         {.declared = "output", .stage = "output", .covered = true},
         {.declared = "output", .stage = "signal", .covered = false},
         {.declared = "output", .stage = "link", .covered = false},
         {.declared = "timeout", .stage = "timeout", .covered = true},
         {.declared = "signal", .stage = "signal", .covered = true}}};
    for (const Cover &v : covers)
        if (xfail_covers(v.declared, v.stage) != v.covered)
            return text_format("xfail@%s covering %s: expected %d",
                               text_or_empty(v.declared), v.stage, v.covered);
    if (strcmp(text_or_empty(xfail_stage_named("R1, signal: signal 4")),
               "signal") != 0 ||
        strcmp(text_or_empty(xfail_stage_named("R1, timeout: 10 s")),
               "timeout") != 0 ||
        xfail_stage_named("R1, exit: exit 3, expected 0"))
        return text_format("the stage an xfail's text names is misread");
    return nullptr;
}

/* attachments: bytes kept as files with size and digest; a missing file or an escaping path breaks the archive */
char *judge_attachments()
{
    char *dir = text_format("%s/attach", record_root);
    RunRecord r;
    if (!run_record_open(&r, dir, "attach", "-O2", 0))
        return text_dup("cannot open");
    run_record_case(&r, "a");
    run_record_attach(&r, "a", "actual", "hello\n", 6);
    run_record_result(&r, "a", "FAIL", "output", 1, "differs");
    run_record_end(&r, true);
    RunSummary s;
    if (!run_record_read(dir, &s) || !s.complete || s.attachments != 1)
        return text_format("an archive with an attachment: %s",
                           text_or_empty(s.problem));
    char *file = nullptr;
    for (int i = 1; i < 4 && !file; i++) {
        char *candidate = text_format("%s/files/%d-actual", dir, i);
        if (access(candidate, 0) == 0)
            file = candidate;
    }
    if (!file)
        return text_dup("the attachment was not written");
    unlink(file);
    RunSummary lost;
    if (!run_record_read(dir, &lost) || lost.complete || !lost.problem)
        return text_dup("a deleted attachment went unnoticed");
    return nullptr;
}

/* a restricted input's bytes never reach the archive: no file, an omission reason, the sentinel nowhere */
char *judge_restricted()
{
    char *dir = text_format("%s/restricted", record_root);
    RunRecord r;
    if (!run_record_open(&r, dir, "restricted", "-O2", 0))
        return text_dup("cannot open");
    run_record_case(&r, "a");
    run_record_attach(&r, "a", "expected", "SENTINEL-4711", 13,
                      "/x/work/spec/cxx-spec/a.md");
    run_record_result(&r, "a", "FAIL", "output", 1, "differs");
    run_record_end(&r, true);
    RunSummary s;
    if (!run_record_read(dir, &s) || !s.complete)
        return text_format("an omitted attachment: %s",
                           text_or_empty(s.problem));
    size_t n = 0;
    char *stream = file_text(text_format("%s/run.jsonl", dir), &n);
    if (!stream || !strstr(stream, "restricted input"))
        return text_dup("the omission is not recorded as such");
    char *tree = text_format("grep -rq SENTINEL-4711 '%s'; [ $? -eq 1 ]", dir);
    if (system(tree) != 0)
        return text_dup("the sentinel is in the archive, or the scan failed");
    return nullptr;
}

/* pruning keeps the newest N, the pinned and the active; the summary is Markdown with annotations */
char *judge_prune()
{
    char *root = text_format("%s/prune", record_root);
    system(text_format("rm -rf '%s'", root));
    static constexpr std::array<const char *, 5> names = {
        "old", "pinned", "active", "newer", "newest"};
    for (size_t k = 0; k < names.size(); k++) {
        int i = static_cast<int>(k);
        char *dir = text_format("%s/%s", root, names[k]);
        RunRecord r;
        if (!run_record_open(&r, dir, "p", "-O2", 0))
            return text_dup("cannot open");
        run_record_case(&r, "a");
        if (i == 2) {
            fclose(r.file); /* no end record: still running */
        } else {
            run_record_result(&r, "a", "PASS", nullptr, 1, nullptr);
            run_record_end(&r, true);
        }
        char *t =
            text_format("touch -d '2026-01-0%d' '%s/run.jsonl'", i + 1, dir);
        system(t);
    }
    system(text_format("touch '%s/pinned/pinned'", root));
    std::array<char *, 3> argv = {root, const_cast<char *>("--keep"),
                                  const_cast<char *>("2")};
    Capture c;
    capture_begin(&c);
    int status = run_record_prune(3, argv.data());
    char *out = nullptr, *err = nullptr;
    size_t a = 0, b = 0;
    capture_end(&c, &out, &a, &err, &b);
    if (status != 0 || !strstr(out, "removed") || strstr(out, "pinned") ||
        strstr(out, "active") || strstr(out, "newest") || strstr(out, "/newer"))
        return text_format("prune: status %d: %s", status, out);
    if (access(text_format("%s/old/run.jsonl", root), 0) == 0)
        return text_dup("the oldest archive was not removed");
    for (int i = 1; i < 5; i++)
        if (access(text_format("%s/%s/run.jsonl", root,
                               names[static_cast<size_t>(i)]),
                   0) != 0)
            return text_format("%s was removed", names[static_cast<size_t>(i)]);
    return nullptr;
}

char *judge_summary()
{
    char *dir = record_inner("summary");
    char *md = text_format("%s/summary.md", dir);
    std::array<char *, 3> argv = {dir, const_cast<char *>("--summary"), md};
    Capture c;
    capture_begin(&c);
    int status = run_record_report(3, argv.data());
    char *out = nullptr, *err = nullptr;
    size_t a = 0, b = 0;
    capture_end(&c, &out, &a, &err, &b);
    size_t n = 0;
    char *text = file_text(md, &n);
    if (status != 0 || !text || !strstr(text, "6 cases, 5 passed, 1 failed") ||
        !strstr(out, "::error title=FAIL case-2"))
        return text_format("summary: status %d: %s / %s", status,
                           text_or_empty(text), out);
    return nullptr;
}

char *unsupported_judge(void *, int index)
{
    if (index < 2)
        return unsupported("needs what this host lacks");
    return nullptr;
}

/* a run whose every case is unsupported tested nothing: status 5, not 0; one that passes makes it 0 */
char *judge_unsupported()
{
    for (int cases = 2; cases <= 3; cases++) {
        CheckCases inner;
        inner.suite = "accounting-inner";
        for (int i = 0; i < cases; i++)
            inner.names.push_back(text_format("case-%d", i));
        inner.judge = unsupported_judge;
        Options o;
        o.jobs = 1;
        o.quiet = true;
        Capture c;
        capture_begin(&c);
        int status = check_run(&inner, o);
        char *out = nullptr, *err = nullptr;
        size_t a = 0, b = 0;
        capture_end(&c, &out, &a, &err, &b);
        int want = 0;
        if (cases == 2)
            want = 5;
        if (status != want)
            return text_format("%d cases, 2 unsupported: status %d, not %d",
                               cases, status, want);
    }
    return nullptr;
}

char *judge(void *context, int index)
{
    if (index == 17)
        return judge_unsupported();
    if (index == 16)
        return judge_summary();
    if (index == 15)
        return judge_prune();
    if (index == 14)
        return judge_restricted();
    if (index == 13)
        return judge_attachments();
    if (index == 12)
        return judge_rerun();
    if (index == 11)
        return judge_crash();
    if (index >= 9)
        return judge_junit(index - 9);
    if (index >= 5)
        return judge_record(index - 5);
    if (index == 4)
        return judge_kinds(context, index);
    bool forked = index % 2 == 1;
    if (index < 2)
        return run_inner(forked, true, "2 passed, 1 failed, 3 not run", true);
    return run_inner(forked, false, "5 passed, 1 failed, 0 not run", true);
}

int run_suite(const Host &h, const Options &o)
{
    record_root = text_format("%s/build/vtest-accounting", h.source_root);
    outer.suite = "check-accounting";
    outer.names.push_back(text_dup("first-plain"));
    outer.names.push_back(text_dup("first-forked"));
    outer.names.push_back(text_dup("all-plain"));
    outer.names.push_back(text_dup("all-forked"));
    outer.names.push_back(text_dup("xfail-lost-run"));
    outer.names.push_back(text_dup("record-complete"));
    outer.names.push_back(text_dup("record-end-missing"));
    outer.names.push_back(text_dup("record-interior-missing"));
    outer.names.push_back(text_dup("record-truncated-line"));
    outer.names.push_back(text_dup("junit-complete"));
    outer.names.push_back(text_dup("junit-incomplete"));
    outer.names.push_back(text_dup("worker-crash"));
    outer.names.push_back(text_dup("rerun"));
    outer.names.push_back(text_dup("attachments"));
    outer.names.push_back(text_dup("restricted-input"));
    outer.names.push_back(text_dup("prune"));
    outer.names.push_back(text_dup("summary"));
    outer.names.push_back(text_dup("all-unsupported"));
    outer.judge = judge;
    outer.forked = true;
    return collector_run_cases(&outer, o);
}

Suite accounting_suite = {
    .name = "check-accounting",
    .covers = "src/bin/vtest src/port",
    .about = "check_run: a case -x stopped before is NOT-RUN, not a pass",
    .run = run_suite};
SuiteRegistration accounting_registration(&accounting_suite);

} // namespace

} // namespace vtest_suite
