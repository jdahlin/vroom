/*
 * The sema2-claims suite (doc/PLAN-sema2-migration.md, "Verification"): what the old analysis and sema2 decided about
 * the same source, side by side: each declaration's type, the entity each name denotes (overloads resolved) and each
 * class's layout, over src/test/cxx/run and clang's C++20 tests.  A file sema2 refuses part of is compared too: the
 * claims about what it did analyse (sema2/context/claims.cpp) need no complete translation unit.
 *
 * Each file is compiled twice (-fcxx-dump=declaration-claims,lookup-claims,layout-claims, with and without -fsema2)
 * and the rows are joined by their source place.  What one analysis says at a place (an observation) is compared as a
 * set: a template's instantiations claim the same place more than once.  Equal sets agree; sets with nothing in common
 * differ; sets that share some are "partial", never agreement.  An observation one side has and the other not is
 * counted in both directions, a place one side alone has rows for among them; --observations lists them by file.  A name the old
 * analysis resolved to a declaration sema2 refused (it has no such place in its declared-places) is counted apart.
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

bool observation_less(const Claim &a, const Claim &b)
{
    int places = strcmp(a.place, b.place);
    return places < 0 || (places == 0 && strcmp(a.says, b.says) < 0);
}

enum class Part : uint8_t { None, Declarations, Lookups, Layouts, Places };
constexpr int part_count = 5;

/* places by their verdict, and observations only one analysis has */
struct Tally {
    std::array<long, part_count> agree = {}, differ = {}, partial = {},
                                 refused = {}, sema1_places = {},
                                 sema2_places = {}, sema1_only = {},
                                 sema2_only = {};
};

struct SourceFile {
    const CorpusFile *file = nullptr;
    Tally tally;
    /* --observations: the observations only one analysis has, at places both do */
    common::vector<char> missing;
};

struct Claims {
    Corpus corpus;
    common::vector<SourceFile> files;
    bool list_observations = false;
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

int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* [lex.charset]: a universal-character-name and its character are one name,
   which the old analysis writes as spelled: each as UTF-8, in place */
void characters_decoded(char *text)
{
    char *to = text;
    for (const char *from = text; *from;) {
        int digits = 0;
        if (from[0] == '\\' && from[1] == 'u')
            digits = 4;
        if (from[0] == '\\' && from[1] == 'U')
            digits = 8;
        uint32_t c = 0;
        int read = 0;
        while (read < digits && hex_value(from[2 + read]) >= 0)
            c = c * 16 + static_cast<uint32_t>(hex_value(from[2 + read++]));
        if (!digits || read != digits || c < 0x80 || c > 0x10ffff) {
            *to++ = *from++;
            continue;
        }
        int more = 1;
        if (c >= 0x800)
            more = 2;
        if (c >= 0x10000)
            more = 3;
        constexpr std::array<uint32_t, 4> lead = {0, 0xc0, 0xe0, 0xf0};
        *to++ = static_cast<char>(lead[static_cast<size_t>(more)] |
                                  (c >> (6 * more)));
        while (more--)
            *to++ = static_cast<char>(0x80 | ((c >> (6 * more)) & 0x3f));
        from += 2 + digits;
    }
    *to = 0;
}

/* the rows of a dump as claims, a class's subobjects joined to its record */
void claims_read(char *text, std::array<common::vector<Claim>, part_count> &out)
{
    Part part = Part::None;
    if (text)
        characters_decoded(text);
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
        common::vector<Claim> &rows = out[static_cast<size_t>(part)];
        if (part == Part::Layouts && strncmp(line, "record\t", 7) != 0) {
            if (!rows.empty()) {
                Claim &record = rows.back();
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
            rows.push_back(
                {.place = text_format("%s:%s", f[0], f[6]), .says = says});
        } else if (part == Part::Lookups && n >= 5) {
            rows.push_back({.place = text_format("%s:%s %s", f[0], f[1], f[2]),
                            .says = text_dup(f[4])});
        } else if (part == Part::Layouts && n >= 6) {
            /* (the old analysis places a class at its class-key, sema2 at
               its name: the line and the name) */
            if (char *column = strrchr(f[1], ':'))
                *column = 0;
            rows.push_back({.place = text_format("%s %s", f[1], f[2]),
                            .says = text_format("size %s dsize %s align %s",
                                                f[3], f[4], f[5])});
        } else if (part == Part::Places) {
            rows.push_back({.place = text_dup(f[0]), .says = text_dup("")});
        }
        line = next;
    }
    for (common::vector<Claim> &rows : out)
        std::sort(rows.begin(), rows.end(), observation_less);
}

void claims_free(std::array<common::vector<Claim>, part_count> &all)
{
    for (common::vector<Claim> &rows : all) {
        for (Claim &c : rows) {
            free(c.place);
            free(c.says);
        }
        free(rows.data());
    }
}

/* the end of the run of rows with row `i`'s place */
int run_end(const common::vector<Claim> &rows, int i)
{
    int end = i + 1;
    while (end < std::ssize(rows) && !strcmp(rows[end].place, rows[i].place))
        end++;
    return end;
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
bool any_declared(const common::vector<Claim> &lookups, int a0, int a1,
                  const common::vector<Claim> &places)
{
    for (int i = a0; i < a1; i++) {
        const Claim wanted = {.place = lookups[i].says, .says = nullptr};
        if (std::binary_search(places.begin(), places.end(), wanted,
                               claim_less))
            return true;
    }
    return false;
}

/* whether `rows` has a row of this place */
bool has_place(const common::vector<Claim> &rows, const char *place)
{
    const Claim wanted = {.place = const_cast<char *>(place), .says = nullptr};
    return std::binary_search(rows.begin(), rows.end(), wanted, claim_less);
}

/* the two analyses place a qualified name at different columns: a lookup's
   row whose place the other side has none at is joined by line and name */
void join_by_line(common::vector<Claim> &a, common::vector<Claim> &b)
{
    std::array<common::vector<Claim> *, 2> sides = {&a, &b};
    std::array<common::vector<int>, 2> unmatched;
    for (size_t side = 0; side < 2; side++)
        for (int i = 0; i < std::ssize(*sides[side]); i++)
            if (!has_place(*sides[1 - side], (*sides[side])[i].place))
                unmatched[side].push_back(i);
    for (size_t side = 0; side < 2; side++) {
        for (int i : unmatched[side]) {
            char *place = (*sides[side])[i].place;
            char *name = strrchr(place, ' ');
            if (!name)
                continue;
            char *column = name;
            while (column > place && column[-1] >= '0' && column[-1] <= '9')
                column--;
            if (column > place && column[-1] == ':')
                memmove(column - 1, name, strlen(name) + 1);
        }
        std::sort(sides[side]->begin(), sides[side]->end(), observation_less);
        free(unmatched[side].data());
    }
}

/* what one analysis says at the place of rows i..end, each once, against the
   other's */
struct Observations {
    int shared = 0, sema1_only = 0, sema2_only = 0;
};

void append(common::vector<char> &text, const char *more)
{
    for (; *more; more++)
        text.push_back(*more);
}

/* the first row after i (before `end`) that says something else */
int next_says(const common::vector<Claim> &rows, int i, int end)
{
    int n = i + 1;
    while (n < end && !strcmp(rows[n].says, rows[i].says))
        n++;
    return n;
}

Observations observed(const common::vector<Claim> &a, int a0, int a1,
                      const common::vector<Claim> &b, int b0, int b1,
                      common::vector<char> *missing)
{
    Observations found;
    int i = a0, j = b0;
    while (i < a1 || j < b1) {
        int order = 0;
        if (i == a1)
            order = 1;
        else if (j == b1)
            order = -1;
        else
            order = strcmp(a[i].says, b[j].says);
        if (order == 0)
            found.shared++;
        else if (order < 0)
            found.sema1_only++;
        else
            found.sema2_only++;
        if (order && missing) {
            const Claim *one = nullptr;
            const char *side = "sema1 only";
            if (order < 0) {
                one = &a[i];
            } else {
                one = &b[j];
                side = "sema2 only";
            }
            for (const char *part :
                 {side, ": ", static_cast<const char *>(one->place), " = ",
                  static_cast<const char *>(one->says), "\n"})
                append(*missing, part);
        }
        if (order <= 0)
            i = next_says(a, i, a1);
        if (order >= 0)
            j = next_says(b, j, b1);
    }
    return found;
}

/* the rows of a part joined by place: *why gets the first few differences */
void compare(const common::vector<Claim> &old_rows,
             const common::vector<Claim> &new_rows,
             const common::vector<Claim> &places, int part, SourceFile &file,
             char **why)
{
    const auto p = static_cast<size_t>(part);
    Tally &tally = file.tally;
    common::vector<char> *missing = nullptr;
    if (claims.list_observations)
        missing = &file.missing;
    int i = 0, j = 0;
    while (i < std::ssize(old_rows) || j < std::ssize(new_rows)) {
        int order = 0;
        if (i == std::ssize(old_rows))
            order = 1;
        else if (j == std::ssize(new_rows))
            order = -1;
        else
            order = strcmp(old_rows[i].place, new_rows[j].place);
        int i_end = i, j_end = j;
        if (order <= 0)
            i_end = run_end(old_rows, i);
        if (order >= 0)
            j_end = run_end(new_rows, j);
        Observations found =
            observed(old_rows, i, i_end, new_rows, j, j_end, missing);
        tally.sema1_only[p] += found.sema1_only;
        tally.sema2_only[p] += found.sema2_only;
        bool intended = false;
        for (int k = j; k < j_end; k++)
            intended = intended || is_intended(new_rows[k]);
        if (order < 0) {
            tally.sema1_places[p]++;
        } else if (order > 0) {
            tally.sema2_places[p]++;
        } else if (intended || (!found.sema1_only && !found.sema2_only)) {
            tally.agree[p]++;
        } else if (found.shared) {
            tally.partial[p]++;
            if (missing)
                for (const char *text :
                     {"partial: ", static_cast<const char *>(new_rows[j].place),
                      "\n"})
                    append(*missing, text);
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
        i = i_end;
        j = j_end;
    }
}

char *judge_file(void *, const Instance &instance)
{
    SourceFile &s = claims.files[instance.index];
    std::array<std::array<common::vector<Claim>, part_count>, 2> rows;
    char *why = nullptr;
    for (size_t side = 0; side < 2; side++) {
        common::vector<char *> args;
        for (char *a : s.file->args)
            args.push_back(a);
        for (const char *option :
             {"-fsyntax-only", "-fcxx-dump-sections", "-ferror-limit=0",
              "-fcxx-dump=declaration-claims,lookup-claims,layout-claims"})
            args.push_back(const_cast<char *>(option));
        if (side)
            args.push_back(const_cast<char *>("-fsema2"));
        args.push_back(s.file->path);
        char *diagnostics = nullptr, *out = nullptr;
        compile_capture(s.file->directory, args.data(),
                        static_cast<int>(args.size()), &diagnostics, &out);
        claims_read(out, rows[side]);
        /* (its claims are lost, which is no agreement) */
        if (side && strstr(diagnostics, "internal error"))
            why = text_dup("internal error with -fsema2: no claims compared\n");
        free(diagnostics);
        free(out);
        free(args.data());
    }
    join_by_line(rows[0][static_cast<size_t>(Part::Lookups)],
                 rows[1][static_cast<size_t>(Part::Lookups)]);
    for (int part = 1; part < static_cast<int>(Part::Places); part++)
        compare(rows[0][static_cast<size_t>(part)],
                rows[1][static_cast<size_t>(part)],
                rows[1][static_cast<size_t>(Part::Places)], part, s, &why);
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
    claims.list_observations = o.observations;
    claims.intended =
        text_format("\n%s", text_or_empty(file_text(path, &length)));
    free(path);
    corpus_add_programs(h, o, &claims.corpus);
    if (!corpus_add_clang_tests(h, &claims.corpus))
        return 1;
    Collector collector;
    for (const CorpusFile &f : claims.corpus.files) {
        claims.files.emplace_back().file = &f;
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
            all.partial[p] += s.tally.partial[p];
            all.refused[p] += s.tally.refused[p];
            all.sema1_places[p] += s.tally.sema1_places[p];
            all.sema2_places[p] += s.tally.sema2_places[p];
            all.sema1_only[p] += s.tally.sema1_only[p];
            all.sema2_only[p] += s.tally.sema2_only[p];
        }
    constexpr std::array<const char *, part_count> names = {
        "", "declarations", "lookups", "layouts", ""};
    for (size_t p = 1; p < part_count - 1; p++) {
        printf("sema2-claims: %-12s places %7ld agree, %4ld differ, %5ld "
               "partial, %4ld for want of a refused declaration, %6ld "
               "sema1's alone, %6ld sema2's alone\n",
               names[p], all.agree[p], all.differ[p], all.partial[p],
               all.refused[p], all.sema1_places[p], all.sema2_places[p]);
        printf("sema2-claims: %-12s observations %6ld sema1's alone, %6ld "
               "sema2's alone\n",
               names[p], all.sema1_only[p], all.sema2_only[p]);
    }
    for (const SourceFile &s : claims.files)
        if (!s.missing.empty())
            printf("%s\n%.*s", s.file->name, static_cast<int>(s.missing.size()),
                   s.missing.data());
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
