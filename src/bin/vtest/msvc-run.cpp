#include "msvc-run.h"
#include "collect.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

/* the text of the first "cxx-run-flags:" line of a program, up to a '*' or the line's end: its words */
void run_flags_of(const char *source, Array<char *> *words)
{
    const char *at = strstr(source, "cxx-run-flags:");
    if (!at)
        return;
    at += strlen("cxx-run-flags:");
    size_t n = 0;
    while (at[n] && at[n] != '*' && at[n] != '\n')
        n++;
    char *copy = text_format("%.*s", static_cast<int>(n), at);
    for (char *rest = copy, *w = nullptr; (w = strsep(&rest, " \t\r\v\f"));)
        if (*w)
            words->add() = text_dup(w);
}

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

struct KnownRow {
    char *name = nullptr;
    char *kind = nullptr;
    char *result = nullptr;
};

void known_read(const char *path, Array<KnownRow> *rows)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return;
    for (char *rest = text, *line = nullptr; (line = strsep(&rest, "\n"));) {
        if (!*line || *line == '#')
            continue;
        std::array<char *, 4> fields = {};
        size_t n = 0;
        char *cursor = line;
        while (n < fields.size()) {
            fields[n++] = cursor;
            char *tab = strchr(cursor, '\t');
            if (!tab)
                break;
            *tab = 0;
            cursor = tab + 1;
        }
        if (n != fields.size())
            continue;
        KnownRow &r = rows->add();
        r.name = text_dup(fields[0]);
        r.kind = text_dup(fields[1]);
        r.result = text_dup(fields[2]);
    }
}

/* the whitespace-separated words of LINE, and the text after the first two joined by single blanks */
void words_of(const char *line, Array<char *> *words)
{
    char *copy = text_dup(line);
    for (char *rest = copy, *w = nullptr; (w = strsep(&rest, " \t\r\v\f"));)
        if (*w)
            words->add() = w;
}

bool starts_with_any(const char *line,
                     const std::array<const char *, 6> &prefixes)
{
    bool found = false;
    for (const char *prefix : prefixes)
        found |= !strncmp(line, prefix, strlen(prefix));
    return found;
}

} // namespace

char *msvc_run_select(const char *root, int count, int *selected)
{
    char *dir = text_format("%s/src/test/cxx/run", root);
    char **names = nullptr;
    int n = directory_names(dir, ".cpp", &names);
    Array<char *> kept;
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        if (source && program_selectable(source))
            kept.add() = names[i];
    }
    int step = std::max(1, kept.n / std::max(count, 1));
    char *lines = text_dup("");
    *selected = 0;
    for (int i = 0; i < kept.n; i += step) {
        char *path = text_format("%s/%s", dir, kept[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        Array<char *> flags;
        run_flags_of(source, &flags);
        char *stem = text_dup(kept[i]);
        *strrchr(stem, '.') = 0;
        /* (the line ends in a blank after the path when there are no flags: the Python's did) */
        char *line = text_format("%s src/test/cxx/run/%s ", stem, kept[i]);
        for (int f = 0; f < flags.n; f++) {
            if (f)
                line = text_format("%s ", line);
            line = text_format("%s%s", line, flags[f]);
        }
        lines = text_format("%s%s\n", lines, line);
        (*selected)++;
    }
    return lines;
}

int msvc_run_judge(const char *known_path, const char *results, char **report)
{
    Array<KnownRow> all;
    known_read(known_path, &all);
    Array<KnownRow> known;
    for (int i = 0; i < all.n; i++)
        if (!strcmp(all[i].kind, "gap") || !strcmp(all[i].kind, "cioracle"))
            known.add() = all[i];
    const std::array<const char *, 6> stages = {"PASS",    "FAIL",  "LINK",
                                                "COMPILE", "CRASH", "EMPTY"};
    int unexpected = 0, oracle_count = 0, gap_count = 0, skipped = 0;
    int line_count = 0;
    int pass = 0;
    char *out = text_dup("");
    char *copy = text_dup(results);
    for (char *rest = copy, *raw = nullptr; (raw = strsep(&rest, "\n"));) {
        if (!strncmp(raw, "SKIP", 4))
            skipped++;
        if (!starts_with_any(raw, stages))
            continue;
        Array<char *> words;
        words_of(raw, &words);
        if (words.n < 2)
            continue;
        line_count++;
        char *line = text_dup(raw);
        for (size_t k = strlen(line); k && strchr(" \t\r\v\f", line[k - 1]);)
            line[--k] = 0;
        const char *name = words[1];
        char *result = text_dup("");
        for (int w = 2; w < words.n; w++) {
            if (w > 2)
                result = text_format("%s ", result);
            result = text_format("%s%s", result, words[w]);
        }
        const KnownRow *row = nullptr;
        for (int i = 0; i < known.n; i++)
            if (!strcmp(known[i].name, name))
                row = &known[i];
        if (!strncmp(line, "PASS", 4))
            pass++;
        if (row) {
            const char *stage = "FAIL";
            if (!*row->result)
                stage = "COMPILE";
            if (!strcmp(words[0], stage) && !strcmp(result, row->result)) {
                if (!strcmp(row->kind, "gap"))
                    gap_count++;
                else
                    oracle_count++;
                continue;
            }
            if (!strncmp(line, "PASS", 4))
                out = text_format("%sXPASS %s passes but is listed in "
                                  "bench/msvc-run-known.txt\n",
                                  out, name);
            else
                out = text_format("%s%s  (listed with: %s)\n", out, line,
                                  row->result);
            unexpected++;
        } else if (strncmp(line, "PASS", 4)) {
            out = text_format("%s%s\n", out, line);
            unexpected++;
        }
    }
    out = text_format(
        "%smsvc-run-tests: %d pass, %d unexpected, %d oracle differences, %d "
        "known gaps (of %d; 0 from the cache; %d the oracle does not build)\n",
        out, pass, unexpected, oracle_count, gap_count, line_count, skipped);
    *report = out;
    if (unexpected)
        return 1;
    return 0;
}

int msvc_run_main(int argc, char **argv)
{
    const char *usage = "usage: vtest msvc-run emit TGZ [-n N] | judge RESULTS "
                        "[--known FILE]\n";
    if (argc < 4) {
        fputs(usage, stderr);
        return 2;
    }
    if (!strcmp(argv[2], "emit")) {
        int count = 100;
        for (int i = 4; i + 1 < argc; i++)
            if (!strcmp(argv[i], "-n"))
                count = atoi(argv[i + 1]);
        int selected = 0;
        char *lines = msvc_run_select(".", count, &selected);
        char *directory = text_format("%s.dir", argv[3]);
        if (system(text_format("rm -rf '%s' && mkdir -p '%s'", directory,
                               directory)))
            return 1;
        FILE *f = fopen(text_format("%s/sources.txt", directory), "w");
        if (!f)
            return 1;
        fputs(lines, f);
        fclose(f);
        if (system(
                text_format("tar -czf '%s' -C '%s' sources.txt && rm -rf '%s'",
                            argv[3], directory, directory)))
            return 1;
        printf("%d sources selected\n", selected);
        return 0;
    }
    if (!strcmp(argv[2], "judge")) {
        const char *known = "bench/msvc-run-known.txt";
        for (int i = 4; i + 1 < argc; i++)
            if (!strcmp(argv[i], "--known"))
                known = argv[i + 1];
        size_t length = 0;
        char *results = file_text(argv[3], &length);
        if (!results) {
            fprintf(stderr, "vtest msvc-run: cannot read %s\n", argv[3]);
            return 2;
        }
        char *report = nullptr;
        int status = msvc_run_judge(known, results, &report);
        fputs(report, stdout);
        return status;
    }
    fputs(usage, stderr);
    return 2;
}

} // namespace vtest_suite
