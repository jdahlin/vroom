/*
 * vtest check: the driver (check.h): the tree read once, the registry, the selftest.
 */
#include "source-check.h"
#include <algorithm>
#include <string_view>
#include <stdarg.h>
#include <stdio.h>
#include <host/posix.h>
#include "port/fd.h"
#include "port/clock.h"

namespace vtest_check
{

namespace
{

Check *first_check = nullptr;

bool has_suffix_in(const char *name, const Selection &s)
{
    for (size_t i = 0; i < s.suffix_count; i++)
        if (ends_with(name, s.suffixes[i]))
            return true;
    return false;
}

int compare_names(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

/* the files below DIRECTORY (relative to the root) in os.walk order */
void walk(Context &c, const char *directory)
{
    char *full = c.path(directory);
    port::DirList entries(full);
    free(full);
    if (!entries)
        return;
    common::vector<char *> files, directories;
    while (const char *name = entries.next()) {
        if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])))
            continue;
        char *relative = vtest_suite::text_format("%s/%s", directory, name);
        char *absolute = c.path(relative);
        struct stat st = {};
        bool is_directory = stat(absolute, &st) == 0 && S_ISDIR(st.st_mode);
        free(absolute);
        if (is_directory)
            directories.push_back(relative);
        else
            files.push_back(relative);
    }
    qsort(files.data(), files.size(), sizeof(char *), compare_names);
    qsort(directories.data(), directories.size(), sizeof(char *),
          compare_names);
    for (int i = 0; i < std::ssize(files); i++) {
        size_t size = 0;
        char *absolute = c.path(files[i]);
        char *text = vtest_suite::file_text(absolute, &size);
        free(absolute);
        if (text) {
            SourceFile &f = c.tree.emplace_back();
            f.path = files[i];
            f.text = text;
            f.size = size;
        } else {
            free(files[i]);
        }
    }
    for (int i = 0; i < std::ssize(directories); i++) {
        walk(c, directories[i]);
        free(directories[i]);
    }
    free(files.data());
    free(directories.data());
}

void print_output(const Context &c)
{
    if (c.out.n)
        fwrite(c.out.p, 1, c.out.n, stdout);
}

const char *verdict_name(int code)
{
    if (code)
        return "FAIL";
    return "ok";
}

int run_check(Check *check, Context &c)
{
    c.out.n = 0;
    return check->run(c);
}

/* src/test/check/NAME: its own tree and the output it must give */
int selftest(Check *check, Context &c)
{
    char *base = vtest_suite::text_format("src/test/check/%s", check->name);
    char *expected_path = vtest_suite::text_format("%s/expected.txt", base);
    char *absolute = c.path(expected_path);
    size_t length = 0;
    char *expected = vtest_suite::file_text(absolute, &length);
    if (!expected) {
        fprintf(stderr, "vtest check %s --selftest: no %s\n", check->name,
                absolute);
        return 2;
    }
    Context fixture;
    fixture.root = vtest_suite::text_format("%s/%s/tree", c.root, base);
    fixture.check = true;
    fixture.verbose = true;
    fixture.partial = true;
    walk(fixture, "src");
    int code = run_check(check, fixture);
    const char *shown = "";
    if (fixture.out.n)
        shown = fixture.out.p;
    char *actual = vtest_suite::text_format(
        "exit %d\n%.*s", code, static_cast<int>(fixture.out.n), shown);
    int result = 0;
    if (strcmp(actual, expected)) {
        fprintf(stderr,
                "vtest check %s --selftest: output differs from %s\n--- "
                "expected\n%s--- actual\n%s",
                check->name, absolute, expected, actual);
        result = 1;
    } else {
        printf("%s selftest: ok\n", check->name);
    }
    free(actual);
    free(expected);
    free(absolute);
    free(expected_path);
    free(base);
    return result;
}

} // namespace

CheckRegistration::CheckRegistration(Check *check)
{
    Check **tail = &first_check;
    while (*tail)
        tail = &(*tail)->next;
    *tail = check;
}

void Context::print(const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    va_list again;
    va_copy(again, ap);
    int n = vsnprintf(nullptr, 0, format, ap);
    va_end(ap);
    if (n >= 0 && common::buffer_reserve(&out, static_cast<size_t>(n))) {
        vsnprintf(out.p + out.n, static_cast<size_t>(n) + 1, format, again);
        out.n += static_cast<size_t>(n);
    }
    va_end(again);
    common::buffer_append(&out, "\n", 1);
}

char *Context::path(const char *relative) const
{
    return vtest_suite::text_format("%s/%s", root, relative);
}

bool starts_with(const char *text, const char *prefix)
{
    return !strncmp(text, prefix, strlen(prefix));
}

bool ends_with(const char *text, const char *suffix)
{
    size_t n = strlen(text), m = strlen(suffix);
    return n >= m && !memcmp(text + n - m, suffix, m);
}

bool selected(const Selection &s, const char *path)
{
    if (!starts_with(path, s.prefix))
        return false;
    for (size_t i = 0; i < s.skip_count; i++)
        if (starts_with(path, s.skips[i]))
            return false;
    return has_suffix_in(path, s);
}

bool baseline_read(const Context &c, const char *name,
                   common::vector<char *> *lines)
{
    char *relative = vtest_suite::text_format("src/scripts/%s.baseline", name);
    char *absolute = c.path(relative);
    size_t length = 0;
    char *text = vtest_suite::file_text(absolute, &length);
    free(relative);
    free(absolute);
    if (!text)
        return false;
    char *rest = text;
    while (*rest) {
        char *end = strchr(rest, '\n');
        if (end)
            *end = 0;
        if (*rest && *rest != '#')
            lines->push_back(vtest_suite::text_dup(rest));
        if (!end)
            break;
        rest = end + 1;
    }
    free(text);
    return true;
}

char *mask_code(const char *text, size_t n, char fill, int min_char_length,
                bool preprocessor)
{
    char *out = static_cast<char *>(malloc(n + 1));
    memcpy(out, text, n);
    out[n] = 0;
    size_t i = 0;
    while (i < n) {
        char c = text[i];
        size_t end = i;
        if (c == '/' && i + 1 < n && text[i + 1] == '/') {
            end = i;
            while (end < n && text[end] != '\n')
                end++;
        } else if (c == '/' && i + 1 < n && text[i + 1] == '*') {
            size_t j = i + 2;
            while (j + 1 < n && !(text[j] == '*' && text[j + 1] == '/'))
                j++;
            if (j + 1 < n)
                end = j + 2;
        } else if (c == '"' && i > 0 && text[i - 1] == 'R') {
            /* a raw string R"DELIM( ... )DELIM": its text is data, however many lines it has */
            size_t d = i + 1;
            while (d < n && d - i <= 17 && text[d] != '(' && text[d] != '"' &&
                   text[d] != '\n')
                d++;
            if (d < n && text[d] == '(') {
                size_t delimiter = d - (i + 1);
                size_t j = d + 1;
                while (j < n) {
                    if (text[j] == ')' && j + delimiter + 1 < n &&
                        !memcmp(text + j + 1, text + i + 1, delimiter) &&
                        text[j + 1 + delimiter] == '"') {
                        end = j + delimiter + 2;
                        break;
                    }
                    j++;
                }
            }
        } else if (c == '"' || c == '\'') {
            size_t j = i + 1;
            int count = 0;
            bool closed = false;
            while (j < n) {
                if (text[j] == '\\' && j + 1 < n) {
                    j += 2;
                    count++;
                } else if (text[j] == c) {
                    closed = true;
                    break;
                } else if (text[j] == '\n' || text[j] == '\\') {
                    break;
                } else {
                    j++;
                    count++;
                }
            }
            if (c == '\'' && count < min_char_length)
                closed = false;
            if (closed)
                end = j + 1;
        } else if (preprocessor && (i == 0 || text[i - 1] == '\n')) {
            size_t j = i;
            while (j < n && (text[j] == ' ' || text[j] == '\t'))
                j++;
            if (j < n && text[j] == '#') {
                while (j < n) {
                    if (text[j] == '\\' && j + 1 < n && text[j + 1] == '\n')
                        j += 2;
                    else if (text[j] != '\n')
                        j++;
                    else
                        break;
                }
                end = j;
            }
        }
        if (end > i) {
            for (size_t k = i; k < end; k++)
                if (text[k] != '\n')
                    out[k] = fill;
            i = end;
        } else {
            i++;
        }
    }
    return out;
}

int LineCounter::at(size_t p)
{
    if (p < position) {
        position = 0;
        line = 1;
    }
    for (; position < p; position++)
        if (text[position] == '\n')
            line++;
    return line;
}

int check_main(int argc, char **argv)
{
    Context c;
    const char *name = nullptr;
    bool test = false;
    const char *root = getenv("VTEST_ROOT");
    if (root)
        c.root = root;
    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--check"))
            c.check = true;
        else if (!strcmp(a, "--bless"))
            c.bless = true;
        else if (!strcmp(a, "--list"))
            c.list = true;
        else if (!strcmp(a, "-v"))
            c.verbose = true;
        else if (!strcmp(a, "--selftest"))
            test = true;
        else if (!strcmp(a, "--report"))
            c.report = true;
        else if (!strcmp(a, "-j") && i + 1 < argc)
            c.jobs = atoi(argv[++i]);
        else if (!strcmp(a, "--checks") && i + 1 < argc)
            c.checks = argv[++i];
        else if (!strcmp(a, "--lines") && i + 1 < argc)
            c.lines = atoi(argv[++i]);
        else if (!strcmp(a, "--root") && i + 1 < argc)
            c.root = argv[++i];
        else if (!name)
            name = a;
        else
            c.files.push_back(argv[i]);
    }
    if (!name) {
        fprintf(stderr, "usage: vtest --check NAME[,NAME...]|all [--check] "
                        "[--bless] [--list] [-v] "
                        "[--selftest] [--root DIR] [FILE...]\nchecks:\n");
        for (Check *k = first_check; k; k = k->next)
            fprintf(stderr, "  %-18s %s\n", k->name, k->about);
        return 2;
    }
    if (!strcmp(argv[1], "gen")) /* vtest --gen NAME is the check gen-NAME */
        name = vtest_suite::text_format("gen-%s", name);
    bool all = !strcmp(name, "all");
    common::Owned<common::vector<const Check *>> chosen;
    for (std::string_view names = name; !all && !names.empty();) {
        std::string_view one = names.substr(0, names.find(','));
        names.remove_prefix(std::min(one.size() + 1, names.size()));
        Check *k = first_check;
        while (k && one != k->name)
            k = k->next;
        if (!k) {
            fprintf(stderr, "vtest check: no check %.*s\n",
                    static_cast<int>(one.size()), one.data());
            return 2;
        }
        chosen.push_back(k);
    }
    double started = port::clock_seconds();
    if (!test)
        walk(c, "src");
    double read = port::clock_seconds() - started;
    int failed = 0;
    for (Check *k = first_check; k; k = k->next) {
        if (all) {
            if (!k->in_all)
                continue;
            c.check = true;
        } else if (!std::ranges::contains(chosen, k)) {
            continue;
        }
        double begun = port::clock_seconds();
        int code = 0;
        if (test) {
            code = selftest(k, c);
        } else {
            code = run_check(k, c);
            print_output(c);
        }
        if (all)
            printf("%s: %s, %.3f s\n", k->name, verdict_name(code),
                   port::clock_seconds() - begun);
        if (code)
            failed++;
    }
    if (all)
        printf("check all: %d failed (the tree read in %.3f s)\n", failed,
               read);
    return verdict(failed > 0);
}

static void print_line(Context &c, const SourceFile &f, size_t position,
                       int line)
{
    const char *first = f.text + position, *last = first;
    while (first > f.text && first[-1] != '\n')
        first--;
    while (*last && *last != '\n')
        last++;
    first = skip_space(first, last);
    c.print("%s:%d: %.*s", f.path, line, static_cast<int>(last - first), first);
}

int refuse_code(Context &c, const ForbiddenCode &rule)
{
    const std::array skipped = {"src/test/", "src/headers/", "src/runtime/",
                                "src/third_party/", rule.header};
    constexpr std::array<const char *, 3> suffixes = {".cpp", ".h", ".inc"};
    Selection s{.prefix = "src/",
                .suffixes = suffixes.data(),
                .suffix_count = suffixes.size(),
                .skips = skipped.data(),
                .skip_count = skipped.size()};
    int found = 0;
    bool outdated = false;
    common::Owned<common::vector<size_t>> places;
    for (const SourceFile &f : c.tree) {
        if (!selected(s, f.path))
            continue;
        places.clear();
        char *code = mask_code(f.text, f.size, ' ', 1, false);
        rule.find(code, code + f.size, &places);
        free(code);
        int allowed = 0;
        for (const Exception &e : rule.exceptions)
            if (!strcmp(e.path, f.path))
                allowed = e.places;
        auto count = static_cast<int>(places.size());
        if (count < allowed) {
            c.print("%s: %d places, its row in %s says %d", f.path, count,
                    rule.source, allowed);
            outdated = true;
        }
        if (count <= allowed)
            continue;
        LineCounter lines = {.text = f.text};
        for (size_t place : places)
            print_line(c, f, place, lines.at(place));
        found += count - allowed;
    }
    for (const Exception &e : rule.exceptions) {
        if (c.partial || std::ranges::any_of(c.tree, [&](const SourceFile &f) {
                return !strcmp(f.path, e.path);
            }))
            continue;
        c.print("%s: no such file, but a row in %s", e.path, rule.source);
        outdated = true;
    }
    if (found)
        c.print("%s: %d %s: %s", rule.name, found, rule.what, rule.instead);
    else
        c.print("%s: 0 %s", rule.name, rule.what);
    return verdict(found || outdated);
}

} // namespace vtest_check
