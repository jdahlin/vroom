/*
 * vtest --gen parse-examples [--check] [--extract] [--add LABEL...] [--list [CLAUSE]]: the
 * standard's examples as test files for the C++ parser.
 *
 *   vtest --gen parse-examples                 write every annotated example
 *   vtest --gen parse-examples --check         ... compare instead of writing
 *   vtest --gen parse-examples --add LABEL...  annotate a subclause's examples
 *   vtest --gen parse-examples --extract       the edits from edited files
 *   vtest --gen parse-examples --list [CLAUSE] examples per subclause
 *
 * Each code block of an example in work/spec/cxx-spec/CLAUSE/LABEL.md becomes
 * work/spec/parse-examples/LABEL/N.cpp, N counting the subclause's examples from 1 (the
 * standard's own numbering), which the parse harness runs.  They are not in the tree, as the
 * standard's text is not (no licence to redistribute it): what is ours is
 * src/test/cxx/parse/spec/LABEL/N.edits, a line per edit
 *
 *     LINE OP TEXT
 *
 * with OP one of `needs` and `status` (the file's second and third lines), `append` (TEXT after
 * line LINE of the standard's example, as rendered here), `insert` (a line TEXT before line LINE;
 * one past the end appends) and `blank` (TEXT in place of the blank line LINE).  Every example
 * with an edits file is written; a subclause without one is not a test yet.
 *
 * A file starts with where it is from and two lines to fill in by hand once the step that parses
 * it is written; every line the standard marks as an error gets one of `// syntax-error` or
 * `// semantic` appended, replacing status: unannotated.  Edit the files in
 * work/spec/parse-examples, then --extract writes the edits back; an edit that changes the
 * standard's own lines is refused.
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include <host/posix.h>
#include "port/fd.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct Example {
    int number = 0;
    int paragraph = 0;
    char *code = nullptr;
};

struct Rendered {
    char *name = nullptr;
    char *text = nullptr;
};

struct Edit {
    int line = 0;
    char *op = nullptr;
    char *text = nullptr;
};

struct TableEntry {
    char *key = nullptr;
    common::vector<Edit> edits;
};

struct State {
    Context *c = nullptr;
    char *spec = nullptr;  /* cxx-spec */
    char *out = nullptr;   /* parse-examples */
    char *table = nullptr; /* the directory of the edits */
    common::vector<TableEntry> entries;
    common::vector<char *> cache_labels;
    common::vector<common::vector<Rendered>> cache;
};

State state;

bool string_less(char *a, char *b)
{
    return strcmp(a, b) < 0;
}

char *dup_n(const char *s, size_t n)
{
    char *r = static_cast<char *>(malloc(n + 1));
    memcpy(r, s, n);
    r[n] = 0;
    return r;
}

/* text.split('\n') */
common::vector<char *> split_nl(const char *text)
{
    common::vector<char *> out;
    const char *p = text;
    for (;;) {
        const char *e = strchr(p, '\n');
        if (!e) {
            out.push_back(vtest_suite::text_dup(p));
            break;
        }
        out.push_back(dup_n(p, static_cast<size_t>(e - p)));
        p = e + 1;
    }
    return out;
}

char *join_nl(common::vector<char *> lines)
{
    size_t total = 1;
    for (int i = 0; i < std::ssize(lines); i++)
        total += strlen(lines[i]) + 1;
    char *r = static_cast<char *>(malloc(total));
    size_t at = 0;
    for (int i = 0; i < std::ssize(lines); i++) {
        if (i)
            r[at++] = '\n';
        size_t l = strlen(lines[i]);
        memcpy(r + at, lines[i], l);
        at += l;
    }
    r[at] = 0;
    return r;
}

bool blank_line(const char *s)
{
    for (; *s; s++)
        if (!(*s == ' ' || *s == '\t' || *s == '\r' || *s == '\f' ||
              *s == '\v'))
            return false;
    return true;
}

void make_dirs(const char *path)
{
    char *copy = vtest_suite::text_dup(path);
    for (char *p = copy + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(copy, 0777);
            *p = '/';
        }
    }
    mkdir(copy, 0777);
}

void remove_tree(const char *path)
{
    port::DirList entries(path);
    if (!entries)
        return;
    while (const char *name = entries.next()) {
        if (!strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        char *child = vtest_suite::text_format("%s/%s", path, name);
        struct stat st = {};
        if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode))
            remove_tree(child);
        else
            unlink(child);
    }
    rmdir(path);
}

common::vector<char *> list_dir(const char *dir, bool directories)
{
    common::vector<char *> names;
    port::DirList entries(dir);
    if (!entries)
        return names;
    while (const char *name = entries.next()) {
        if (name[0] == '.')
            continue;
        char *path = vtest_suite::text_format("%s/%s", dir, name);
        struct stat st = {};
        bool is_dir = stat(path, &st) == 0 && S_ISDIR(st.st_mode);
        if (is_dir == directories)
            names.push_back(vtest_suite::text_dup(name));
    }
    std::sort(names.begin(), names.end(), string_less);
    return names;
}

/* SPEC/DIR/LABEL.md for the first directory that has it */
char *subclause_path(Context &c, const char *label)
{
    common::vector<char *> dirs = list_dir(state.spec, true);
    for (int i = 0; i < std::ssize(dirs); i++) {
        char *path =
            vtest_suite::text_format("%s/%s/%s.md", state.spec, dirs[i], label);
        if (access(path, 0) == 0)
            return path;
    }
    c.print("cxx-spec-examples: no subclause [%s] in work/spec/cxx-spec",
            label);
    return nullptr;
}

common::vector<Example> examples(const char *path)
{
    common::vector<Example> out;
    size_t length = 0;
    char *text = vtest_suite::file_text(path, &length);
    if (!text)
        return out;
    common::vector<char *> lines = split_nl(text);
    int paragraph = 0, number = 0;
    bool in_example = false;
    int i = 0;
    while (i < std::ssize(lines)) {
        const char *line = lines[i];
        if (line[0] == '*' && line[1] == '*' && line[2] >= '0' &&
            line[2] <= '9') {
            const char *d = line + 2;
            int v = 0;
            while (*d >= '0' && *d <= '9')
                v = v * 10 + (*d++ - '0');
            if (d[0] == '*' && d[1] == '*')
                paragraph = v;
        }
        for (const char *p = line; *p;) {
            if (!strncmp(p, "[*Example", 9)) {
                const char *q = p + 9;
                int n = 1;
                bool ok = true;
                if (*q == ' ') {
                    const char *d = q + 1;
                    if (*d >= '0' && *d <= '9') {
                        n = 0;
                        while (*d >= '0' && *d <= '9')
                            n = n * 10 + (*d++ - '0');
                        q = d;
                    } else {
                        ok = false;
                    }
                }
                if (ok && q[0] == '*' && q[1] == ':') {
                    in_example = true;
                    number = n;
                    p = q + 2;
                    continue;
                }
            } else if (!strncmp(p, "\xe2\x80\x94 *end example*]", 18)) {
                in_example = false;
                p += 18;
                continue;
            }
            p++;
        }
        if (starts_with(line, "```cpp") && in_example) {
            int j = i + 1;
            common::vector<char *> code;
            while (j < std::ssize(lines) && !starts_with(lines[j], "```")) {
                code.push_back(lines[j]);
                j++;
            }
            Example &e = out.emplace_back();
            e.number = number;
            e.paragraph = paragraph;
            e.code = join_nl(code);
            i = j;
        }
        i++;
    }
    return out;
}

bool has_error_comment(const char *line)
{
    const char *slash = strstr(line, "//");
    if (!slash)
        return false;
    const char *p = slash + 2;
    for (; *p; p++) {
        if (p > line && is_word(p[-1]))
            continue;
        if (!strncasecmp(p, "error", 5) && !is_word(p[5]))
            return true;
        if (!strncasecmp(p, "ill-formed", 10) && !is_word(p[10]))
            return true;
    }
    return false;
}

char *rstrip(const char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' ||
                 s[n - 1] == '\r' || s[n - 1] == '\f' || s[n - 1] == '\v'))
        n--;
    return dup_n(s, n);
}

char *render(const char *label, const char *path, int number, int paragraph,
             const char *code, int part)
{
    const char *rel = path + strlen(state.spec) + 1;
    char *name = vtest_suite::text_format("Example %d", number);
    if (part)
        name = vtest_suite::text_format("%s, part %d", name, part);
    const char *status = "// status: well-formed (as far as the example says)";
    common::vector<char *> lines = split_nl(code);
    for (int i = 0; i < std::ssize(lines); i++)
        if (has_error_comment(lines[i]))
            status = "// status: unannotated (mark each error line // "
                     "syntax-error or // semantic)";
    return vtest_suite::text_format(
        "// [%s] %s (paragraph %d), work/spec/cxx-spec/%s\n"
        "// needs: (the step whose grammar parses it)\n%s\n\n%s\n",
        label, name, paragraph, rel, status, rstrip(code));
}

/* the examples of a subclause, as the standard has them; null if there is no such subclause */
common::vector<Rendered> *rendered(Context &c, const char *label)
{
    for (int i = 0; i < std::ssize(state.cache_labels); i++)
        if (!strcmp(state.cache_labels[i], label))
            return &state.cache[i];
    char *path = subclause_path(c, label);
    if (!path)
        return nullptr;
    common::vector<Example> list = examples(path);
    common::vector<int> seen_numbers;
    common::vector<int> seen_counts;
    common::vector<Rendered> out;
    for (int i = 0; i < std::ssize(list); i++) {
        int slot = -1;
        for (int k = 0; k < std::ssize(seen_numbers); k++)
            if (seen_numbers[k] == list[i].number)
                slot = k;
        if (slot < 0) {
            seen_numbers.push_back(list[i].number);
            seen_counts.push_back(0);
            slot = static_cast<int>(seen_numbers.size()) - 1;
        }
        int part = ++seen_counts[slot];
        char *name = nullptr;
        if (part > 1)
            name = vtest_suite::text_format("%d.%d.cpp", list[i].number, part);
        else
            name = vtest_suite::text_format("%d.cpp", list[i].number);
        int shown = 0;
        if (part > 1)
            shown = part;
        Rendered *existing = nullptr;
        for (int k = 0; k < std::ssize(out); k++)
            if (!strcmp(out[k].name, name))
                existing = &out[k];
        char *text = render(label, path, list[i].number, list[i].paragraph,
                            list[i].code, shown);
        if (existing) {
            existing->text = text;
        } else {
            Rendered &r = out.emplace_back();
            r.name = name;
            r.text = text;
        }
    }
    state.cache_labels.push_back(vtest_suite::text_dup(label));
    state.cache.push_back(out);
    return &state.cache.back();
}

/* the example of a table key "LABEL/N.cpp": null (and a message) if there is none */
char *base_of(Context &c, const char *key)
{
    const char *slash = strchr(key, '/');
    if (!slash) {
        c.print("src/test/cxx/parse/spec/%s is no example", key);
        return nullptr;
    }
    char *label = dup_n(key, static_cast<size_t>(slash - key));
    common::vector<Rendered> *list = rendered(c, label);
    if (!list)
        return nullptr;
    for (int i = 0; i < std::ssize(*list); i++)
        if (!strcmp((*list)[i].name, slash + 1))
            return (*list)[i].text;
    c.print("src/test/cxx/parse/spec: %s is no example of [%s]", key, label);
    return nullptr;
}

TableEntry *entry_for(const char *key, bool create)
{
    for (int i = 0; i < std::ssize(state.entries); i++)
        if (!strcmp(state.entries[i].key, key))
            return &state.entries[i];
    if (!create)
        return nullptr;
    TableEntry &e = state.entries.emplace_back();
    e.key = vtest_suite::text_dup(key);
    return &state.entries.back();
}

/* the table's order of keys: label, then the numbers of the file name */
bool key_less(const TableEntry &x, const TableEntry &y)
{
    const char *ka = x.key, *kb = y.key;
    const char *sa = strchr(ka, '/'), *sb = strchr(kb, '/');
    auto la = static_cast<size_t>(sa - ka);
    auto lb = static_cast<size_t>(sb - kb);
    int c = strncmp(ka, kb, std::min(la, lb));
    if (c)
        return c < 0;
    if (la != lb)
        return la < lb;
    const char *pa = sa + 1, *pb = sb + 1;
    for (;;) {
        long na = strtol(pa, nullptr, 10), nb = strtol(pb, nullptr, 10);
        if (na != nb)
            return na < nb;
        const char *da = strchr(pa, '.'), *db = strchr(pb, '.');
        /* ".cpp" ends the numbers: a name with more numbers is longer */
        bool more_a = da && da[1] >= '0' && da[1] <= '9';
        bool more_b = db && db[1] >= '0' && db[1] <= '9';
        if (!more_a || !more_b)
            return !more_a && more_b;
        pa = da + 1;
        pb = db + 1;
    }
}

/* src/test/cxx/parse/spec/LABEL/N.edits for the key "LABEL/N.cpp" */
char *edits_path(const char *key)
{
    return vtest_suite::text_format("%s/%.*s.edits", state.table,
                                    static_cast<int>(strlen(key) - 4), key);
}

bool edits_read(Context &c, const char *label, const char *name)
{
    char *path = vtest_suite::text_format("%s/%s/%s", state.table, label, name);
    size_t length = 0;
    char *text = vtest_suite::file_text(path, &length);
    if (!text) {
        c.print("%s: cannot read", path);
        return false;
    }
    char *key = vtest_suite::text_format(
        "%s/%.*s.cpp", label, static_cast<int>(strlen(name) - strlen(".edits")),
        name);
    TableEntry *entry = entry_for(key, true);
    common::vector<char *> lines = split_nl(text);
    for (int n = 0; n < std::ssize(lines); n++) {
        char *line = lines[n];
        if (!*line)
            continue;
        char *op = strchr(line, ' ');
        char *edit = nullptr;
        if (op)
            edit = strchr(op + 1, ' ');
        bool ok = edit != nullptr;
        if (ok) {
            *op++ = 0;
            *edit++ = 0;
            ok = !strcmp(op, "needs") || !strcmp(op, "status") ||
                 !strcmp(op, "append") || !strcmp(op, "insert") ||
                 !strcmp(op, "blank");
        }
        if (!ok) {
            c.print("src/test/cxx/parse/spec/%s/%s:%d: not LINE OP TEXT", label,
                    name, n + 1);
            return false;
        }
        Edit &e = entry->edits.emplace_back();
        e.line = atoi(line);
        e.op = op;
        e.text = edit;
    }
    return true;
}

bool read_table(Context &c)
{
    for (char *label : list_dir(state.table, true)) {
        char *directory = vtest_suite::text_format("%s/%s", state.table, label);
        for (char *name : list_dir(directory, false))
            if (ends_with(name, ".edits") && !edits_read(c, label, name))
                return false;
    }
    std::sort(state.entries.begin(), state.entries.end(), key_less);
    return true;
}

/* base with the table's edits; null (and a message) on a bad one */
char *apply(Context &c, const char *base, const TableEntry &entry)
{
    common::vector<char *> lines = split_nl(base);
    common::vector<Edit> inserts;
    TableEntry copy = entry;
    for (int i = 0; i < std::ssize(copy.edits); i++) {
        Edit e = copy.edits[i];
        if (!strcmp(e.op, "needs")) {
            lines[1] = vtest_suite::text_format("// needs: %s", e.text);
        } else if (!strcmp(e.op, "status")) {
            lines[2] = vtest_suite::text_format("// status: %s", e.text);
        } else if (!strcmp(e.op, "append")) {
            if (e.line < 1 || e.line > std::ssize(lines)) {
                c.print("%s: line %d is outside the example", entry.key,
                        e.line);
                return nullptr;
            }
            lines[e.line - 1] =
                vtest_suite::text_format("%s%s", lines[e.line - 1], e.text);
        } else if (!strcmp(e.op, "blank")) {
            if (e.line < 1 || e.line > std::ssize(lines) ||
                !blank_line(lines[e.line - 1])) {
                c.print("%s: line %d is not blank in the standard's example",
                        entry.key, e.line);
                return nullptr;
            }
            lines[e.line - 1] = e.text;
        } else {
            inserts.push_back(e);
        }
    }
    common::vector<char *> out;
    for (int i = 0; i < std::ssize(lines); i++) {
        for (int k = 0; k < std::ssize(inserts); k++)
            if (inserts[k].line == i + 1)
                out.push_back(inserts[k].text);
        out.push_back(lines[i]);
    }
    return join_nl(out);
}

char *py_repr(const char *s)
{
    bool single = strchr(s, '\'') != nullptr;
    bool dbl = strchr(s, '"') != nullptr;
    char quote = '\'';
    if (single && !dbl)
        quote = '"';
    size_t n = strlen(s);
    char *r = static_cast<char *>(malloc(n * 2 + 3));
    size_t k = 0;
    r[k++] = quote;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '\\' || s[i] == quote)
            r[k++] = '\\';
        r[k++] = s[i];
    }
    r[k++] = quote;
    r[k] = 0;
    return r;
}

/* the table's edits that turn base into mine; false (and a message) on an edit of the standard's lines */
bool diff(Context &c, const char *base, const char *mine, const char *where,
          common::vector<Edit> *edits)
{
    common::vector<char *> a = split_nl(base), b = split_nl(mine);
    if (std::ssize(b) < 3) {
        c.print("%s: the first three lines are not the header", where);
        return false;
    }
    if (starts_with(b[1], "// needs: ")) {
        Edit &e = edits->emplace_back();
        e.line = 2;
        e.op = vtest_suite::text_dup("needs");
        e.text = b[1] + strlen("// needs: ");
    }
    if (starts_with(b[2], "// status: ") && strcmp(b[2], a[2])) {
        Edit &e = edits->emplace_back();
        e.line = 3;
        e.op = vtest_suite::text_dup("status");
        e.text = b[2] + strlen("// status: ");
    }
    if (strcmp(a[0], b[0]) || !starts_with(b[1], "// needs: ") ||
        !starts_with(b[2], "// status: ")) {
        c.print("%s: the first three lines are not the header", where);
        return false;
    }
    int j = 3;
    for (int i = 3; i < std::ssize(a); i++) {
        const char *x = a[i];
        if (i == std::ssize(a) - 1) {
            while (j < std::ssize(b) - 1) {
                Edit &e = edits->emplace_back();
                e.line = i + 1;
                e.op = vtest_suite::text_dup("insert");
                e.text = b[j];
                j++;
            }
            if (!(j == std::ssize(b) - 1 && !*b[j])) {
                c.print("%s: does not end in a newline", where);
                return false;
            }
            break;
        }
        if (blank_line(x)) {
            if (j < std::ssize(b) && strcmp(b[j], x)) {
                Edit &e = edits->emplace_back();
                e.line = i + 1;
                e.op = vtest_suite::text_dup("blank");
                e.text = b[j];
            }
            j++;
            continue;
        }
        while (j < std::ssize(b) && !starts_with(b[j], x)) {
            Edit &e = edits->emplace_back();
            e.line = i + 1;
            e.op = vtest_suite::text_dup("insert");
            e.text = b[j];
            j++;
        }
        if (j == std::ssize(b)) {
            c.print("%s: the standard's line %s is missing", where, py_repr(x));
            return false;
        }
        if (strcmp(b[j], x)) {
            Edit &e = edits->emplace_back();
            e.line = i + 1;
            e.op = vtest_suite::text_dup("append");
            e.text = b[j] + strlen(x);
        }
        j++;
    }
    return true;
}

void write_table(Context &c, const common::vector<TableEntry> &entries)
{
    remove_tree(state.table);
    mkdir(state.table, 0777);
    for (const TableEntry &entry : entries) {
        char *path = edits_path(entry.key);
        char *slash = strrchr(path, '/');
        *slash = 0;
        mkdir(path, 0777);
        *slash = '/';
        FILE *f = fopen(path, "w");
        if (!f) {
            c.print("%s: cannot write", path);
            return;
        }
        for (const Edit &edit : entry.edits)
            fprintf(f, "%d %s %s\n", edit.line, edit.op, edit.text);
        fclose(f);
    }
}

char *file_or_null(const char *path)
{
    size_t length = 0;
    return vtest_suite::file_text(path, &length);
}

int run_parse_examples(Context &c)
{
    bool extract = false;
    bool list = c.list;
    const char *list_clause = "";
    common::vector<char *> add;
    for (int i = 0; i < std::ssize(c.files); i++) {
        const char *a = c.files[i];
        if (!strcmp(a, "--extract")) {
            extract = true;
        } else if (c.list && strncmp(a, "--", 2) && add.empty()) {
            list_clause = a;
        } else if (!strcmp(a, "--add")) {
            while (i + 1 < std::ssize(c.files) &&
                   strncmp(c.files[i + 1], "--", 2))
                add.push_back(c.files[++i]);
        }
    }
    const char *env = getenv("VCC_SPEC");
    char *spec_dir = nullptr;
    if (env && *env)
        spec_dir = vtest_suite::text_dup(env);
    else
        spec_dir = vtest_suite::text_format("%s/work/spec", c.root);
    state.c = &c;
    state.spec = vtest_suite::text_format("%s/cxx-spec", spec_dir);
    state.out = vtest_suite::text_format("%s/parse-examples", spec_dir);
    state.table = c.path("src/test/cxx/parse/spec");
    char *readme = vtest_suite::text_format("%s/README.md", state.spec);
    if (access(readme, 0) != 0) {
        c.print("cxx-spec-examples: no %s; src/scripts/fetch-testsuites.sh "
                "spec makes it",
                state.spec);
        return 1;
    }
    if (list) {
        int total = 0;
        common::vector<char *> paths;
        common::vector<char *> dirs = list_dir(state.spec, true);
        for (int i = 0; i < std::ssize(dirs); i++) {
            if (*list_clause && strcmp(list_clause, dirs[i]))
                continue;
            char *dir = vtest_suite::text_format("%s/%s", state.spec, dirs[i]);
            common::vector<char *> names = list_dir(dir, false);
            for (int k = 0; k < std::ssize(names); k++)
                if (ends_with(names[k], ".md"))
                    paths.push_back(
                        vtest_suite::text_format("%s/%s", dir, names[k]));
        }
        std::sort(paths.begin(), paths.end(), string_less);
        for (int i = 0; i < std::ssize(paths); i++) {
            const char *rel = paths[i] + strlen(state.spec) + 1;
            if (starts_with(rel, "gram") || starts_with(rel, "lib"))
                continue;
            int n = static_cast<int>(examples(paths[i]).size());
            if (n) {
                total += n;
                const char *base = strrchr(paths[i], '/') + 1;
                c.print("%4d %.*s", n, static_cast<int>(strlen(base) - 3),
                        base);
            }
        }
        c.print("%4d code blocks in examples", total);
        return 0;
    }
    if (!read_table(c))
        return 1;
    if (!add.empty()) {
        for (int i = 0; i < std::ssize(add); i++) {
            common::vector<Rendered> *list_of = rendered(c, add[i]);
            if (!list_of)
                return 1;
            for (int k = 0; k < std::ssize(*list_of); k++) {
                char *key = vtest_suite::text_format("%s/%s", add[i],
                                                     (*list_of)[k].name);
                if (entry_for(key, false))
                    continue;
                TableEntry *e = entry_for(key, true);
                Edit &needs = e->edits.emplace_back();
                needs.line = 2;
                needs.op = vtest_suite::text_dup("needs");
                needs.text =
                    vtest_suite::text_dup("(the step whose grammar parses it)");
                common::vector<char *> lines = split_nl((*list_of)[k].text);
                Edit &status = e->edits.emplace_back();
                status.line = 3;
                status.op = vtest_suite::text_dup("status");
                status.text = lines[2] + strlen("// status: ");
                c.print("%s", key);
            }
        }
        write_table(c, state.entries);
        extract = false;
    }
    if (extract) {
        common::vector<TableEntry> fresh;
        common::vector<char *> labels = list_dir(state.out, true);
        for (int i = 0; i < std::ssize(labels); i++) {
            char *dir = vtest_suite::text_format("%s/%s", state.out, labels[i]);
            common::vector<char *> names = list_dir(dir, false);
            for (int k = 0; k < std::ssize(names); k++) {
                if (!ends_with(names[k], ".cpp"))
                    continue;
                char *path = vtest_suite::text_format("%s/%s", dir, names[k]);
                char *key =
                    vtest_suite::text_format("%s/%s", labels[i], names[k]);
                char *base = base_of(c, key);
                if (!base)
                    return 1;
                char *mine = file_or_null(path);
                if (!mine)
                    return 1;
                TableEntry e;
                e.key = key;
                if (!diff(c, base, mine, path, &e.edits))
                    return 1;
                fresh.push_back(e);
            }
        }
        write_table(c, fresh);
        c.print("src/test/cxx/parse/spec: %d files",
                static_cast<int>(fresh.size()));
        return 0;
    }
    int status = 0;
    if (!c.check)
        remove_tree(state.out);
    for (int i = 0; i < std::ssize(state.entries); i++) {
        TableEntry entry = state.entries[i];
        char *base = base_of(c, entry.key);
        if (!base)
            return 1;
        char *text = apply(c, base, entry);
        if (!text)
            return 1;
        char *target = vtest_suite::text_format("%s/%s", state.out, entry.key);
        if (c.check) {
            char *current = file_or_null(target);
            if (!current || strcmp(current, text)) {
                c.print("%s: not what the table and the standard give", target);
                status = 1;
            }
            continue;
        }
        char *dir = vtest_suite::text_dup(target);
        *strrchr(dir, '/') = 0;
        make_dirs(dir);
        FILE *f = fopen(target, "w");
        if (!f)
            return 2;
        fputs(text, f);
        fclose(f);
    }
    if (!c.check)
        c.print("cxx-spec-examples: %d files -> %s",
                static_cast<int>(state.entries.size()), state.out);
    return status;
}

Check gen_parse_examples = {
    .name = "gen-parse-examples",
    .about =
        "work/spec/parse-examples: the standard's examples as parser tests",
    .run = run_parse_examples,
    .in_all = false};
CheckRegistration gen_parse_examples_registration(&gen_parse_examples);

} // namespace

} // namespace vtest_check
