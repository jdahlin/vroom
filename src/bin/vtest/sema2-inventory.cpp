#include "sema2-inventory.h"
#include "check.h"
#include "collector.h"
#include <algorithm>
#include <array>
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

constexpr const char *refusal_text = "vcc does not analyse ";
constexpr std::array<const char *, 6> status_names = {
    "not-run",  "analysed",   "refused",
    "rejected", "not-parsed", "internal-failure"};
constexpr std::array<const char *, 2> inventory_suites = {"sema2",
                                                          "sema2-programs"};

/* text being built: appending stays linear */
struct Text {
    common::vector<char> bytes;
    void add(const char *s)
    {
        for (; *s; s++)
            bytes.push_back(*s);
    }
    /* the text so far, malloc'ed */
    char *take()
    {
        bytes.push_back(0);
        return bytes.data();
    }
};

/* PATH without "." components and with "name/.." taken out */
char *path_normal(const char *path)
{
    common::vector<char *> parts;
    char *copy = text_dup(path);
    /* (Windows writes either separator) */
    for (char *p = copy; *p; p++)
        if (*p == '\\')
            *p = '/';
    bool absolute = copy[0] == '/';
    for (char *rest = copy, *part = nullptr; (part = strsep(&rest, "/"));) {
        if (!*part || !strcmp(part, "."))
            continue;
        if (!strcmp(part, "..") && !parts.empty() &&
            strcmp(parts.back(), "..")) {
            parts.pop_back();
            continue;
        }
        parts.push_back(part);
    }
    Text out;
    for (int i = 0; i < std::ssize(parts); i++) {
        if (i || absolute)
            out.add("/");
        out.add(parts[i]);
    }
    free(copy);
    return out.take();
}

/* the file a diagnostic names, as the inventory names it.  A relative name that is no file below the compile
   directory is a #line's: it stays as written */
char *source_name(const char *path, const char *directory, const char *root)
{
    char *full = text_dup(path);
    /* (Windows: a drive's name is absolute too) */
    bool absolute = path[0] == '/' || (path[0] && path[1] == ':');
    if (!absolute) {
        free(full);
        full = text_format("%s/%s", directory, path);
        if (!file_exists(full)) {
            free(full);
            return path_normal(path);
        }
    }
    char *normal = path_normal(full);
    free(full);
    char *prefix = path_normal(root);
    size_t n = strlen(prefix);
    if (!strncmp(normal, prefix, n) && normal[n] == '/') {
        char *relative = text_dup(normal + n + 1);
        free(normal);
        normal = relative;
    }
    free(prefix);
    return normal;
}

/* a field of the TSV: no tab inside */
char *field_of(const char *text, size_t length)
{
    char *out = text_format("%.*s", static_cast<int>(length), text);
    for (char *p = out; *p; p++)
        if (*p == '\t')
            *p = ' ';
    return out;
}

/* one line of the diagnostics, `at` its refusal */
Refusal refusal_of(char *line, char *at, const char *directory,
                   const char *root)
{
    Refusal r;
    const char *what = at + strlen(refusal_text);
    const char *open = strrchr(what, '[');
    const char *close = strrchr(what, ']');
    size_t length = strlen(what);
    r.subclause = text_dup("?");
    if (open && close && open < close) {
        r.subclause = field_of(open + 1, static_cast<size_t>(close - open - 1));
        length = static_cast<size_t>(open - what);
    }
    while (length && what[length - 1] == ' ')
        length--;
    if (length >= 4 && !strncmp(what + length - 4, " yet", 4))
        length -= 4;
    r.description = field_of(what, length);
    /* PATH:LINE:COL: error: */
    *at = 0;
    char *error = strstr(line, ": error: ");
    if (error)
        *error = 0;
    char *column = strrchr(line, ':');
    if (column) {
        *column = 0;
        r.column = atoi(column + 1);
        if (char *row = strrchr(line, ':')) {
            *row = 0;
            r.line = atoi(row + 1);
        }
    }
    r.file = source_name(line, directory, root);
    return r;
}

/* a row of kind "refusal", its fields in the TSV's order */
struct Row {
    const char *suite;
    const char *unit;
    const char *program;
    const char *file;
    int line;
    int column;
    const char *subclause;
    const char *description;
};

/* rows of one site, one subclause or one file, counted */
struct Group {
    const Row *first = nullptr;
    int occurrences = 0;
    int sites = 0;
    int files = 0;
    int programs = 0;
};

int compare_int(int a, int b)
{
    return (a > b) - (a < b);
}

int compare_site(const Row &a, const Row &b)
{
    if (int c = strcmp(a.file, b.file))
        return c;
    if (int c = compare_int(a.line, b.line))
        return c;
    if (int c = compare_int(a.column, b.column))
        return c;
    if (int c = strcmp(a.subclause, b.subclause))
        return c;
    return strcmp(a.description, b.description);
}

int compare_program(const Row &a, const Row &b)
{
    if (int c = strcmp(a.suite, b.suite))
        return c;
    return strcmp(a.program, b.program);
}

enum class Key : uint8_t { Site, Subclause };

int compare_key(Key key, const Row &a, const Row &b)
{
    if (key == Key::Site)
        return compare_site(a, b);
    return strcmp(a.subclause, b.subclause);
}

/* the number of distinct values among `rows` under `compare`, which is 0 for equal ones */
int distinct(common::vector<const Row *> &rows,
             int (*compare)(const Row &, const Row &))
{
    std::sort(rows.begin(), rows.end(), [compare](const Row *a, const Row *b) {
        return compare(*a, *b) < 0;
    });
    int count = 0;
    for (int i = 0; i < std::ssize(rows); i++)
        if (!i || compare(*rows[i - 1], *rows[i]))
            count++;
    return count;
}

int compare_file(const Row &a, const Row &b)
{
    return strcmp(a.file, b.file);
}

/* the rows grouped by `key`, the most occurrences first, ties by programs, sites and the key */
common::vector<Group> groups_of(Key key, const common::vector<Row> &rows)
{
    common::vector<const Row *> order;
    for (const Row &r : rows)
        order.push_back(&r);
    std::sort(order.begin(), order.end(), [key](const Row *a, const Row *b) {
        return compare_key(key, *a, *b) < 0;
    });
    common::vector<Group> groups;
    common::vector<const Row *> members;
    for (int i = 0; i < std::ssize(order); i++) {
        members.push_back(order[i]);
        if (i + 1 < std::ssize(order) &&
            !compare_key(key, *order[i], *order[i + 1]))
            continue;
        Group &g = groups.emplace_back();
        g = {};
        g.first = order[i];
        g.occurrences = static_cast<int>(members.size());
        g.sites = distinct(members, compare_site);
        g.files = distinct(members, compare_file);
        g.programs = distinct(members, compare_program);
        members.clear();
    }
    free(members.data());
    std::sort(groups.begin(), groups.end(),
              [key](const Group &a, const Group &b) {
                  if (a.occurrences != b.occurrences)
                      return a.occurrences > b.occurrences;
                  if (a.programs != b.programs)
                      return a.programs > b.programs;
                  if (a.sites != b.sites)
                      return a.sites > b.sites;
                  return compare_key(key, *a.first, *b.first) < 0;
              });
    return groups;
}

void site_add(Text *out, const Group &g)
{
    out->add(text_format("%7d %8d  %s:%d:%d [%s] %s\n", g.occurrences,
                         g.programs, g.first->file, g.first->line,
                         g.first->column, g.first->subclause,
                         g.first->description));
}

} // namespace

void refusals_read(const char *diagnostics, const char *directory,
                   const char *root, common::vector<Refusal> *out)
{
    for (const char *line = diagnostics; line && *line;) {
        size_t n = strcspn(line, "\n");
        char *text = text_format("%.*s", static_cast<int>(n), line);
        if (char *at = strstr(text, refusal_text))
            out->push_back(refusal_of(text, at, directory, root));
        free(text);
        line += n;
        if (*line)
            line++;
    }
}

UnitStatus unit_status(int status, const char *diagnostics, bool refused)
{
    /* (a check of the compiler's own says what it was compiling) */
    if ((status != 0 && status != 1) || strstr(diagnostics, "(compiling "))
        return UnitStatus::Internal;
    if (refused)
        return UnitStatus::Refused;
    if (strstr(diagnostics, "-fsema2: not analysed after syntax errors") ||
        strstr(diagnostics, ": fatal error: "))
        return UnitStatus::NotParsed;
    if (status)
        return UnitStatus::Rejected;
    return UnitStatus::Analysed;
}

char *inventory_rows(const char *suite,
                     const common::vector<const InventoryUnit *> &units)
{
    Text out;
    for (const InventoryUnit *u : units) {
        if (u->status == UnitStatus::NotRun)
            continue;
        out.add(text_format("unit\t%s\t%s\t%s\t%s\n", suite, u->name,
                            u->program,
                            status_names[static_cast<size_t>(u->status)]));
        for (const Refusal &r : u->refusals)
            out.add(text_format("refusal\t%s\t%s\t%s\t%s\t%d\t%d\t%s\t%s\n",
                                suite, u->name, u->program, r.file, r.line,
                                r.column, r.subclause, r.description));
    }
    return out.take();
}

char *inventory_report(const char *tsv, int top)
{
    common::vector<Row> rows;
    std::array<int, status_names.size()> statuses = {};
    common::vector<char *> internal, partial;
    char *copy = text_dup(tsv);
    for (char *rest = copy, *line = nullptr; (line = strsep(&rest, "\n"));) {
        std::array<char *, 9> f = {};
        size_t k = 0;
        for (char *fields = line; fields && k < f.size();)
            f[k++] = strsep(&fields, "\t");
        if (k == 2 && !strcmp(f[0], "partial"))
            partial.push_back(f[1]);
        if (k == 5 && !strcmp(f[0], "unit")) {
            for (size_t s = 0; s < status_names.size(); s++)
                if (!strcmp(f[4], status_names[s]))
                    statuses[s]++;
            if (!strcmp(f[4], "internal-failure"))
                internal.push_back(text_format("%s %s", f[1], f[2]));
        }
        if (k == f.size() && !strcmp(f[0], "refusal"))
            rows.push_back({.suite = f[1],
                            .unit = f[2],
                            .program = f[3],
                            .file = f[4],
                            .line = atoi(f[5]),
                            .column = atoi(f[6]),
                            .subclause = f[7],
                            .description = f[8]});
    }
    common::vector<Group> sites = groups_of(Key::Site, rows);
    common::vector<Group> subclauses = groups_of(Key::Subclause, rows);
    Text out;
    out.add(text_format(
        "translation units: %d analysed, %d refused, %d rejected, %d not "
        "parsed, %d internal failures\nrefusals: %d occurrences at %d "
        "distinct sites in %d subclauses\n",
        statuses[1], statuses[2], statuses[3], statuses[4], statuses[5],
        static_cast<int>(rows.size()), static_cast<int>(sites.size()),
        static_cast<int>(subclauses.size())));
    for (const char *suite : partial)
        out.add(text_format("PARTIAL: only a selection of %s ran\n", suite));
    for (const char *unit : internal)
        out.add(text_format("INTERNAL FAILURE: %s\n", unit));

    out.add("\nby subclause\noccurrences  sites  files programs  "
            "subclause\n");
    for (int i = 0; i < std::ssize(subclauses) && (!top || i < top); i++) {
        const Group &g = subclauses[i];
        out.add(text_format("%11d %6d %6d %8d  [%s]\n", g.occurrences, g.sites,
                            g.files, g.programs, g.first->subclause));
    }
    out.add("\nby site\n  count programs  site\n");
    for (int i = 0; i < std::ssize(sites) && (!top || i < top); i++)
        site_add(&out, sites[i]);
    if (!top) {
        out.add("\nby file\n");
        std::sort(sites.begin(), sites.end(),
                  [](const Group &a, const Group &b) {
                      return compare_site(*a.first, *b.first) < 0;
                  });
        for (int i = 0; i < std::ssize(sites); i++) {
            const Row &r = *sites[i].first;
            if (!i || strcmp(sites[i - 1].first->file, r.file))
                out.add(text_format("%s\n", r.file));
            out.add(text_format("  %d:%d [%s] %s (%d)\n", r.line, r.column,
                                r.subclause, r.description,
                                sites[i].occurrences));
        }
    }
    free(sites.data());
    free(subclauses.data());
    free(rows.data());
    free(copy);
    return out.take();
}

int inventory_write(const char *directory, const char *suite,
                    const common::vector<const InventoryUnit *> &units,
                    bool partial)
{
    mkdir(directory, 0777);
    char *path = text_format("%s/%s.tsv", directory, suite);
    FILE *out = fopen(path, "wb");
    if (!out) {
        fprintf(stderr, "vtest: cannot write %s\n", path);
        return 1;
    }
    fputs("# unit\tSUITE\tTRANSLATION_UNIT\tPROGRAM\tSTATUS\n"
          "# refusal\tSUITE\tTRANSLATION_UNIT\tPROGRAM\tSOURCE_FILE\tLINE\t"
          "COLUMN\tSUBCLAUSE\tDESCRIPTION\n",
          out);
    if (partial)
        fprintf(out, "partial\t%s\n", suite);
    fputs(inventory_rows(suite, units), out);
    fclose(out);

    Text all;
    Text read;
    for (const char *name : inventory_suites) {
        size_t length = 0;
        char *text =
            file_text(text_format("%s/%s.tsv", directory, name), &length);
        if (!text)
            continue;
        all.add(text);
        read.add(" ");
        read.add(name);
        free(text);
    }
    char *tsv = all.take();
    char *suites = read.take();
    char *report_path = text_format("%s/report.txt", directory);
    FILE *report = fopen(report_path, "wb");
    if (!report) {
        fprintf(stderr, "vtest: cannot write %s\n", report_path);
        return 1;
    }
    fprintf(report, "sema2 refusal inventory of:%s\n%s", suites,
            inventory_report(tsv, 0));
    fclose(report);
    printf("sema2 refusal inventory of:%s (%s)\n%s", suites, report_path,
           inventory_report(tsv, 25));
    return 0;
}

} // namespace vtest_suite
