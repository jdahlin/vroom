#include "msvc-run.h"
#include "collect.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

bool program_selectable(const char *source)
{
    const std::array<const char *, 7> excluded = {
        "__FILE__",   "assert",     "cxx-run-units", "source_location",
        "arm_neon.h", "arm_acle.h", "arm_sve.h"};
    bool selectable = true;
    for (const char *key : excluded)
        selectable &= !strstr(source, key);
    return selectable;
}

/* whether the Windows target has what the program needs (cxx-run-requires) */
bool target_meets(const char *source)
{
    char *needs = directive_text(source, "cxx-run-requires");
    if (!needs)
        return true;
    if (!strncmp(needs, "cpu=", 4))
        return !strcmp(needs + 4, "x86_64");
    if (!strncmp(needs, "os=", 3))
        return !strcmp(needs + 3, "windows");
    return strcmp(needs, "os!=windows") != 0;
}

struct Program {
    char *stem = nullptr;
    char *directory = nullptr; /* below the source root */
};

/* DIRECTORY's programs the job can run, those of the names in SHADOW left out */
void programs_add(const char *root, const char *directory,
                  const common::vector<char *> &shadow,
                  common::vector<Program> *out)
{
    char **names = nullptr;
    int n =
        directory_names(text_format("%s/%s", root, directory), ".cpp", &names);
    for (int i = 0; i < n; i++) {
        bool shadowed = false;
        for (int k = 0; k < std::ssize(shadow); k++)
            shadowed |= !strcmp(shadow[k], names[i]);
        char *source = file_text(
            text_format("%s/%s/%s", root, directory, names[i]), nullptr);
        if (shadowed || !source || !program_selectable(source) ||
            !target_meets(source))
            continue;
        Program &p = out->emplace_back();
        p.stem = text_dup(names[i]);
        *strrchr(p.stem, '.') = 0;
        p.directory = text_dup(directory);
    }
}

} // namespace

MsvcSelection msvc_run_select(const char *root, int count)
{
    /* as the cxx-run suite: a program of run-msvc (the Microsoft ABI's values)
       in place of run's of the same name */
    char **twins = nullptr;
    int n = directory_names(text_format("%s/src/test/cxx/run-msvc", root),
                            ".cpp", &twins);
    common::vector<char *> shadow;
    for (int i = 0; i < n; i++)
        shadow.push_back(twins[i]);
    common::vector<Program> kept;
    programs_add(root, "src/test/cxx/run-msvc", {}, &kept);
    programs_add(root, "src/test/cxx/run", shadow, &kept);
    int step = std::max(1, static_cast<int>(kept.size()) / std::max(count, 1));
    MsvcSelection s = {.sources = text_dup(""), .expected = text_dup("")};
    for (int i = 0; i < std::ssize(kept); i += step) {
        const Program &p = kept[i];
        char *path = text_format("%s/%s.cpp", p.directory, p.stem);
        char *source = file_text(text_format("%s/%s", root, path), nullptr);
        common::vector<char *> flags;
        run_flag_words(source, path, &flags);
        s.sources = text_format("%s%s %s", s.sources, p.stem, path);
        for (int f = 0; f < std::ssize(flags); f++)
            s.sources = text_format("%s %s", s.sources, flags[f]);
        s.sources = text_format("%s\n", s.sources);
        Expectation e;
        expectation_read(
            text_format("%s/%s/%s.expect", root, p.directory, p.stem), &e);
        s.expected = text_format("%s%s %d\n", s.expected, p.stem, e.exit_code);
        s.count++;
    }
    return s;
}

int msvc_run_judge(const char *results, char **report)
{
    const std::array<const char *, 5> failures = {"FAIL", "LINK", "COMPILE",
                                                  "CRASH", "EMPTY"};
    int pass = 0, failed = 0;
    char *out = text_dup("");
    char *copy = text_dup(results);
    for (char *rest = copy, *line = nullptr; (line = strsep(&rest, "\n"));) {
        size_t word = strcspn(line, " \t\r");
        if (word == 4 && !strncmp(line, "PASS", word))
            pass++;
        for (const char *failure : failures) {
            if (word != strlen(failure) || strncmp(line, failure, word) != 0)
                continue;
            out = text_format("%s%s\n", out, line);
            failed++;
        }
    }
    *report = text_format("%smsvc-run-tests: %d pass, %d failed\n", out, pass,
                          failed);
    /* (no result at all: the job ran nothing) */
    if (failed || !pass)
        return 1;
    return 0;
}

static bool text_write(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (!f)
        return false;
    const bool written = fputs(text, f) >= 0;
    return !fclose(f) && written;
}

int msvc_run_main(int argc, char **argv)
{
    const char *usage =
        "usage: vtest --msvc-run emit TGZ [-n N] | judge RESULTS\n";
    if (argc < 4) {
        fputs(usage, stderr);
        return 2;
    }
    if (!strcmp(argv[2], "emit")) {
        int count = 100;
        for (int i = 4; i + 1 < argc; i++)
            if (!strcmp(argv[i], "-n"))
                count = atoi(argv[i + 1]);
        MsvcSelection s = msvc_run_select(".", count);
        char *directory = text_format("%s.dir", argv[3]);
        if (system(text_format("rm -rf '%s' && mkdir -p '%s'", directory,
                               directory)))
            return 1;
        if (!text_write(text_format("%s/sources.txt", directory), s.sources) ||
            !text_write(text_format("%s/expected.txt", directory), s.expected))
            return 1;
        if (system(text_format(
                "tar -czf '%s' -C '%s' sources.txt expected.txt && rm -rf '%s'",
                argv[3], directory, directory)))
            return 1;
        printf("%d sources selected\n", s.count);
        return 0;
    }
    if (!strcmp(argv[2], "judge")) {
        size_t length = 0;
        char *results = file_text(argv[3], &length);
        if (!results) {
            fprintf(stderr, "vtest msvc-run: cannot read %s\n", argv[3]);
            return 2;
        }
        char *report = nullptr;
        int status = msvc_run_judge(results, &report);
        fputs(report, stdout);
        return status;
    }
    fputs(usage, stderr);
    return 2;
}

} // namespace vtest_suite
