#include "check.h"
#include "check-internal.h"
#include "cores.h"
#include "run-record.h"
#include <atomic>
#include "port/fault.h"
#include "../v++/in-process.h"
#include "port/clock.h"
#include "port/task.h"
#include <algorithm>
#include <array>
#include <initializer_list>
#include <host/posix.h>
#include "port/fd.h"
#include <stdio.h>
#include <string.h>

namespace vtest_suite
{

char *bytes_of(int fd, size_t *length)
{
    auto end = port::file_seek(fd, 0, SEEK_END);
    size_t n = 0;
    if (end > 0)
        n = static_cast<size_t>(end);
    char *text = static_cast<char *>(malloc(n + 1));
    size_t got = 0;
    while (got < n) {
        auto r = port::file_pread_bytes(fd, text + got, n - got,
                                        static_cast<int64_t>(got));
        if (r <= 0)
            break;
        got += static_cast<size_t>(r);
    }
    text[got] = 0;
    *length = got;
    return text;
}

namespace
{

thread_local int thread_index = -1; /* this thread's place in Pool::active */
Pool *crash_pool = nullptr;

/* the result of case I (start, incident, result) into the archive, once */
void record_verdict(Pool *pool, RunRecord *record, int i)
{
    Verdict &v = pool->verdicts[i];
    if (v.recorded)
        return;
    v.recorded = true;
    const char *id = pool->cases->names[pool->picked[i]];
    if (v.judged || v.worker >= 0)
        run_record_start(record, id, v.worker);
    if (!v.judged) {
        run_record_result(record, id, "NOT-RUN", nullptr, 0,
                          "no verdict: stopped by -x or its worker was lost");
        return;
    }
    if (!v.why) {
        run_record_result(record, id, "PASS", nullptr, 0, nullptr);
        return;
    }
    const char *label = "FAIL";
    const char *why = v.why;
    if (v.outcome)
        label = v.outcome;
    const char *marked = marker_label(&why);
    if (strcmp(marked, "FAIL"))
        label = marked;
    if (v.outcome)
        run_record_incident(record, v.why, v.evidence);
    run_record_result(record, id, label, "judge", 0, why);
}

/* a fatal signal in a suite whose cases run in this process: the case that faulted is CRASH, the cases in flight on other
   threads are ERROR with the same incident, verdicts already committed stay, and the run ends incomplete */
[[noreturn]] void crash_handler(const port::FaultState &state)
{
    progress_suspend();
    int signal = state.signal;
    Pool *pool = crash_pool;
    RunRecord *record = pool->live;
    char *cause = text_format("crashed: signal %d", signal);
    char *evidence = text_format(
        R"j("signal":%d,"address":"0x%llx","pc":"0x%llx","sp":"0x%llx")j",
        signal, static_cast<unsigned long long>(state.address),
        static_cast<unsigned long long>(state.pc),
        static_cast<unsigned long long>(state.sp));
    run_record_incident(record, cause, evidence);
    int incident = record->pending_incident;
    for (size_t t = 0; t < pool->active.size(); t++) {
        int slot = pool->active[t].load();
        if (slot < 0 || pool->verdicts[slot].recorded)
            continue;
        pool->verdicts[slot].recorded = true;
        const char *id = pool->cases->names[pool->picked[slot]];
        run_record_start(record, id, static_cast<int>(t));
        record->pending_incident = incident;
        if (static_cast<int>(t) == thread_index)
            run_record_result(record, id, "CRASH", "judge", 0, cause);
        else
            run_record_result(record, id, "ERROR", "judge", 0,
                              "interrupted by the crash of another case");
    }
    for (int i = 0; i < std::ssize(pool->picked);
         i++) { /* (queued behind the crash: never started) */
        if (pool->verdicts[i].recorded)
            continue;
        pool->verdicts[i].recorded = true;
        run_record_result(record, pool->cases->names[pool->picked[i]],
                          "NOT-RUN", nullptr, 0,
                          "the run ended in a crash before it started");
    }
    run_record_end(record, false);
    port::fault_die(signal);
}

void judge_item(void *arg, size_t)
{
    auto *pool = static_cast<Pool *>(arg);
    /* (the core first, then the case: one that waits for a core holds up no case) */
    const CaseCore core;
    const int slot = pool->next.fetch_add(1, std::memory_order_relaxed);
    if (pool->stop.load(
            std::memory_order_relaxed)) /* -x: a case failed already */
        return;
    if (thread_index < 0)
        thread_index =
            pool->threads.fetch_add(1) % static_cast<int>(pool->active.size());
    if (pool->live)
        pool->active[static_cast<size_t>(thread_index)].store(slot);
    double began = port::clock_seconds();
    pool->verdicts[slot].why =
        pool->cases->judge(pool->cases->context, pool->picked[slot]);
    pool->verdicts[slot].milliseconds = (port::clock_seconds() - began) * 1e3;
    pool->verdicts[slot].judged = true;
    if (pool->live) {
        while (pool->live_lock.test_and_set(std::memory_order_acquire)) {
        }
        record_verdict(pool, pool->live, slot);
        pool->live_lock.clear(std::memory_order_release);
        pool->active[static_cast<size_t>(thread_index)].store(-1);
    }
    if (pool->verdicts[slot].why && pool->first &&
        verdict_is_failure(pool->verdicts[slot].why) &&
        pool_failure_reached(pool))
        pool->stop.store(true, std::memory_order_relaxed);
}

bool matches(const Options &o, const char *name)
{
    return case_selected(o, name);
}

} // namespace

bool verdict_is_failure(const char *why)
{
    return why && strncmp(why, unsupported_marker, strlen(unsupported_marker));
}

bool pool_failure_reached(Pool *pool)
{
    return pool->failures.fetch_add(1) + 1 >= pool->max_failures;
}

const char *marker_label(const char **why)
{
    if (!strncmp(*why, unsupported_marker, strlen(unsupported_marker))) {
        *why += strlen(unsupported_marker);
        return "UNSUPPORTED";
    }
    if (!strncmp(*why, error_marker, strlen(error_marker))) {
        *why += strlen(error_marker);
        return "ERROR";
    }
    return "FAIL";
}

char *error(const char *why)
{
    return text_format("%s%s", error_marker, why);
}

char *unsupported(const char *why)
{
    return text_format("%s%s", unsupported_marker, why);
}

void cases_drop_needing(CheckCases *cases, const char *dir, const char *needle)
{
    int kept = 0;

    for (int i = 0; i < std::ssize(cases->names); i++) {
        char *path = text_format("%s/%s", dir, cases->names[i]);
        size_t length = 0;
        char *text = file_text(path, &length);

        if (text && strstr(text, needle))
            cases->skipped.push_back(text_format(
                "%s: needs %s, not on this host", cases->names[i], needle));
        else
            cases->names[kept++] = cases->names[i];
    }
    cases->names.resize(static_cast<size_t>(kept));
}

int check_run(CheckCases *cases, const Options &o)
{
    double t0 = port::clock_seconds();
    Pool pool = {};
    pool.cases = cases;
    pool.first = o.first;
    pool.max_failures = o.max_failures;
    pool.isolate =
        o.isolate ||
        !strcmp(o.compiler, "process"); /* a fresh worker for each case */
    pool.journal_dir = o.out_directory;
    if (o.replay) {
        size_t len = 0;
        char *text = file_text(o.replay, &len);
        if (!text) {
            fprintf(stderr, "%s: cannot read replay file %s\n", cases->suite,
                    o.replay);
            return 2;
        }
        for (char *rest = text, *line = nullptr;
             (line = strsep(&rest, "\n"));) {
            size_t n = strlen(line);
            while (n && (line[n - 1] == '\r' || line[n - 1] == ' '))
                line[--n] = 0;
            if (!*line)
                continue;
            for (int i = 0; i < std::ssize(cases->names); i++) {
                if (!strcmp(cases->names[i], line)) {
                    if (o.list)
                        printf("%s\n", cases->names[i]);
                    pool.picked.push_back(i);
                    pool.verdicts.emplace_back();
                    break;
                }
            }
        }
        free(text);
    } else {
        for (int i = 0; i < std::ssize(cases->names); i++) {
            if (!matches(o, cases->names[i]))
                continue;
            if (o.list)
                printf("%s\n", cases->names[i]);
            pool.picked.push_back(i);
            pool.verdicts.emplace_back();
        }
    }
    if (o.list) {
        if (o.why)
            for (int i = 0; i < std::ssize(cases->skipped); i++)
                printf("dropped %s\n", cases->skipped[i]);
        fprintf(stderr, "%s: %d collected, %d dropped\n", cases->suite,
                static_cast<int>(pool.picked.size()),
                static_cast<int>(cases->skipped.size()));
        if (pool.picked.empty())
            return exit_nothing_run;
        return 0;
    }
    if (pool.picked.empty()) {
        fprintf(stderr, "%s: no case collected (%d dropped)\n", cases->suite,
                static_cast<int>(cases->skipped.size()));
        return exit_nothing_run;
    }
    int width =
        std::max(1, std::min(o.jobs, static_cast<int>(pool.picked.size())));
    if (o.replay)
        width = 1;
    if (!o.replay && o.order == Options::Order::Seed &&
        std::ssize(pool.picked) > 1) {
        uint64_t s = o.seed;
        if (s == 0)
            s = 0x9e3779b97f4a7c15ULL;
        for (int i = static_cast<int>(pool.picked.size()) - 1; i > 0; i--) {
            s ^= s << 13;
            s ^= s >> 7;
            s ^= s << 17;
            int j = static_cast<int>(s % static_cast<uint64_t>(i + 1));
            std::swap(pool.picked[i], pool.picked[j]);
        }
    }
    RunRecord record;
    if (o.record) {
        if (!run_record_open(&record, o.record, cases->suite, o.level,
                             o.seed)) {
            fprintf(stderr, "%s: cannot write %s/run.jsonl\n", cases->suite,
                    o.record);
            return 2;
        }
        for (int i = 0; i < std::ssize(pool.picked); i++)
            run_record_case(&record, cases->names[pool.picked[i]]);
        fflush(record.file); /* the selection is on disk before anything runs */
    }
    pool.deadline_override = o.case_deadline_milliseconds;
    port::task_budget_set(width);
    if (cases->forked) {
        /* children are forked from the main thread only: the pool is not used */
        run_forked(&pool, width);
    } else {
        if (o.record) {
            for (auto &a : pool.active)
                a.store(-1);
            pool.live = &record;
            crash_pool = &pool;
            port::fault_handlers_install(port::FaultCrashes, crash_handler,
                                         {.stay_unmasked = true});
        }
        port::task_parallel_for(pool.picked.size(), width, judge_item, &pool,
                                0);
        if (o.record) {
            port::fault_handlers_default(port::FaultCrashes);
            pool.live = nullptr;
        }
    }
    int failed = 0, not_run = 0, skipped = 0;
    common::vector<char *> selected, failed_now, passed_now, skipped_now;
    for (int i = 0; i < std::ssize(pool.picked); i++) {
        const char *why = pool.verdicts[i].why;
        record_verdict(&pool, &record, i);
        if (!pool.verdicts[i].judged) {
            not_run++; /* -x stopped before it, or its worker was lost; an earlier failure stays recorded */
            continue;
        }
        selected.push_back(cases->names[pool.picked[i]]);
        if (!why) {
            passed_now.push_back(cases->names[pool.picked[i]]);
            continue;
        }
        if (!verdict_is_failure(why)) {
            skipped_now.push_back(cases->names[pool.picked[i]]);
            skipped++;
            /* UNSUPPORTED: a skip, as pytest's, not a failure */
        } else {
            failed++;
            failed_now.push_back(cases->names[pool.picked[i]]);
        }
        if (!o.quiet) {
            const char *label = marker_label(&why);
            printf("%s %s\n    %s\n", label, cases->names[pool.picked[i]], why);
        }
    }
    /* -r LETTERS: pytest's short summary (f failed, s skipped, p passed, a all but passed, A all) */
    if (o.report) {
        bool all = strchr(o.report, 'A') != nullptr;
        bool others = strchr(o.report, 'a') != nullptr;
        if (all || others || strchr(o.report, 'f'))
            for (char *n : failed_now)
                printf("FAILED %s\n", n);
        if (all || others || strchr(o.report, 's'))
            for (char *n : skipped_now)
                printf("SKIPPED %s\n", n);
        if (all || strchr(o.report, 'p'))
            for (char *n : passed_now)
                printf("PASSED %s\n", n);
    }
    if (o.durations >= 0) {
        common::vector<int> order;
        for (int i = 0; i < std::ssize(pool.picked); i++)
            if (pool.verdicts[i].judged)
                order.push_back(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            return pool.verdicts[a].milliseconds >
                   pool.verdicts[b].milliseconds;
        });
        int shown = static_cast<int>(order.size());
        if (o.durations > 0 && o.durations < shown)
            shown = o.durations;
        if (shown)
            printf("slowest %d durations\n", shown);
        for (int i = 0; i < shown; i++)
            printf("%9.2fs %s\n", pool.verdicts[order[i]].milliseconds / 1e3,
                   cases->names[pool.picked[order[i]]]);
    }
    failures_record(o, selected, failed_now);
    progress_finish();
    std::array<char, 40> skipped_text = {};
    if (skipped)
        snprintf(skipped_text.data(), skipped_text.size(), ", %d skipped",
                 skipped);
    printf("%s: %d passed, %d failed%s, %d not run, %d dropped  (%.2f s)\n",
           cases->suite,
           static_cast<int>(pool.picked.size()) - failed - not_run - skipped,
           failed, skipped_text.data(), not_run,
           static_cast<int>(cases->skipped.size()), port::clock_seconds() - t0);
    bool archived = run_record_end(&record, true);
    /* every case skipped itself: nothing was tested, as when none was collected */
    if (archived && skipped == std::ssize(pool.picked)) {
        fprintf(stderr, "%s: every selected case is unsupported here\n",
                cases->suite);
        return exit_nothing_run;
    }
    return failed != 0 || not_run != 0 || !archived;
}

void capture_begin(Capture *c)
{
    fflush(nullptr);
    c->out_fd =
        port::file_temporary("stdout", c->out_path.data(), c->out_path.size());
    c->err_fd =
        port::file_temporary("stderr", c->err_path.data(), c->err_path.size());
    c->saved_out = dup(1);
    c->saved_err = dup(2);
    dup2(c->out_fd, 1);
    dup2(c->err_fd, 2);
}

void capture_end(Capture *c, char **out, size_t *out_length, char **err,
                 size_t *err_length)
{
    fflush(nullptr);
    dup2(c->saved_out, 1);
    dup2(c->saved_err, 2);
    close(c->saved_out);
    close(c->saved_err);
    *out = bytes_of(c->out_fd, out_length);
    *err = bytes_of(c->err_fd, err_length);
    port::file_temporary_close(c->out_fd, c->out_path.data());
    port::file_temporary_close(c->err_fd, c->err_path.data());
}

int compile_capture(const char *cwd, char **argv, int argc, char **err,
                    char **out, const char *name)
{
    /* the diagnostics and the output go to two scratch files a thread keeps from one compile to the next (a create,
       an unlink and a close each, twice, were a tenth of a small compile), emptied here */
    static thread_local int scratch_err = -1, scratch_out = -1;
    if (scratch_err < 0) {
        std::array<char, 4096> path = {};
        scratch_err =
            port::file_temporary("diagnostics", path.data(), path.size());
        scratch_out = port::file_temporary("output", path.data(), path.size());
    }
    int errfd = scratch_err, outfd = scratch_out;
    for (int fd : {errfd, outfd}) {
        if (ftruncate(fd, 0) == 0)
            port::file_seek(fd, 0, SEEK_SET);
    }
    std::array<char *, 64> av{};
    int n = 0;
    av[static_cast<size_t>(n++)] = const_cast<char *>(name);
    for (int i = 0; i < argc && n < 62; i++)
        av[static_cast<size_t>(n++)] = argv[i];
    int status = vxx::words_run(
        n, av.data(), {.directory = cwd, .output = outfd, .error = errfd});
    size_t length = 0;
    *err = bytes_of(errfd, &length);
    char *text = bytes_of(outfd, &length);
    if (out)
        *out = text;
    else
        free(text);
    return status;
}

namespace
{

void files_walk(const char *root, const char *relative,
                const char *const *suffixes, int suffix_count,
                common::vector<char *> *out)
{
    char *dir = text_dup(root);
    if (relative[0]) {
        free(dir);
        dir = text_format("%s/%s", root, relative);
    }
    port::DirList entries(dir);
    if (entries) {
        while (const char *name = entries.next()) {
            if (name[0] == '.')
                continue;
            char *rel = text_dup(name);
            if (relative[0]) {
                free(rel);
                rel = text_format("%s/%s", relative, name);
            }
            char *full = text_format("%s/%s", root, rel);
            struct stat st = {};
            if (!stat(full, &st) && S_ISDIR(st.st_mode))
                files_walk(root, rel, suffixes, suffix_count, out);
            else {
                size_t length = strlen(rel);
                for (int s = 0; s < suffix_count; s++) {
                    size_t sl = strlen(suffixes[s]);
                    if (length >= sl &&
                        !strcmp(rel + length - sl, suffixes[s])) {
                        out->push_back(text_dup(rel));
                        break;
                    }
                }
            }
            free(full);
            free(rel);
        }
    }
    free(dir);
}

bool path_less(const char *a, const char *b)
{
    return strcmp(a, b) < 0;
}

} // namespace

void files_below(const char *dir, const char *const *suffixes, int suffix_count,
                 common::vector<char *> *out)
{
    int first = static_cast<int>(out->size());
    files_walk(dir, "", suffixes, suffix_count, out);
    std::sort(out->data() + first, out->end(), path_less);
}

/* the text of function NAME in the assembly: after its label up to its .size line; null when missing */
char *asm_function_body(const char *assembly, const char *name)
{
    char *label = text_format("\n%s:", name);
    const char *at = strstr(assembly, label);
    free(label);
    if (!at)
        return nullptr;
    const char *start = strchr(at + 1, '\n');
    if (!start)
        return nullptr;
    start++;
    const char *end = nullptr;
    for (const char *line = start; *line;) {
        const char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (!strncmp(p, ".size", 5) && (p[5] == ' ' || p[5] == '\t')) {
            p += 5;
            while (*p == ' ' || *p == '\t')
                p++;
            size_t n = strlen(name);
            if (!strncmp(p, name, n)) {
                const char *q = p + n;
                while (*q == ' ' || *q == '\t')
                    q++;
                if (*q == ',') {
                    end = line;
                    break;
                }
            }
        }
        const char *next = strchr(line, '\n');
        if (!next)
            break;
        line = next + 1;
    }
    if (!end)
        return nullptr;
    auto length = static_cast<size_t>(end - start);
    char *copy = static_cast<char *>(malloc(length + 1));
    memcpy(copy, start, length);
    copy[length] = 0;
    return copy;
}

} // namespace vtest_suite
