/*
 * vtest --check syntax-conformance: the C++ syntax tree against the grammar the views are generated
 * from (vtest --check syntax-conformance before it).
 *
 *   vtest --check syntax-conformance [-j N] [--suites]
 *
 * Runs `v++ -x c++ -fsyntax-only -fcxx-dump=syntax-conformance` on every C++ file of src/test/cxx
 * (and, with --suites, clang's test/CXX, SemaCXX and SemaTemplate from work/testsuites/llvm and the
 * copies of them here) and
 * fails on any child node its parent's productions do not allow, or a list nested in a list of
 * its kind: the generated accessors (syntax-views.inc, vtest --gen syntax-views) read the
 * tree as the grammar has it.  A difference is either the parser's (fix it) or a choice of the
 * parser the generator lists in KNOWN_CHILDREN, ALWAYS_NODE or NOT_LISTS.  --suites needs
 * work/testsuites/llvm: it is a requirement of the run, not a skip.
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include <host/posix.h>
#include "port/sync.h"
#include "port/fd.h"
#include "port/task.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Row {
    char *key = nullptr; /* "A B C" */
    char *first = nullptr;
};

struct Job {
    char *path = nullptr;
    common::vector<Row> rows;
};

struct Settings {
    char *vxx = nullptr;
    common::vector<Job> *jobs = nullptr;
};

Settings settings;

void run_vxx(void *, size_t index)
{
    Job &job = (*settings.jobs)[static_cast<int>(index)];
    char *command =
        vtest_suite::text_format("exec '%s' -x c++ -std=c++20 -fsyntax-only "
                                 "-fcxx-dump=syntax-conformance '%s' "
                                 "2>/dev/null",
                                 settings.vxx, job.path);
    char *out = vtest_suite::command_output(command);
    free(command);
    if (!out)
        return;
    for (char *rest = out, *line = nullptr; (line = strsep(&rest, "\n"));) {
        std::array<char *, 5> words = {};
        size_t count = 0;
        for (char *w = line; count < words.size();) {
            while (*w && is_space(*w))
                w++;
            if (!*w)
                break;
            words[count++] = w;
            while (*w && !is_space(*w))
                w++;
            if (!*w)
                break;
            *w++ = 0;
        }
        if (count != 4)
            continue;
        Row &r = job.rows.emplace_back();
        r.key =
            vtest_suite::text_format("%s %s %s", words[0], words[1], words[2]);
        r.first = vtest_suite::text_dup(words[3]);
    }
    free(out);
}

/* every .cpp below DIR */
void walk_cpp(const char *dir, common::vector<char *> *out)
{
    port::DirList entries(dir);
    if (!entries)
        return;
    while (const char *name = entries.next()) {
        if (name[0] == '.')
            continue;
        char *path = vtest_suite::text_format("%s/%s", dir, name);
        struct stat st = {};
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
            walk_cpp(path, out);
        else if (ends_with(path, ".cpp"))
            out->push_back(path);
    }
}

bool string_less(char *a, char *b)
{
    return strcmp(a, b) < 0;
}

struct Count {
    char *key = nullptr;
    char *first = nullptr;
    int n = 0;
};

bool count_more(const Count &a, const Count &b)
{
    return a.n > b.n;
}

int run_conformance(Context &c)
{
    char *root = realpath(c.root, nullptr);
    const char *bin = getenv("VCC_BIN");
    char *vxx = nullptr;
    if (bin)
        vxx = vtest_suite::text_format("%s/v++", bin);
    else
        vxx = vtest_suite::text_format("%s/build/linux/src/v++", root);
    if (access(vxx, X_OK) != 0)
        vxx = vtest_suite::text_format("%s/build/src/v++", root);
    if (access(vxx, X_OK) != 0) {
        fprintf(stderr,
                "check syntax-conformance: no %s (build the v++ target)\n",
                vxx);
        return 1;
    }
    settings.vxx = vxx;
    bool suites = false;
    for (int i = 0; i < std::ssize(c.files); i++)
        suites = suites || !strcmp(c.files[i], "--suites");
    common::vector<char *> files;
    char *own = vtest_suite::text_format("%s/src/test/cxx", root);
    common::vector<char *> ours;
    walk_cpp(own, &ours);
    /* (cxx/sema2/clang and cxx/parse/clang: marked copies of clang's tests, ill-formed ones too) */
    for (char *file : ours)
        if (suites || !strstr(file + strlen(own), "/clang/"))
            files.push_back(file);
    if (suites) {
        static constexpr std::array<const char *, 3> dirs = {"CXX", "SemaCXX",
                                                             "SemaTemplate"};
        for (const char *d : dirs) {
            char *dir = vtest_suite::text_format(
                "%s/work/testsuites/llvm/clang/test/%s", root, d);
            if (access(dir, 0) != 0) {
                c.print("cxx-syntax-conformance: --suites needs %s "
                        "(src/scripts/fetch-testsuites.sh llvm)",
                        dir);
                return 1;
            }
            walk_cpp(dir, &files);
        }
    }
    std::sort(files.begin(), files.end(), string_less);
    common::vector<Job> jobs;
    for (int i = 0; i < std::ssize(files); i++)
        jobs.emplace_back().path = files[i];
    settings.jobs = &jobs;
    int width = c.jobs;
    if (width <= 0)
        width = static_cast<int>(port::online_cpus());
    port::task_budget_set(width);
    port::task_parallel_for(jobs.size(), width, run_vxx, nullptr, 0);
    common::vector<Count> counts;
    int total = 0;
    for (int i = 0; i < std::ssize(jobs); i++) {
        for (int k = 0; k < std::ssize(jobs[i].rows); k++) {
            const Row &r = jobs[i].rows[k];
            total++;
            bool found = false;
            for (int m = 0; m < std::ssize(counts) && !found; m++) {
                if (!strcmp(counts[m].key, r.key)) {
                    counts[m].n++;
                    found = true;
                }
            }
            if (!found) {
                Count &n = counts.emplace_back();
                n.key = r.key;
                n.first = r.first;
                n.n = 1;
            }
        }
    }
    for (int i = 1; i < std::ssize(counts);
         i++) { /* a stable insertion sort: most_common's order */
        Count moving = counts[i];
        int k = i;
        while (k > 0 && count_more(moving, counts[k - 1])) {
            counts[k] = counts[k - 1];
            k--;
        }
        counts[k] = moving;
    }
    for (int i = 0; i < std::ssize(counts); i++)
        c.print("%6d %s  (first at %s)", counts[i].n, counts[i].key,
                counts[i].first);
    c.print("cxx-syntax-conformance: %d files, %d nodes not as the grammar has "
            "them",
            static_cast<int>(files.size()), total);
    return verdict(!counts.empty());
}

Check syntax_conformance = {
    .name = "syntax-conformance",
    .about = "the C++ syntax tree against the grammar of the generated views",
    .run = run_conformance,
    .in_all = false};
CheckRegistration syntax_conformance_registration(&syntax_conformance);

} // namespace

} // namespace vtest_check
