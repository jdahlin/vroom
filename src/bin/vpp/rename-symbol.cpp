/*
 * vpp --rename-symbol FILE LINE:BYTE_COLUMN NEW [--commands F] [-j N]
 *
 * Renames one C++ entity in every translation unit of a
 * compile_commands.json (doc/vref.md) and prints the patch on stdout.  It is
 * vref's rename-symbol, run in this process:
 *
 *   1. every translation unit, on the shared pool (port/task.h), through
 *      driver_job_run with -fcxx-dump=bindings -fcxx-dump-names=OLD,NEW: a
 *      line per token spelled OLD or NEW, with its role and its entity's key
 *      (frontend/cplusplus/dump/analysis.cpp);
 *   2. the selected token's key; each token bound to it in any translation
 *      unit is renamed, a header's once.  Refused: a macro expansion names
 *      the entity, a token is bound to another entity too, another spelling
 *      names it, a token spelled OLD is bound in no translation unit;
 *   3. the translation units that read an edited file run again, reading
 *      the edited text (cplusplus_source_overlay_set): each must compile, and
 *      its lines must be its first pass's with the offsets moved by the
 *      edits and the renamed tokens spelled NEW;
 *   4. a unified diff of the edited files, paths relative to the current
 *      directory, for git apply.
 *
 * The front end reads every file afresh (no cache across translation units),
 * so the overlay is all the second pass needs.  Exit status 0 with the patch,
 * 1 with a reason on stderr.
 */
#include <array>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rename-symbol.h"
#include "common/buffer.h"
#include "common/vector.h"
#include "driver/driver.h"
#include "frontend/cplusplus/compile.h"
#include "port/task.h"

namespace
{

/* a refusal: the reason on stderr, exit 1 */
[[noreturn]] void refuse(const char *format, ...)
{
    va_list a;
    va_start(a, format);
    fputs("vpp: rename-symbol: ", stderr);
    vfprintf(stderr, format, a);
    fputc('\n', stderr);
    va_end(a);
    exit(1);
}

/* a growable array of trivially copyable T (realloc, never shrunk) */
template <typename T> struct array {
    T *items = nullptr;
    size_t count = 0, capacity = 0;

    T &append(const T &x)
    {
        VVECTOR_NEED(items, count, capacity, 1);
        items[count] = x;
        return items[count++];
    }
    T &operator[](size_t i) const
    {
        return items[i];
    }
};

char *copy_of(const char *s, size_t n)
{
    char *p = static_cast<char *>(malloc(n + 1));
    if (!p)
        refuse("out of memory");
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

/* a whole file, NUL-terminated (length without it) */
char *file_read(const char *path, size_t *length)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st))
        refuse("cannot read %s: %s", path, strerror(errno));
    auto n = static_cast<size_t>(st.st_size);
    char *p = static_cast<char *>(malloc(n + 1));
    if (!p)
        refuse("out of memory");
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, p + got, n - got);
        if (r <= 0)
            refuse("cannot read %s", path);
        got += static_cast<size_t>(r);
    }
    close(fd);
    p[n] = 0;
    *length = n;
    return p;
}

/* ---- compile_commands.json: an array of objects, of which "directory",
   "file" and "arguments" (an array of strings) are read ---- */

struct command {
    const char *directory = nullptr, *file = nullptr;
    array<const char *> arguments;
};

struct json_reader {
    const char *at, *end;

    void space()
    {
        while (at < end &&
               (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t'))
            at++;
    }
    bool take(char c)
    {
        space();
        if (at < end && *at == c) {
            at++;
            return true;
        }
        return false;
    }
    void expect(char c)
    {
        if (!take(c))
            refuse("compile commands: '%c' expected", c);
    }
    /* a string, its escapes undone */
    const char *string()
    {
        expect('"');
        common::Buffer b = {};
        while (at < end && *at != '"') {
            char c = *at++;
            if (c == '\\' && at < end) {
                c = *at++;
                if (c == 'n')
                    c = '\n';
                else if (c == 't')
                    c = '\t';
                else if (c == 'u') {
                    /* (only the ASCII ones occur in compile commands) */
                    if (end - at < 4)
                        refuse("compile commands: bad \\u escape");
                    char hex[5] = {at[0], at[1], at[2], at[3], 0};
                    c = static_cast<char>(strtol(hex, nullptr, 16));
                    at += 4;
                }
            }
            common::buffer_append(&b, &c, 1);
        }
        expect('"');
        const char *s = copy_of("", 0);
        if (b.p)
            s = copy_of(b.p, b.n);
        free(b.p);
        return s;
    }
    /* any value, not kept */
    void skip()
    {
        space();
        if (at < end && *at == '"') {
            string();
            return;
        }
        if (take('[')) {
            if (take(']'))
                return;
            do
                skip();
            while (take(','));
            expect(']');
            return;
        }
        if (take('{')) {
            if (take('}'))
                return;
            do {
                string();
                expect(':');
                skip();
            } while (take(','));
            expect('}');
            return;
        }
        while (at < end && *at != ',' && *at != ']' && *at != '}')
            at++;
    }
};

array<command> commands_read(const char *path)
{
    size_t n;
    char *text = file_read(path, &n);
    json_reader r{.at = text, .end = text + n};
    array<command> commands;
    r.expect('[');
    if (r.take(']'))
        return commands;
    do {
        command c;
        r.expect('{');
        if (!r.take('}')) {
            do {
                const char *key = r.string();
                r.expect(':');
                if (!strcmp(key, "directory"))
                    c.directory = r.string();
                else if (!strcmp(key, "file"))
                    c.file = r.string();
                else if (!strcmp(key, "arguments")) {
                    r.expect('[');
                    if (!r.take(']')) {
                        do
                            c.arguments.append(r.string());
                        while (r.take(','));
                        r.expect(']');
                    }
                } else
                    r.skip();
            } while (r.take(','));
            r.expect('}');
        }
        if (!c.directory || !c.file || !c.arguments.count)
            refuse("%s: a command without directory, file or arguments", path);
        commands.append(c);
    } while (r.take(','));
    r.expect(']');
    return commands;
}

/* ---- the passes ---- */

/* the options of a compile command left out of the bindings' run */
bool dropped(const char *a, bool *with_value)
{
    static const auto valued =
        std::to_array<const char *const>({"-o", "-MF", "-MT", "-MQ"});
    static const auto alone = std::to_array<const char *const>(
        {"-c", "-MMD", "-MD", "-MP", "-M", "-MM", "-Werror", "-fsyntax-only"});
    *with_value = false;
    for (const char *v : valued)
        if (!strcmp(a, v)) {
            *with_value = true;
            return true;
        }
    for (const char *v : alone)
        if (!strcmp(a, v))
            return true;
    return !strncmp(a, "-W", 2) || !strncmp(a, "-O", 2) ||
           !strncmp(a, "-march=", 7) || !strncmp(a, "-mtune=", 7);
}

/* one line of a translation unit's bindings, its paths real */
struct record {
    uint32_t file; /* in the path table */
    uint32_t offset;
    bool renamed;      /* spelled NEW, not OLD */
    char role;         /* u(se), d(eclaration), e(xpanded), n (unbound) */
    uint32_t key_file; /* UINT32_MAX: no key */
    uint32_t key_offset;
};

struct job {
    const command *c;
    array<const char *> argv;
    int status = 0;
    char *output = nullptr, *errors = nullptr;
    size_t output_length = 0, errors_length = 0;
    array<record> first, second;
    bool again = false; /* reads an edited file: run in the second pass */
    /* the build's dependency file (-MF), or NULL; skipped: none of the
       files it lists holds the old name, so neither pass runs the job */
    const char *dependencies = nullptr;
    bool skipped = false;
};

/* the real paths of the files the records name, interned */
struct paths {
    array<char *> names;

    uint32_t of(const char *directory, const char *path, size_t n)
    {
        char given[PATH_MAX * 2], real[PATH_MAX];
        if (n >= PATH_MAX)
            refuse("a path too long");
        if (path[0] == '/')
            snprintf(given, sizeof given, "%.*s", static_cast<int>(n), path);
        else
            snprintf(given, sizeof given, "%s/%.*s", directory,
                     static_cast<int>(n), path);
        if (!realpath(given, real))
            snprintf(real, sizeof real, "%s", given);
        for (size_t i = 0; i < names.count; i++)
            if (!strcmp(names[i], real))
                return static_cast<uint32_t>(i);
        names.append(copy_of(real, strlen(real)));
        return static_cast<uint32_t>(names.count - 1);
    }
};

struct rename_state {
    array<command> commands;
    array<job> jobs;
    const char *old_name, *new_name;
    size_t old_length, new_length;
    paths files;
    bool second_pass = false;
    /* the edited files: their path (index), offsets and new text */
    struct edited {
        uint32_t file;
        const char *real;
        array<uint32_t> offsets;
        char *text, *updated;
        size_t length, updated_length;
    };
    array<edited> edits;
    /* the chunks of the unity translation units: a path that is no file,
       and its text (#define lines, then a run of the #include lines) */
    struct chunk {
        const char *path;
        char *text;
        size_t length;
    };
    array<chunk> chunks;
};

rename_state state;

/* a file's text read back from where a job wrote it */
char *temporary_read(FILE *f, size_t *length)
{
    fflush(f);
    long n = ftell(f);
    if (n < 0)
        refuse("cannot read a job's output");
    char *p = static_cast<char *>(malloc(static_cast<size_t>(n) + 1));
    if (!p)
        refuse("out of memory");
    rewind(f);
    if (fread(p, 1, static_cast<size_t>(n), f) != static_cast<size_t>(n))
        refuse("cannot read a job's output");
    p[n] = 0;
    *length = static_cast<size_t>(n);
    return p;
}

void job_run(void *, size_t k)
{
    job &j = state.jobs[k];
    if (j.skipped || (state.second_pass && !j.again))
        return;
    FILE *out = tmpfile(), *err = tmpfile();
    if (!out || !err)
        refuse("no temporary file: %s", strerror(errno));
    driver::Environment e = {};
    e.cwd = j.c->directory;
    e.outfd = fileno(out);
    e.errfd = fileno(err);
    j.status = driver::job_run(static_cast<int>(j.argv.count),
                               const_cast<char **>(j.argv.items), &e);
    free(j.output);
    free(j.errors);
    j.output = temporary_read(out, &j.output_length);
    j.errors = temporary_read(err, &j.errors_length);
    fclose(out);
    fclose(err);
}

void pass_run(int width)
{
    port::task_parallel_for(state.jobs.count, width, job_run, nullptr, 0);
    for (size_t k = 0; k < state.jobs.count; k++) {
        const job &j = state.jobs[k];
        if (j.skipped || (state.second_pass && !j.again) || !j.status)
            continue;
        const char *when = "";
        if (state.second_pass)
            when = "with the rename, ";
        size_t shown = j.errors_length;
        if (shown > 2000)
            shown = 2000;
        refuse("%sthe C++ front end rejects %s:\n%.*s", when, j.c->file,
               static_cast<int>(shown), j.errors);
    }
}

/* a job's output as records (FILE OFFSET SPELLING ROLE KIND KEY) */
void records_read(job &j, array<record> &into)
{
    into.count = 0;
    char *p = j.output, *end = j.output + j.output_length;
    while (p < end) {
        char *line_end =
            static_cast<char *>(memchr(p, '\n', static_cast<size_t>(end - p)));
        if (!line_end)
            line_end = end;
        std::array<char *, 6> field;
        std::array<size_t, 6> length;
        int n = 0;
        for (char *f = p; n < 6 && f <= line_end;) {
            char *tab = static_cast<char *>(
                memchr(f, '\t', static_cast<size_t>(line_end - f)));
            if (!tab || n == 5)
                tab = line_end;
            field[static_cast<size_t>(n)] = f;
            length[static_cast<size_t>(n++)] = static_cast<size_t>(tab - f);
            f = tab + 1;
        }
        p = line_end + 1;
        if (n != 6)
            continue;
        record r;
        r.file = state.files.of(j.c->directory, field[0], length[0]);
        r.offset = static_cast<uint32_t>(strtoul(field[1], nullptr, 10));
        r.renamed = length[2] == state.new_length &&
                    !memcmp(field[2], state.new_name, state.new_length);
        r.role = 'n';
        if (!strncmp(field[3], "use", length[3]) && length[3] == 3)
            r.role = 'u';
        else if (length[3] == 11 && !memcmp(field[3], "declaration", 11))
            r.role = 'd';
        else if (length[3] == 8 && !memcmp(field[3], "expanded", 8))
            r.role = 'e';
        r.key_file = UINT32_MAX;
        r.key_offset = 0;
        if (!(length[5] == 1 && field[5][0] == '-')) {
            /* (the last ':', memrchr is GNU's) */
            const char *colon = nullptr;
            for (size_t c = length[5]; c-- > 0 && !colon;)
                if (field[5][c] == ':')
                    colon = field[5] + c;
            if (!colon)
                refuse("a key without an offset in %s's bindings", j.c->file);
            r.key_file = state.files.of(j.c->directory, field[5],
                                        static_cast<size_t>(colon - field[5]));
            r.key_offset =
                static_cast<uint32_t>(strtoul(colon + 1, nullptr, 10));
        }
        into.append(r);
    }
}

/* -1, 0 or 1 as x is before, the same as or after y */
template <typename T> int order_of(T x, T y)
{
    if (x < y)
        return -1;
    if (y < x)
        return 1;
    return 0;
}

int record_order(const void *a, const void *b)
{
    const record &x = *static_cast<const record *>(a);
    const record &y = *static_cast<const record *>(b);
    if (int c = order_of(x.file, y.file))
        return c;
    if (int c = order_of(x.offset, y.offset))
        return c;
    if (int c = order_of(x.renamed, y.renamed))
        return c;
    if (int c = order_of(x.role, y.role))
        return c;
    if (int c = order_of(x.key_file, y.key_file))
        return c;
    return order_of(x.key_offset, y.key_offset);
}

/* sorted, each record once */
void records_sort(array<record> &r)
{
    if (!r.count)
        return;
    qsort(r.items, r.count, sizeof(record), record_order);
    size_t kept = 1;
    for (size_t i = 1; i < r.count; i++)
        if (record_order(&r[i], &r[kept - 1]))
            r[kept++] = r[i];
    r.count = kept;
}

bool bound(const record &r)
{
    return r.role == 'u' || r.role == 'd';
}

bool has_key(const record &r, uint32_t file, uint32_t offset)
{
    return r.key_file == file && r.key_offset == offset;
}

rename_state::edited *edit_of(uint32_t file)
{
    for (size_t i = 0; i < state.edits.count; i++)
        if (state.edits[i].file == file)
            return &state.edits[i];
    return nullptr;
}

/* an offset of the original file in the edited one */
uint32_t moved(uint32_t file, uint32_t offset)
{
    const rename_state::edited *e = edit_of(file);
    if (!e)
        return offset;
    size_t before = 0;
    for (size_t i = 0; i < e->offsets.count; i++)
        if (e->offsets[i] < offset)
            before++;
    return static_cast<uint32_t>(
        offset + before * (state.new_length - state.old_length));
}

bool edited_at(uint32_t file, uint32_t offset)
{
    const rename_state::edited *e = edit_of(file);
    if (!e)
        return false;
    for (size_t i = 0; i < e->offsets.count; i++)
        if (e->offsets[i] == offset)
            return true;
    return false;
}

/* the second pass's overlay: an edited file's new text */
const char *overlay(void *, const char *path, size_t *length)
{
    for (size_t i = 0; i < state.chunks.count; i++)
        if (!strcmp(state.chunks[i].path, path)) {
            *length = state.chunks[i].length;
            return state.chunks[i].text;
        }
    if (!state.edits.count)
        return nullptr;
    char real[PATH_MAX];
    if (!realpath(path, real))
        return nullptr;
    for (size_t i = 0; i < state.edits.count; i++)
        if (!strcmp(state.edits[i].real, real)) {
            *length = state.edits[i].updated_length;
            return state.edits[i].updated;
        }
    return nullptr;
}

bool name_character(char c)
{
    return c == '_' || ((c | 32) >= 'a' && (c | 32) <= 'z') ||
           (c >= '0' && c <= '9');
}

bool identifier(const char *s)
{
    if (!*s || (*s >= '0' && *s <= '9'))
        return false;
    for (; *s; s++)
        if (!name_character(*s))
            return false;
    return true;
}

/* the lines of a text: where each starts, and the end */
struct lines {
    array<const char *> starts;
    const char *end;

    lines(const char *text, size_t n) : end(text + n)
    {
        for (const char *p = text; p < end;) {
            starts.append(p);
            const char *nl = static_cast<const char *>(
                memchr(p, '\n', static_cast<size_t>(end - p)));
            p = end;
            if (nl)
                p = nl + 1;
        }
    }
    const char *stop(size_t i) const
    {
        if (i + 1 < starts.count)
            return starts[i + 1];
        return end;
    }
    size_t length(size_t i) const
    {
        return static_cast<size_t>(stop(i) - starts[i]);
    }
};

void line_put(char sign, const char *s, const char *e)
{
    putchar(sign);
    fwrite(s, 1, static_cast<size_t>(e - s), stdout);
    if (e == s || e[-1] != '\n')
        printf("\n\\ No newline at end of file\n");
}

/* a unified diff of one file, three lines of context (a rename changes no
   line breaks: the lines correspond one to one) */
void diff_print(const char *label, const char *a, size_t an, const char *b,
                size_t bn)
{
    lines old_lines(a, an), new_lines(b, bn);
    size_t count = old_lines.starts.count;
    if (new_lines.starts.count != count)
        refuse("a rename that changes the lines of %s", label);
    auto same = [&](size_t i) {
        return old_lines.length(i) == new_lines.length(i) &&
               !memcmp(old_lines.starts[i], new_lines.starts[i],
                       old_lines.length(i));
    };
    printf("--- a/%s\n+++ b/%s\n", label, label);
    for (size_t i = 0; i < count;) {
        if (same(i)) {
            i++;
            continue;
        }
        /* a hunk: 3 lines before the first change to 3 after the last, the
           changes within 6 lines of each other in one hunk */
        size_t first = 0;
        if (i > 3)
            first = i - 3;
        size_t last = i;
        for (size_t k = i + 1; k < count && k <= last + 6; k++)
            if (!same(k))
                last = k;
        size_t stop = count;
        if (last + 4 < count)
            stop = last + 4;
        printf("@@ -%zu,%zu +%zu,%zu @@\n", first + 1, stop - first, first + 1,
               stop - first);
        for (size_t k = first; k < stop;) {
            if (same(k)) {
                line_put(' ', old_lines.starts[k], old_lines.stop(k));
                k++;
                continue;
            }
            size_t run = k;
            while (run < stop && !same(run))
                run++;
            for (size_t m = k; m < run; m++)
                line_put('-', old_lines.starts[m], old_lines.stop(m));
            for (size_t m = k; m < run; m++)
                line_put('+', new_lines.starts[m], new_lines.stop(m));
            k = run;
        }
        i = stop;
    }
}

/* whether a file holds the name's bytes, each file read once */
struct holds_cache {
    array<char *> paths;
    array<bool> holds;
};
holds_cache holds_seen;

bool file_holds(const char *path, const char *name, size_t n)
{
    for (size_t i = 0; i < holds_seen.paths.count; i++)
        if (!strcmp(holds_seen.paths[i], path))
            return holds_seen.holds[i];
    bool holds = true; /* (a file that cannot be read: run the job) */
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && !fstat(fd, &st)) {
        auto length = static_cast<size_t>(st.st_size);
        char *text = static_cast<char *>(malloc(length + 1));
        size_t got = 0;
        while (text && got < length) {
            ssize_t r = read(fd, text + got, length - got);
            if (r <= 0)
                break;
            got += static_cast<size_t>(r);
        }
        if (text && got == length)
            holds = memmem(text, length, name, n) != nullptr;
        free(text);
    }
    if (fd >= 0)
        close(fd);
    holds_seen.paths.append(copy_of(path, strlen(path)));
    holds_seen.holds.append(holds);
    return holds;
}

/* whether a job may name the entity: its source or a file its dependency
   file lists holds the name (no dependency file, or one that cannot be
   read: it may) */
bool dependencies_hold(const job &j, const char *name, size_t n)
{
    if (!j.dependencies)
        return true;
    char path[PATH_MAX * 2];
    if (j.dependencies[0] == '/')
        snprintf(path, sizeof path, "%s", j.dependencies);
    else
        snprintf(path, sizeof path, "%s/%s", j.c->directory, j.dependencies);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return true;
    close(fd);
    size_t length;
    char *text = file_read(path, &length);
    if (file_holds(j.c->file, name, n)) {
        free(text);
        return true;
    }
    /* make's syntax: "target: dep dep \\" lines, and "dep:" lines for -MP */
    bool any = false, holds = false;
    for (char *p = text; *p && !holds;) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\\')
            p++;
        char *word = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n')
            p++;
        auto w = static_cast<size_t>(p - word);
        if (!w || word[w - 1] == ':')
            continue;
        char saved = word[w];
        word[w] = 0;
        std::array<char, PATH_MAX * 2> file;
        if (word[0] == '/')
            snprintf(file.data(), sizeof file, "%s", word);
        else
            snprintf(file.data(), sizeof file, "%s/%s", j.c->directory, word);
        holds = file_holds(file.data(), name, n);
        any = true;
        word[w] = saved;
    }
    free(text);
    return holds || !any;
}

/* a unity translation unit (#define lines and #include lines only, two
   includes or more) cut into parts of about target bytes of included
   source each: their texts appended to state.chunks.  0 if it is none */
size_t unity_split(const command &c, size_t target)
{
    size_t length;
    char *text = file_read(c.file, &length);
    common::Buffer head = {};
    array<char *> includes;
    array<size_t> sizes;
    for (char *p = text; p < text + length;) {
        char *nl = static_cast<char *>(
            memchr(p, '\n', static_cast<size_t>(text + length - p)));
        if (!nl)
            nl = text + length;
        char *q = p;
        while (q < nl && (*q == ' ' || *q == '\t'))
            q++;
        auto n = static_cast<size_t>(nl - p);
        if (q == nl) {
        } else if (!strncmp(q, "#define ", 8)) {
            common::buffer_append(&head, p, n);
            common::buffer_append(&head, "\n", 1);
        } else if (!strncmp(q, "#include \"", 10)) {
            includes.append(copy_of(p, n));
            char path[PATH_MAX * 2];
            const char *name = q + 10;
            const char *close = static_cast<const char *>(
                memchr(name, '"', static_cast<size_t>(nl - name)));
            struct stat st;
            size_t bytes = 4096;
            if (close) {
                if (name[0] == '/')
                    snprintf(path, sizeof path, "%.*s",
                             static_cast<int>(close - name), name);
                else
                    snprintf(path, sizeof path, "%s/%.*s", c.directory,
                             static_cast<int>(close - name), name);
                if (!stat(path, &st))
                    bytes = static_cast<size_t>(st.st_size);
            }
            sizes.append(bytes);
        } else {
            free(text);
            free(head.p);
            return 0;
        }
        p = nl + 1;
    }
    free(text);
    if (includes.count < 2) {
        free(head.p);
        return 0;
    }
    size_t made = 0;
    for (size_t i = 0; i < includes.count;) {
        common::Buffer part = {};
        if (head.p)
            common::buffer_append(&part, head.p, head.n);
        size_t bytes = 0;
        while (i < includes.count && (!bytes || bytes + sizes[i] <= target)) {
            common::buffer_string_append(&part, includes[i]);
            common::buffer_append(&part, "\n", 1);
            bytes += sizes[i++];
        }
        char path[PATH_MAX * 2];
        snprintf(path, sizeof path, "%s.vref-part-%zu.cpp", c.file, made++);
        rename_state::chunk ch;
        ch.path = copy_of(path, strlen(path));
        ch.text = part.p;
        ch.length = part.n;
        state.chunks.append(ch);
    }
    free(head.p);
    return made;
}

} // namespace

namespace
{

/* the command line after --rename-symbol */
struct options {
    const char *file = nullptr, *location = nullptr, *name = nullptr;
    const char *commands = "compile_commands.json";
    int width = 0;                   /* -j: 0 is the pool's budget (the CPUs) */
    size_t part_bytes = 1024 * 1024; /* --part-bytes: 0 no parts */
};

options options_read(int argc, char **argv)
{
    options o;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--commands") && i + 1 < argc)
            o.commands = argv[++i];
        else if (!strcmp(argv[i], "--part-bytes") && i + 1 < argc)
            o.part_bytes =
                static_cast<size_t>(strtoull(argv[++i], nullptr, 10));
        else if (!strcmp(argv[i], "-j") && i + 1 < argc)
            o.width = atoi(argv[++i]);
        else if (!strncmp(argv[i], "-j", 2) && argv[i][2])
            o.width = atoi(argv[i] + 2);
        else if (!o.file)
            o.file = argv[i];
        else if (!o.location)
            o.location = argv[i];
        else if (!o.name)
            o.name = argv[i];
        else
            refuse("unexpected argument %s", argv[i]);
    }
    if (!o.file || !o.location || !o.name)
        refuse("usage: vpp --rename-symbol FILE LINE:BYTE_COLUMN NEW "
               "[--commands compile_commands.json] [-j N] [--part-bytes N]");
    if (!identifier(o.name))
        refuse("%s is no identifier", o.name);
    if (!o.part_bytes)
        o.part_bytes = SIZE_MAX;
    return o;
}

/* the name at the location: state's old and new names; its place */
void selection_read(const options &o, const char *cwd, uint32_t *file,
                    uint32_t *offset)
{
    size_t length;
    char *text = file_read(o.file, &length);
    unsigned line = 0, column = 0;
    if (sscanf(o.location, "%u:%u", &line, &column) != 2 || !line || !column)
        refuse("the location is LINE:BYTE_COLUMN");
    size_t at = 0;
    for (unsigned l = 1; l < line && at < length; at++)
        if (text[at] == '\n')
            l++;
    at += column - 1;
    if (at >= length || !name_character(text[at]))
        refuse("select an identifier");
    while (at > 0 && name_character(text[at - 1]))
        at--;
    size_t end = at;
    while (end < length && name_character(text[end]))
        end++;
    state.old_name = copy_of(text + at, end - at);
    state.old_length = end - at;
    state.new_name = o.name;
    state.new_length = strlen(o.name);
    free(text);
    if (!strcmp(state.old_name, o.name))
        refuse("the name is the same");
    *file = state.files.of(cwd, o.file, strlen(o.file));
    *offset = static_cast<uint32_t>(at);
}

/* a job per compile command: its flags, its output the bindings of the
   two names */
void jobs_make()
{
    std::array<char, 512> names;
    snprintf(names.data(), sizeof names, "-fcxx-dump-names=%s,%s",
             state.old_name, state.new_name);
    const char *names_option = copy_of(names.data(), strlen(names.data()));
    for (size_t i = 0; i < state.commands.count; i++) {
        const command &c = state.commands[i];
        job j;
        j.c = &state.commands[i];
        j.argv.append("vpp");
        std::array<char, PATH_MAX> real_file;
        if (!realpath(c.file, real_file.data()))
            snprintf(real_file.data(), sizeof real_file, "%s", c.file);
        for (size_t k = 1; k < c.arguments.count; k++) {
            const char *a = c.arguments[k];
            bool with_value;
            if (dropped(a, &with_value)) {
                if (!strcmp(a, "-MF") && k + 1 < c.arguments.count)
                    j.dependencies = c.arguments[k + 1];
                k += with_value;
                continue;
            }
            char resolved[PATH_MAX * 2], real[PATH_MAX];
            snprintf(resolved, sizeof resolved, "%s/%s", c.directory, a);
            if (a[0] != '-' &&
                (!strcmp(a, c.file) ||
                 (realpath(resolved, real) && !strcmp(real, real_file.data()))))
                continue;
            j.argv.append(a);
        }
        j.argv.append("-fsyntax-only");
        j.argv.append("-fcxx-dump=bindings");
        j.argv.append(names_option);
        j.argv.append(c.file);
        j.argv.append(nullptr);
        j.argv.count--;
        /* the translation units that cannot name the entity: none of the
           files their dependency file lists holds the old name */
        j.skipped = !dependencies_hold(j, state.old_name, state.old_length);
        state.jobs.append(j);
    }
}

/* the unity translation units in parts of about part_bytes of the source
   they include, each a job of its own: the C++ front end's unity TU alone
   would otherwise be most of a pass's wall time (on vcc's own sources a
   rename of owned_array takes 2.6 s in parts of 1 MiB, 4.9 s without
   parts, 5.2 s in parts of 128 KiB, whose headers cost more than the parts
   gain) */
void jobs_split(size_t part_bytes)
{
    array<job> split;
    for (size_t k = 0; k < state.jobs.count; k++) {
        job &j = state.jobs[k];
        size_t first = state.chunks.count, parts = 0;
        if (!j.skipped)
            parts = unity_split(*j.c, part_bytes);
        if (!parts) {
            split.append(j);
            continue;
        }
        for (size_t p = 0; p < parts; p++) {
            job part = j;
            part.argv = array<const char *>();
            for (size_t a = 0; a + 1 < j.argv.count; a++)
                part.argv.append(j.argv[a]);
            part.argv.append(state.chunks[first + p].path);
            part.argv.append(nullptr);
            part.argv.count--;
            split.append(part);
        }
    }
    state.jobs = split;
}

/* every job's records of the first pass, together, sorted */
array<record> first_pass_records()
{
    array<record> all;
    for (size_t k = 0; k < state.jobs.count; k++) {
        job &j = state.jobs[k];
        if (j.skipped)
            continue;
        records_read(j, j.first);
        records_sort(j.first);
        for (size_t i = 0; i < j.first.count; i++)
            all.append(j.first[i]);
    }
    records_sort(all);
    return all;
}

/* the key of the entity the selected token names */
void entity_of(const array<record> &all, uint32_t file, uint32_t offset,
               uint32_t *key_file, uint32_t *key_offset)
{
    *key_file = UINT32_MAX;
    *key_offset = 0;
    for (size_t i = 0; i < all.count; i++) {
        const record &r = all[i];
        if (r.file != file || r.offset != offset || !bound(r))
            continue;
        if (r.key_file == UINT32_MAX)
            refuse("the entity has no declared name to rename");
        if (*key_file != UINT32_MAX && !has_key(r, *key_file, *key_offset))
            refuse("the selection names more than one entity");
        *key_file = r.key_file;
        *key_offset = r.key_offset;
    }
    if (*key_file == UINT32_MAX)
        refuse("the selection names no entity the C++ front end bound");
}

/* the places to edit (state.edits), every refusal checked; the count */
size_t edits_plan(const array<record> &all, uint32_t key_file,
                  uint32_t key_offset)
{
    size_t unbound = 0, occurrences = 0;
    for (size_t i = 0; i < all.count;) {
        size_t stop = i;
        bool mine = false, other = false, expanded = false, any_bound = false,
             renamed_spelling = false;
        while (stop < all.count && all[stop].file == all[i].file &&
               all[stop].offset == all[i].offset) {
            const record &r = all[stop];
            if (has_key(r, key_file, key_offset)) {
                mine = true;
                expanded |= r.role == 'e';
            } else if (bound(r))
                other = true;
            any_bound |= bound(r);
            renamed_spelling |= r.renamed;
            stop++;
        }
        const char *where = state.files.names[all[i].file];
        uint32_t offset = all[i].offset;
        i = stop;
        if (!mine) {
            if (!any_bound && !renamed_spelling && unbound++ < 5)
                fprintf(stderr,
                        "vpp: rename-symbol: %s@%u: %s bound in no "
                        "translation unit\n",
                        where, offset, state.old_name);
            continue;
        }
        if (expanded)
            refuse("%s@%u: a macro expansion names the entity", where, offset);
        if (other)
            refuse("%s@%u: the name is bound to another entity too", where,
                   offset);
        if (renamed_spelling)
            refuse("%s@%u: the entity is named by another spelling", where,
                   offset);
        rename_state::edited *e = edit_of(all[i - 1].file);
        if (!e) {
            rename_state::edited n = {};
            n.file = all[i - 1].file;
            n.real = where;
            e = &state.edits.append(n);
        }
        e->offsets.append(offset);
        occurrences++;
    }
    if (unbound)
        refuse("%zu occurrences of %s are bound in no translation unit",
               unbound, state.old_name);
    return occurrences;
}

/* each edited file's text and its new text */
void edited_texts()
{
    for (size_t i = 0; i < state.edits.count; i++) {
        rename_state::edited &e = state.edits[i];
        e.text = file_read(e.real, &e.length);
        common::Buffer b = {};
        size_t last = 0;
        for (size_t k = 0; k < e.offsets.count; k++) {
            uint32_t o = e.offsets[k];
            if (o + state.old_length > e.length ||
                memcmp(e.text + o, state.old_name, state.old_length))
                refuse("%s@%u: the source changed", e.real, o);
            common::buffer_append(&b, e.text + last, o - last);
            common::buffer_append(&b, state.new_name, state.new_length);
            last = o + state.old_length;
        }
        common::buffer_append(&b, e.text + last, e.length - last);
        e.updated = b.p;
        e.updated_length = b.n;
    }
}

/* which jobs read an edited file (the second pass runs them); their count */
size_t jobs_again()
{
    size_t again = 0;
    for (size_t k = 0; k < state.jobs.count; k++) {
        job &j = state.jobs[k];
        for (size_t i = 0; i < j.first.count && !j.again; i++)
            j.again = edit_of(j.first[i].file) != nullptr;
        again += j.again;
    }
    return again;
}

/* the second pass's records of a job against its first pass's, moved */
void second_pass_check(job &j)
{
    array<record> expected;
    for (size_t i = 0; i < j.first.count; i++) {
        record r = j.first[i];
        if (edited_at(r.file, r.offset))
            r.renamed = true;
        r.offset = moved(r.file, r.offset);
        if (r.key_file != UINT32_MAX)
            r.key_offset = moved(r.key_file, r.key_offset);
        expected.append(r);
    }
    records_sort(expected);
    records_read(j, j.second);
    records_sort(j.second);
    size_t n = expected.count;
    if (j.second.count < n)
        n = j.second.count;
    size_t i = 0;
    while (i < n && !record_order(&expected[i], &j.second[i]))
        i++;
    if (i == n && expected.count == j.second.count) {
        free(expected.items);
        return;
    }
    const record *r = nullptr;
    if (i < expected.count)
        r = &expected[i];
    else if (i < j.second.count)
        r = &j.second[i];
    if (r)
        refuse("the rename changes name resolution in %s, near %s@%u",
               j.c->file, state.files.names[r->file], r->offset);
    refuse("the rename changes name resolution in %s", j.c->file);
}

} // namespace

int rename_symbol_main(int argc, char **argv)
{
    options o = options_read(argc, argv);
    if (o.width > 0)
        port::task_budget_set(o.width);
    std::array<char, PATH_MAX> cwd;
    if (!getcwd(cwd.data(), sizeof cwd))
        refuse("no current directory");
    uint32_t selected_file, selected;
    selection_read(o, cwd.data(), &selected_file, &selected);
    state.commands = commands_read(o.commands);
    jobs_make();
    if (!state.jobs.count)
        refuse("no compile commands in %s", o.commands);
    size_t units = state.jobs.count, read = 0;
    for (size_t k = 0; k < units; k++)
        read += !state.jobs[k].skipped;
    jobs_split(o.part_bytes);
    cplusplus_source_overlay_set(overlay, nullptr);

    /* 1: the first pass, every translation unit that may name it */
    pass_run(o.width);
    array<record> all = first_pass_records();

    /* 2: the entity, its tokens, the edits */
    uint32_t key_file, key_offset;
    entity_of(all, selected_file, selected, &key_file, &key_offset);
    size_t occurrences = edits_plan(all, key_file, key_offset);
    edited_texts();

    /* 3: the translation units that read an edited file, again */
    size_t again = jobs_again();
    state.second_pass = true;
    pass_run(o.width);
    cplusplus_source_overlay_set(nullptr, nullptr);
    for (size_t k = 0; k < state.jobs.count; k++)
        if (state.jobs[k].again)
            second_pass_check(state.jobs[k]);

    /* 4: the patch */
    size_t n = strlen(cwd.data());
    for (size_t i = 0; i < state.edits.count; i++) {
        rename_state::edited &e = state.edits[i];
        const char *label = e.real;
        if (!strncmp(label, cwd.data(), n) && label[n] == '/')
            label += n + 1;
        diff_print(label, e.text, e.length, e.updated, e.updated_length);
    }
    fflush(stdout);
    fprintf(stderr,
            "vpp: rename-symbol: %zu occurrences in %zu files; %zu of %zu "
            "translation units read (the rest cannot name it, by their "
            "dependency files), in %zu jobs, %zu checked again\n",
            occurrences, state.edits.count, read, units, state.jobs.count,
            again);
    return 0;
}
