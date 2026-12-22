/*
 * The sema2-claims suite (doc/PLAN-sema2-migration.md, "Verification"): what the old analysis and sema2 decided about
 * the same source, side by side: each declaration's type, the entity each name denotes (overloads resolved) and each
 * class's layout, over src/test/cxx/run and clang's C++20 tests.  A file sema2 refuses part of is compared too: the
 * claims about what it did analyse (sema2/context/claims.cpp) need no complete translation unit.
 *
 * Each file is compiled twice (-fcxx-dump=declaration-claims,lookup-claims,layout-claims, with and without -fsema2)
 * and the rows are joined by their source place.  A place one analysis alone has a row for says nothing.  A place both
 * have rows for must have one in common: a template's instantiations claim the same place more than once.  A name the
 * old analysis resolved to a declaration sema2 refused (it has no such place in its declared-places) is counted apart.
 *
 * A difference fails.  Where the old analysis is the one that is wrong, src/test/cxx/sema2/claims-intended.tsv says so
 * (PLACE, sema2's row, the clause it follows).
 */
#include "check.h"
#include "collector.h"
#include "sema2-corpus.h"
#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* one row: the place it is about, and what it says */
struct Claim {
    char *place;
    char *says;
};
bool claim_less(const Claim &a, const Claim &b)
{
    return strcmp(a.place, b.place) < 0;
}

enum class Part : uint8_t { None, Declarations, Lookups, Layouts, Places };
constexpr int part_count = 5;

struct Tally {
    std::array<long, part_count> agree = {}, differ = {}, alone = {},
                                 refused = {};
};

struct SourceFile {
    const CorpusFile *file = nullptr;
    Tally tally;
};

struct Claims {
    Corpus corpus;
    Array<SourceFile> files;
    char *intended = nullptr;
    /* the checkout and its slash, which intended's places leave out */
    char *root = nullptr;
};
Claims claims;

/* the tab-separated fields of `line`, cut in place */
int fields_of(char *line, std::array<char *, 8> &fields)
{
    int n = 0;
    for (char *at = line; at && n < 8;) {
        fields[static_cast<size_t>(n++)] = at;
        at = strchr(at, '\t');
        if (at)
            *at++ = 0;
    }
    return n;
}

/* the rows of a dump as claims, a class's subobjects joined to its record */
void claims_read(char *text, std::array<Array<Claim>, part_count> &out)
{
    Part part = Part::None;
    for (char *line = text; line && *line;) {
        char *next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        if (!strncmp(line, "#cxx-dump ", 10)) {
            part = Part::None;
            if (!strcmp(line + 10, "declaration-claims"))
                part = Part::Declarations;
            if (!strcmp(line + 10, "lookup-claims"))
                part = Part::Lookups;
            if (!strcmp(line + 10, "layout-claims"))
                part = Part::Layouts;
            if (!strcmp(line + 10, "declared-places"))
                part = Part::Places;
            line = next;
            continue;
        }
        Array<Claim> &rows = out[static_cast<size_t>(part)];
        if (part == Part::Layouts && strncmp(line, "record\t", 7) != 0) {
            if (rows.n) {
                Claim &record = rows[rows.n - 1];
                char *joined = text_format("%s; %s", record.says, line);
                free(record.says);
                record.says = joined;
            }
            line = next;
            continue;
        }
        std::array<char *, 8> f = {};
        int n = fields_of(line, f);
        if (part == Part::Declarations && n >= 7) {
            /* (an array of unknown bound: the old rows mark the kind) */
            f[3][strcspn(f[3], "[")] = 0;
            char *says = text_format("%s %s: %s", f[3], f[4], f[5]);
            rows.add() = {.place = text_format("%s:%s", f[0], f[6]),
                          .says = says};
        } else if (part == Part::Lookups && n >= 5) {
            rows.add() = {.place = text_format("%s:%s %s", f[0], f[1], f[2]),
                          .says = text_dup(f[4])};
        } else if (part == Part::Layouts && n >= 6) {
            rows.add() = {.place = text_dup(f[1]),
                          .says = text_format("size %s dsize %s align %s", f[3],
                                              f[4], f[5])};
        } else if (part == Part::Places) {
            rows.add() = {.place = text_dup(f[0]), .says = text_dup("")};
        }
        line = next;
    }
    for (Array<Claim> &rows : out)
        std::sort(rows.begin(), rows.end(), claim_less);
}

void claims_free(std::array<Array<Claim>, part_count> &all)
{
    for (Array<Claim> &rows : all) {
        for (Claim &c : rows) {
            free(c.place);
            free(c.says);
        }
        free(rows.v);
    }
}

/* the end of the run of rows with row `i`'s place */
int run_end(const Array<Claim> &rows, int i)
{
    int end = i + 1;
    while (end < rows.n && !strcmp(rows[end].place, rows[i].place))
        end++;
    return end;
}

bool runs_meet(const Array<Claim> &a, int a0, int a1, const Array<Claim> &b,
               int b0, int b1)
{
    for (int i = a0; i < a1; i++)
        for (int j = b0; j < b1; j++)
            if (!strcmp(a[i].says, b[j].says))
                return true;
    return false;
}

bool is_intended(const Claim &c)
{
    const char *place = c.place;
    size_t root = strlen(claims.root);
    if (!strncmp(place, claims.root, root))
        place += root;
    /* (a name's row says a place too) */
    const char *says = c.says;
    if (!strncmp(says, claims.root, root))
        says += root;
    char *row = text_format("\n%s\t%s\t", place, says);
    bool found = strstr(claims.intended, row) != nullptr;
    free(row);
    return found;
}

/* one of the declarations rows a0..a1 of the old analysis's lookups name is there for sema2 */
bool any_declared(const Array<Claim> &lookups, int a0, int a1,
                  const Array<Claim> &places)
{
    for (int i = a0; i < a1; i++) {
        const Claim wanted = {.place = lookups[i].says, .says = nullptr};
        if (std::binary_search(places.begin(), places.end(), wanted,
                               claim_less))
            return true;
    }
    return false;
}

/* the rows of a part joined by place: *why gets the first few differences */
void compare(const Array<Claim> &old_rows, const Array<Claim> &new_rows,
             const Array<Claim> &places, int part, Tally &tally, char **why)
{
    const auto p = static_cast<size_t>(part);
    int i = 0;
    for (int j = 0; j < new_rows.n;) {
        int j_end = run_end(new_rows, j);
        while (i < old_rows.n &&
               strcmp(old_rows[i].place, new_rows[j].place) < 0)
            i++;
        if (i == old_rows.n || strcmp(old_rows[i].place, new_rows[j].place)) {
            tally.alone[p]++;
            j = j_end;
            continue;
        }
        int i_end = run_end(old_rows, i);
        if (runs_meet(old_rows, i, i_end, new_rows, j, j_end) ||
            is_intended(new_rows[j])) {
            tally.agree[p]++;
        } else if (part == static_cast<int>(Part::Lookups) &&
                   !any_declared(old_rows, i, i_end, places)) {
            tally.refused[p]++;
        } else {
            tally.differ[p]++;
            if (tally.differ[p] <= 5) {
                char *more =
                    text_format("%s%s\n      sema1: %s\n      sema2: %s\n    ",
                                text_or_empty(*why), new_rows[j].place,
                                old_rows[i].says, new_rows[j].says);
                free(*why);
                *why = more;
            }
        }
        j = j_end;
    }
}

char *judge_file(void *, const Instance &instance)
{
    SourceFile &s = claims.files.v[instance.index];
    std::array<std::array<Array<Claim>, part_count>, 2> rows;
    char *why = nullptr;
    for (size_t side = 0; side < 2; side++) {
        Array<char *> args;
        for (char *a : s.file->args)
            args.add() = a;
        for (const char *option :
             {"-fsyntax-only", "-fcxx-dump-sections", "-ferror-limit=0",
              "-fcxx-dump=declaration-claims,lookup-claims,layout-claims"})
            args.add() = const_cast<char *>(option);
        if (side)
            args.add() = const_cast<char *>("-fsema2");
        args.add() = s.file->path;
        char *diagnostics = nullptr, *out = nullptr;
        compile_capture(s.file->directory, args.v, args.n, &diagnostics, &out);
        claims_read(out, rows[side]);
        /* (its claims are lost, which is no agreement) */
        if (side && strstr(diagnostics, "internal error"))
            why = text_dup("internal error with -fsema2: no claims compared\n");
        free(diagnostics);
        free(out);
        free(args.v);
    }
    for (int part = 1; part < static_cast<int>(Part::Places); part++)
        compare(rows[0][static_cast<size_t>(part)],
                rows[1][static_cast<size_t>(part)],
                rows[1][static_cast<size_t>(Part::Places)], part, s.tally,
                &why);
    claims_free(rows[0]);
    claims_free(rows[1]);
    return why;
}

int run_sema2_claims(const Host &h, const Options &o)
{
    char *path =
        text_format("%s/src/test/cxx/sema2/claims-intended.tsv", h.source_root);
    size_t length = 0;
    claims.root = text_format("%s/", h.source_root);
    claims.intended =
        text_format("\n%s", text_or_empty(file_text(path, &length)));
    free(path);
    corpus_add_programs(h, o, &claims.corpus);
    if (!corpus_add_clang_tests(h, &claims.corpus))
        return 1;
    Collector collector;
    for (const CorpusFile &f : claims.corpus.files) {
        claims.files.add().file = &f;
        collector.test(f.name);
    }
    int status =
        collector_run("sema2-claims", collector, judge_file, nullptr, o, false);
    if (o.list)
        return status;
    Tally all;
    for (const SourceFile &s : claims.files)
        for (size_t p = 1; p < part_count; p++) {
            all.agree[p] += s.tally.agree[p];
            all.differ[p] += s.tally.differ[p];
            all.alone[p] += s.tally.alone[p];
            all.refused[p] += s.tally.refused[p];
        }
    constexpr std::array<const char *, part_count> names = {
        "", "declarations", "lookups", "layouts", ""};
    for (size_t p = 1; p < part_count - 1; p++)
        printf("sema2-claims: %-12s %7ld agree, %4ld differ, %4ld for want "
               "of a refused declaration, %6ld sema2's alone\n",
               names[p], all.agree[p], all.differ[p], all.refused[p],
               all.alone[p]);
    return status;
}

Suite sema2_claims_suite = {
    .name = "sema2-claims",
    .covers = "src/frontend/cplusplus/sema2 src/test/cxx/sema2",
    .about = "types, lookups and layouts: -fsema2's against the old analysis's",
    .run = run_sema2_claims};
SuiteRegistration sema2_claims_registration(&sema2_claims_suite);

} // namespace

} // namespace vtest_suite
