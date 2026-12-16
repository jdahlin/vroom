#include "check.h"
#include "check-internal.h"
#include <atomic>
#include "driver/driver.h"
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

void judge_item(void *arg, size_t i)
{
    auto *pool = static_cast<Pool *>(arg);
    int slot = static_cast<int>(i);
    if (pool->stop.load(
            std::memory_order_relaxed)) /* -x: a case failed already */
        return;
    pool->verdicts[slot].why =
        pool->cases->judge(pool->cases->context, pool->picked[slot]);
    if (pool->verdicts[slot].why && pool->first)
        pool->stop.store(true, std::memory_order_relaxed);
}

bool matches(const Options &o, const char *name)
{
    return case_selected(o, name);
}

} // namespace

void cases_drop_needing(CheckCases *cases, const char *dir, const char *needle)
{
    int kept = 0;

    for (int i = 0; i < cases->names.n; i++) {
        char *path = text_format("%s/%s", dir, cases->names[i]);
        size_t length = 0;
        char *text = file_text(path, &length);

        if (text && strstr(text, needle))
            cases->skipped.add() = text_format("%s: needs %s, not on this host",
                                               cases->names[i], needle);
        else
            cases->names[kept++] = cases->names[i];
    }
    cases->names.n = kept;
}

int check_run(CheckCases *cases, const Options &o)
{
    double t0 = port::clock_seconds();
    Pool pool = {};
    pool.cases = cases;
    pool.first = o.first;
    pool.isolate = o.isolate;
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
            for (int i = 0; i < cases->names.n; i++) {
                if (!strcmp(cases->names[i], line)) {
                    if (o.list)
                        printf("%s\n", cases->names[i]);
                    pool.picked.add() = i;
                    pool.verdicts.add();
                    break;
                }
            }
        }
        free(text);
    } else {
        for (int i = 0; i < cases->names.n; i++) {
            if (!matches(o, cases->names[i]))
                continue;
            if (o.list)
                printf("%s\n", cases->names[i]);
            pool.picked.add() = i;
            pool.verdicts.add();
        }
    }
    if (o.list) {
        if (o.why)
            for (int i = 0; i < cases->skipped.n; i++)
                printf("dropped %s\n", cases->skipped[i]);
        fprintf(stderr, "%s: %d collected, %d dropped\n", cases->suite,
                pool.picked.n, cases->skipped.n);
        return 0;
    }
    if (!pool.picked.n) {
        fprintf(stderr, "%s: no case collected (%d dropped)\n", cases->suite,
                cases->skipped.n);
        return 2;
    }
    int width = std::max(1, std::min(o.jobs, pool.picked.n));
    if (o.replay)
        width = 1;
    if (!o.replay && o.order == Options::Order::Seed && pool.picked.n > 1) {
        uint64_t s = o.seed;
        if (s == 0)
            s = 0x9e3779b97f4a7c15ULL;
        for (int i = pool.picked.n - 1; i > 0; i--) {
            s ^= s << 13;
            s ^= s >> 7;
            s ^= s << 17;
            int j = static_cast<int>(s % static_cast<uint64_t>(i + 1));
            std::swap(pool.picked[i], pool.picked[j]);
        }
    }
    port::task_budget_set(width);
    if (cases->forked) {
        /* children are forked from the main thread only: the pool is not used */
        run_forked(&pool, width);
    } else
        port::task_parallel_for(static_cast<size_t>(pool.picked.n), width,
                                judge_item, &pool, 0);
    int failed = 0;
    Array<char *> selected, failed_now;
    for (int i = 0; i < pool.picked.n; i++) {
        const char *why = pool.verdicts[i].why;
        selected.add() = cases->names[pool.picked[i]];
        if (!why)
            continue;
        failed++;
        failed_now.add() = cases->names[pool.picked[i]];
        if (!o.quiet)
            printf("FAIL %s\n    %s\n", cases->names[pool.picked[i]], why);
    }
    failures_record(o, selected, failed_now);
    printf("%s: %d passed, %d failed, %d dropped  (%.2f s)\n", cases->suite,
           pool.picked.n - failed, failed, cases->skipped.n,
           port::clock_seconds() - t0);
    return failed != 0;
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
                    char **out)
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
    av[static_cast<size_t>(n++)] = const_cast<char *>("v++");
    for (int i = 0; i < argc && n < 62; i++)
        av[static_cast<size_t>(n++)] = argv[i];
    driver::Environment e = {
        .cwd = cwd, .outfd = outfd, .errfd = errfd, .direct_output = true};
    int status = driver::job_run(n, av.data(), &e);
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
                Array<char *> *out)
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
                        out->add() = text_dup(rel);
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
                 Array<char *> *out)
{
    int first = out->n;
    files_walk(dir, "", suffixes, suffix_count, out);
    std::sort(out->v + first, out->v + out->n, path_less);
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
