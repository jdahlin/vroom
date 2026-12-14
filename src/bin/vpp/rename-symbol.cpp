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
 * vpp --rename-symbol --types [--enumerators] [--commands F] [-j N] [--part-bytes N]
 *
 * The same pass for every type of the sources at once (types_main): each
 * struct, class, union, enum, alias and class or alias template whose name is
 * snake_case becomes CamelCase.  The translation units write only the tokens
 * bound to a type (-fcxx-dump-names=@types); the first pass names the
 * entities (declarations whose key is the declared name itself), the edits
 * are planned for all of them together, and one second pass checks them all.
 * An entity the rule cannot change safely (a macro expansion names it, its
 * name is bound to another entity too, its new name is in use, another
 * spelling names it, a token spelled like it is bound to nothing) is left as
 * it is and listed on stderr.
 *
 * The front end reads every file afresh (no cache across translation units),
 * so the overlay is all the second pass needs.  Exit status 0 with the patch,
 * 1 with a reason on stderr.
 */
#include "port/path.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/fd.h"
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
template <typename T> struct Array {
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
    int fd = port::file_open_read(path);
    port::FileStat st;
    if (fd < 0 || port::file_stat(fd, &st))
        refuse("cannot read %s: %s", path, strerror(errno));
    auto n = static_cast<size_t>(st.st_size);
    char *p = static_cast<char *>(malloc(n + 1));
    if (!p)
        refuse("out of memory");
    size_t got = 0;
    while (got < n) {
        ptrdiff_t r = port::file_read_bytes(fd, p + got, n - got);
        if (r <= 0)
            refuse("cannot read %s", path);
        got += static_cast<size_t>(r);
    }
    port::file_close(fd);
    p[n] = 0;
    *length = n;
    return p;
}

/* ---- compile_commands.json: an array of objects, of which "directory",
   "file" and "arguments" (an array of strings) are read ---- */

struct Command {
    const char *directory = nullptr, *file = nullptr;
    Array<const char *> arguments;
};

struct JsonReader {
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

/* a "command" string as the shell's words (quotes and backslashes) */
void command_split(const char *s, Array<const char *> &words)
{
    for (;;) {
        while (*s == ' ' || *s == '\t' || *s == '\n')
            s++;
        if (!*s)
            return;
        common::Buffer b = {};
        char quote = 0;
        for (; *s && (quote || (*s != ' ' && *s != '\t' && *s != '\n')); s++) {
            char c = *s;
            if (quote) {
                if (c == quote) {
                    quote = 0;
                    continue;
                }
                if (c == '\\' && quote == '"' && s[1] &&
                    (s[1] == '"' || s[1] == '\\' || s[1] == '$')) {
                    c = *++s;
                }
            } else if (c == '"' || c == '\'') {
                quote = c;
                continue;
            } else if (c == '\\' && s[1])
                c = *++s;
            common::buffer_append(&b, &c, 1);
        }
        if (b.p)
            words.append(copy_of(b.p, b.n));
        else
            words.append(copy_of("", 0));
        free(b.p);
    }
}

Array<Command> commands_read(const char *path)
{
    size_t n = 0;
    char *text = file_read(path, &n);
    JsonReader r{.at = text, .end = text + n};
    Array<Command> commands;
    r.expect('[');
    if (r.take(']'))
        return commands;
    do {
        Command c;
        /* (`arguments` is preferred when an entry has both) */
        Array<const char *> from_command;
        r.expect('{');
        if (!r.take('}')) {
            do {
                const char *key = r.string();
                r.expect(':');
                if (!strcmp(key, "directory"))
                    c.directory = r.string();
                else if (!strcmp(key, "file"))
                    c.file = r.string();
                else if (!strcmp(key, "command"))
                    command_split(r.string(), from_command);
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
        if (!c.arguments.count)
            c.arguments = from_command;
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
struct Record {
    uint32_t file; /* in the path table */
    uint32_t offset;
    bool renamed;      /* spelled NEW, not OLD */
    char role;         /* u(se), d(eclaration), e(xpanded), n (unbound) */
    uint32_t key_file; /* UINT32_MAX: no key */
    uint32_t key_offset;
    /* types mode: the nearest enclosing entity with a declared name
       (UINT32_MAX: none) */
    uint32_t scope_file, scope_offset;
    uint32_t spelling; /* interned (state.spellings) */
    char kind;         /* c(lass), e(numeration), t(ypedef), T(emplate), o */
};

struct Job {
    const Command *c;
    Array<const char *> argv;
    int status = 0;
    char *output = nullptr, *errors = nullptr;
    size_t output_length = 0, errors_length = 0;
    Array<Record> first, second;
    bool again = false; /* reads an edited file: run in the second pass */
    /* the build's dependency file (-MF), or NULL; skipped: none of the
       files it lists holds the old name, so neither pass runs the job */
    const char *dependencies = nullptr;
    bool skipped = false;
};

/* the real paths of the files the records name, interned */
struct Paths {
    Array<char *> names;
    /* the paths as a job wrote them (with the job's directory) and their
       ids: a job writes the same few paths again and again, and realpath is
       a system call per component */
    struct MemoEntry {
        const char *directory;
        const char *raw;
        size_t length;
        uint32_t id;
    };
    Array<MemoEntry> memo;
    Array<uint32_t> table; /* memo's index plus one, open addressing */

    uint32_t of(const char *directory, const char *path, size_t n)
    {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < n; i++)
            h = (h ^ static_cast<unsigned char>(path[i])) * 16777619u;
        if (table.count) {
            for (size_t k = h & (table.count - 1); table[k];
                 k = (k + 1) & (table.count - 1)) {
                const MemoEntry &m = memo[table[k] - 1];
                if (m.directory == directory && m.length == n &&
                    !memcmp(m.raw, path, n))
                    return m.id;
            }
        }
        uint32_t id = resolve(directory, path, n);
        if (memo.count * 2 >= table.count) {
            size_t size = 4096;
            if (table.count)
                size = table.count * 2;
            free(table.items);
            table.items = static_cast<uint32_t *>(calloc(size, 4));
            table.count = table.capacity = size;
            for (size_t m = 0; m < memo.count; m++)
                slot_put(memo[m], m);
        }
        MemoEntry e = {.directory = directory,
                       .raw = copy_of(path, n),
                       .length = n,
                       .id = id};
        memo.append(e);
        slot_put(e, memo.count - 1);
        return id;
    }

    void slot_put(const MemoEntry &e, size_t index)
    {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < e.length; i++)
            h = (h ^ static_cast<unsigned char>(e.raw[i])) * 16777619u;
        size_t k = h & (table.count - 1);
        while (table[k])
            k = (k + 1) & (table.count - 1);
        table[k] = static_cast<uint32_t>(index + 1);
    }

    uint32_t resolve(const char *directory, const char *path, size_t n)
    {
        char given[PATH_MAX * 2], real[PATH_MAX];
        if (n >= PATH_MAX)
            refuse("a path too long");
        if (port::path_is_absolute(path))
            snprintf(given, sizeof given, "%.*s", static_cast<int>(n), path);
        else
            snprintf(given, sizeof given, "%s/%.*s", directory,
                     static_cast<int>(n), path);
        if (!port::path_real(given, real))
            snprintf(real, sizeof real, "%s", given);
        for (size_t i = 0; i < names.count; i++)
            if (!strcmp(names[i], real))
                return static_cast<uint32_t>(i);
        names.append(copy_of(real, strlen(real)));
        return static_cast<uint32_t>(names.count - 1);
    }
};

struct RenameState {
    Array<Command> commands;
    Array<Job> jobs;
    const char *old_name, *new_name;
    size_t old_length, new_length;
    Paths files;
    bool second_pass = false;
    /* the edited files: their path (index), offsets and new text */
    struct Edited {
        uint32_t file;
        const char *real;
        Array<uint32_t> offsets;
        Array<uint32_t> entities; /* types mode: each offset's entity */
        Array<int64_t> shifts;    /* ... and the growth up to and with it */
        char *text, *updated;
        size_t length, updated_length;
    };
    Array<Edited> edits;
    /* the chunks of the unity translation units: a path that is no file,
       and its text (#define lines, then a run of the #include lines) */
    struct Chunk {
        const char *path;
        char *text;
        size_t length;
    };
    Array<Chunk> chunks;
    /* types mode: the spellings the records carry, each once; one rename
       per entity, and each edited file's slot by path id */
    bool types = false;
    bool enumerators = false; /* types mode: the enumerators too */
    Array<char *> spellings;
    Array<size_t> spelling_lengths;
    Array<uint32_t> spelling_table; /* spellings' index plus one */
    Array<int32_t> edit_slot;       /* path id -> state.edits, -1 */
};

RenameState state;

/* the spelling's number (made at the first sight) */
uint32_t spelling_of(const char *s, size_t n, bool make)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ static_cast<unsigned char>(s[i])) * 16777619u;
    if (state.spelling_table.count * 1 <= state.spellings.count * 2) {
        size_t size = 4096;
        if (state.spelling_table.count)
            size = state.spelling_table.count * 2;
        free(state.spelling_table.items);
        state.spelling_table.items = static_cast<uint32_t *>(calloc(size, 4));
        state.spelling_table.count = state.spelling_table.capacity = size;
        for (size_t i = 0; i < state.spellings.count; i++) {
            uint32_t g = 2166136261u;
            for (size_t c = 0; c < state.spelling_lengths[i]; c++)
                g = (g ^ static_cast<unsigned char>(state.spellings[i][c])) *
                    16777619u;
            size_t k = g & (size - 1);
            while (state.spelling_table[k])
                k = (k + 1) & (size - 1);
            state.spelling_table[k] = static_cast<uint32_t>(i + 1);
        }
    }
    size_t mask = state.spelling_table.count - 1, k = h & mask;
    for (; state.spelling_table[k]; k = (k + 1) & mask) {
        uint32_t i = state.spelling_table[k] - 1;
        if (state.spelling_lengths[i] == n && !memcmp(state.spellings[i], s, n))
            return i;
    }
    if (!make)
        return UINT32_MAX;
    state.spellings.append(copy_of(s, n));
    state.spelling_lengths.append(n);
    state.spelling_table[k] = static_cast<uint32_t>(state.spellings.count);
    return static_cast<uint32_t>(state.spellings.count - 1);
}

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
    Job &j = state.jobs[k];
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
        const Job &j = state.jobs[k];
        if (j.skipped || (state.second_pass && !j.again) || !j.status)
            continue;
        const char *when = "";
        if (state.second_pass)
            when = "with the rename, ";
        size_t shown = j.errors_length;
        shown = std::min<size_t>(shown, 2000);
        refuse("%sthe C++ front end rejects %s:\n%.*s", when, j.c->file,
               static_cast<int>(shown), j.errors);
    }
}

/* a job's output as records (FILE OFFSET SPELLING ROLE KIND KEY) */
void records_read(Job &j, Array<Record> &into)
{
    into.count = 0;
    char *p = j.output, *end = j.output + j.output_length;
    while (p < end) {
        char *line_end =
            static_cast<char *>(memchr(p, '\n', static_cast<size_t>(end - p)));
        if (!line_end)
            line_end = end;
        std::array<char *, 7> field;
        std::array<size_t, 7> length;
        int n = 0;
        for (char *f = p; n < 7 && f <= line_end;) {
            char *tab = static_cast<char *>(
                memchr(f, '\t', static_cast<size_t>(line_end - f)));
            if (!tab || n == 6)
                tab = line_end;
            field[static_cast<size_t>(n)] = f;
            length[static_cast<size_t>(n++)] = static_cast<size_t>(tab - f);
            f = tab + 1;
        }
        p = line_end + 1;
        if (n != 6 && n != 7)
            continue;
        Record r;
        r.file = state.files.of(j.c->directory, field[0], length[0]);
        r.offset = static_cast<uint32_t>(strtoul(field[1], nullptr, 10));
        r.renamed = length[2] == state.new_length &&
                    !memcmp(field[2], state.new_name, state.new_length);
        r.spelling = UINT32_MAX;
        r.kind = 'o';
        if (state.types) {
            r.spelling = spelling_of(field[2], length[2], true);
            if (length[4] == 5 && !memcmp(field[4], "class", 5))
                r.kind = 'c';
            else if (length[4] == 5 && !memcmp(field[4], "union", 5))
                r.kind = 'u';
            else if (length[4] == 11 && !memcmp(field[4], "enumeration", 11))
                r.kind = 'e';
            else if (length[4] == 7 && !memcmp(field[4], "typedef", 7))
                r.kind = 't';
            else if (length[4] == 8 && !memcmp(field[4], "template", 8))
                r.kind = 'T';
            else if (length[4] == 10 && !memcmp(field[4], "enumerator", 10))
                r.kind = 'k';
        }
        r.role = 'n';
        if (!strncmp(field[3], "use", length[3]) && length[3] == 3)
            r.role = 'u';
        else if (length[3] == 11 && !memcmp(field[3], "declaration", 11))
            r.role = 'd';
        else if (length[3] == 8 && !memcmp(field[3], "expanded", 8))
            r.role = 'e';
        else if (length[3] == 5 && !memcmp(field[3], "macro", 5))
            r.role = 'm'; /* types mode: a macro's token at its spelling */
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
        r.scope_file = UINT32_MAX;
        r.scope_offset = 0;
        if (n == 7 && !(length[6] == 1 && field[6][0] == '-')) {
            const char *colon = nullptr;
            for (size_t c = length[6]; c-- > 0 && !colon;)
                if (field[6][c] == ':')
                    colon = field[6] + c;
            if (!colon)
                refuse("a scope without an offset in %s's bindings", j.c->file);
            r.scope_file =
                state.files.of(j.c->directory, field[6],
                               static_cast<size_t>(colon - field[6]));
            r.scope_offset =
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

int record_order(const Record &x, const Record &y)
{
    if (int c = order_of(x.file, y.file))
        return c;
    if (int c = order_of(x.offset, y.offset))
        return c;
    if (int c = order_of(x.renamed, y.renamed))
        return c;
    if (state.types)
        if (int c = order_of(x.spelling, y.spelling))
            return c;
    if (int c = order_of(x.role, y.role))
        return c;
    if (int c = order_of(x.key_file, y.key_file))
        return c;
    return order_of(x.key_offset, y.key_offset);
}

/* sorted, each record once */
void records_sort(Array<Record> &r)
{
    if (!r.count)
        return;
    std::sort(r.items, r.items + r.count, [](const Record &x, const Record &y) {
        return record_order(x, y) < 0;
    });
    size_t kept = 1;
    for (size_t i = 1; i < r.count; i++)
        if (record_order(r[i], r[kept - 1]))
            r[kept++] = r[i];
    r.count = kept;
}

bool bound(const Record &r)
{
    return r.role == 'u' || r.role == 'd';
}

bool has_key(const Record &r, uint32_t file, uint32_t offset)
{
    return r.key_file == file && r.key_offset == offset;
}

RenameState::Edited *edit_of(uint32_t file)
{
    if (state.edit_slot.count) {
        if (file >= state.edit_slot.count || state.edit_slot[file] < 0)
            return nullptr;
        return &state.edits[static_cast<size_t>(state.edit_slot[file])];
    }
    for (size_t i = 0; i < state.edits.count; i++)
        if (state.edits[i].file == file)
            return &state.edits[i];
    return nullptr;
}

/* an offset of the original file in the edited one */
uint32_t moved(uint32_t file, uint32_t offset)
{
    const RenameState::Edited *e = edit_of(file);
    if (!e)
        return offset;
    if (state.types) {
        /* (the offsets are sorted: those before this one, by bisection) */
        size_t lo = 0, hi = e->offsets.count;
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            if (e->offsets[mid] < offset)
                lo = mid + 1;
            else
                hi = mid;
        }
        int64_t shift = 0;
        if (lo)
            shift = e->shifts[lo - 1];
        return static_cast<uint32_t>(offset + shift);
    }
    size_t before = 0;
    for (size_t i = 0; i < e->offsets.count; i++)
        if (e->offsets[i] < offset)
            before++;
    return static_cast<uint32_t>(
        offset + before * (state.new_length - state.old_length));
}

bool edited_at(uint32_t file, uint32_t offset)
{
    const RenameState::Edited *e = edit_of(file);
    if (!e)
        return false;
    for (size_t i = 0; i < e->offsets.count; i++)
        if (e->offsets[i] == offset)
            return true;
    return false;
}

/* types mode: the new spelling of the token at the place, or UINT32_MAX */
uint32_t respelled(uint32_t file, uint32_t offset);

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
    std::array<char, PATH_MAX> real;
    if (!port::path_real(path, real.data()))
        return nullptr;
    for (size_t i = 0; i < state.edits.count; i++)
        if (!strcmp(state.edits[i].real, real.data())) {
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
struct Lines {
    Array<const char *> starts;
    const char *end;

    Lines(const char *text, size_t n) : end(text + n)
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
    Lines old_lines(a, an), new_lines(b, bn);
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
struct HoldsCache {
    Array<char *> paths;
    Array<bool> holds;
};
HoldsCache holds_seen;

bool file_holds(const char *path, const char *name, size_t n)
{
    for (size_t i = 0; i < holds_seen.paths.count; i++)
        if (!strcmp(holds_seen.paths[i], path))
            return holds_seen.holds[i];
    bool holds = true; /* (a file that cannot be read: run the job) */
    int fd = port::file_open_read(path);
    port::FileStat st;
    if (fd >= 0 && !port::file_stat(fd, &st)) {
        auto length = static_cast<size_t>(st.st_size);
        char *text = static_cast<char *>(malloc(length + 1));
        size_t got = 0;
        while (text && got < length) {
            ptrdiff_t r = port::file_read_bytes(fd, text + got, length - got);
            if (r <= 0)
                break;
            got += static_cast<size_t>(r);
        }
        if (text && got == length)
            holds = memmem(text, length, name, n) != nullptr;
        free(text);
    }
    if (fd >= 0)
        port::file_close(fd);
    holds_seen.paths.append(copy_of(path, strlen(path)));
    holds_seen.holds.append(holds);
    return holds;
}

/* whether a job may name the entity: its source or a file its dependency
   file lists holds the name (no dependency file, or one that cannot be
   read: it may) */
bool dependencies_hold(const Job &j, const char *name, size_t n)
{
    if (!j.dependencies)
        return true;
    std::array<char, PATH_MAX * 2> path;
    if (port::path_is_absolute(j.dependencies))
        snprintf(path.data(), sizeof path, "%s", j.dependencies);
    else
        snprintf(path.data(), sizeof path, "%s/%s", j.c->directory,
                 j.dependencies);
    int fd = port::file_open_read(path.data());
    if (fd < 0)
        return true;
    port::file_close(fd);
    size_t length = 0;
    char *text = file_read(path.data(), &length);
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
        if (port::path_is_absolute(word))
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
size_t unity_split(const Command &c, size_t target)
{
    size_t length = 0;
    /* (`file` may be relative to `directory`) */
    char source[PATH_MAX];
    if (port::path_is_absolute(c.file))
        snprintf(source, sizeof source, "%s", c.file);
    else
        snprintf(source, sizeof source, "%s/%s", c.directory, c.file);
    char *text = file_read(source, &length);
    common::Buffer head = {};
    Array<char *> includes;
    Array<size_t> sizes;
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
            std::array<char, PATH_MAX * 2> path;
            const char *name = q + 10;
            const char *close = static_cast<const char *>(
                memchr(name, '"', static_cast<size_t>(nl - name)));
            port::FileStat st;
            size_t bytes = 4096;
            if (close) {
                if (port::path_is_absolute(name))
                    snprintf(path.data(), sizeof path, "%.*s",
                             static_cast<int>(close - name), name);
                else
                    snprintf(path.data(), sizeof path, "%s/%.*s", c.directory,
                             static_cast<int>(close - name), name);
                if (!port::path_stat(path.data(), &st))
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
        std::array<char, PATH_MAX * 2> path;
        snprintf(path.data(), sizeof path, "%s.vref-part-%zu.cpp", source,
                 made++);
        RenameState::Chunk ch;
        ch.path = copy_of(path.data(), strlen(path.data()));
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
struct Options {
    const char *file = nullptr, *location = nullptr, *name = nullptr;
    const char *commands = "compile_commands.json";
    int width = 0;                   /* -j: 0 is the pool's budget (the CPUs) */
    size_t part_bytes = 1024 * 1024; /* --part-bytes: 0 no parts */
    bool types = false;              /* --types: every type to CamelCase */
    bool list_types = false;         /* --list-types: the types, no rename */
    bool enumerators = false;        /* --enumerators: with --types */
    bool verify = true;              /* --no-verify: no second pass (to see the
                                        patch of a rename the front end then
                                        rejects) */
    /* -isystem DIR: given to every job (the project's compiler knows
       its own library's directories, vpp does not) */
    Array<const char *> system_includes;
    /* --under DIR: --types renames only the types declared under it (a
       directory; the default is the current one) */
    Array<const char *> under;
};

Options options_read(int argc, char **argv)
{
    Options o;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--commands") && i + 1 < argc)
            o.commands = argv[++i];
        else if (!strcmp(argv[i], "--part-bytes") && i + 1 < argc)
            o.part_bytes =
                static_cast<size_t>(strtoull(argv[++i], nullptr, 10));
        else if (!strcmp(argv[i], "-isystem") && i + 1 < argc)
            o.system_includes.append(argv[++i]);
        else if (!strcmp(argv[i], "--under") && i + 1 < argc)
            o.under.append(argv[++i]);
        else if (!strcmp(argv[i], "--no-verify"))
            o.verify = false;
        else if (!strcmp(argv[i], "--types"))
            o.types = true;
        else if (!strcmp(argv[i], "--enumerators"))
            o.enumerators = true;
        else if (!strcmp(argv[i], "--list-types"))
            o.types = o.list_types = true;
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
    if (!o.types && (!o.file || !o.location || !o.name))
        refuse("usage: vpp --rename-symbol FILE LINE:BYTE_COLUMN NEW "
               "[--commands compile_commands.json] [-j N] [--part-bytes N]\n"
               "       vpp --rename-symbol --types [--enumerators] "
               "[--commands F] [-j N] "
               "[--part-bytes N]");
    if (o.types && o.file)
        refuse("--types and --list-types take no file");
    if (!o.types && !identifier(o.name))
        refuse("%s is no identifier", o.name);
    if (!o.part_bytes)
        o.part_bytes = SIZE_MAX;
    return o;
}

/* the name at the location: state's old and new names; its place */
void selection_read(const Options &o, const char *cwd, uint32_t *file,
                    uint32_t *offset)
{
    size_t length = 0;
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
Array<const char *> extra_options;
void jobs_make()
{
    std::array<char, 512> names;
    if (state.types)
        snprintf(names.data(), sizeof names, "-fcxx-dump-names=@types");
    else
        snprintf(names.data(), sizeof names, "-fcxx-dump-names=%s,%s",
                 state.old_name, state.new_name);
    const char *names_option = copy_of(names.data(), strlen(names.data()));
    for (size_t i = 0; i < state.commands.count; i++) {
        const Command &c = state.commands[i];
        Job j;
        j.c = &state.commands[i];
        j.argv.append("vpp");
        std::array<char, PATH_MAX> real_file;
        if (!port::path_real(c.file, real_file.data()))
            snprintf(real_file.data(), sizeof real_file, "%s", c.file);
        for (size_t k = 1; k < c.arguments.count; k++) {
            const char *a = c.arguments[k];
            /* a clang PCH (CMake's `-Xclang -include-pch -Xclang FILE`) is not ours to
               load; `-Xclang -include -Xclang HEADER` stays and supplies its text */
            if (!strcmp(a, "-Xclang") && k + 3 < c.arguments.count &&
                !strcmp(c.arguments[k + 1], "-include-pch") &&
                !strcmp(c.arguments[k + 2], "-Xclang")) {
                k += 3;
                continue;
            }
            if (!strcmp(a, "-include-pch") && k + 1 < c.arguments.count) {
                k += 1;
                continue;
            }
            bool with_value = false;
            if (dropped(a, &with_value)) {
                if (!strcmp(a, "-MF") && k + 1 < c.arguments.count)
                    j.dependencies = c.arguments[k + 1];
                k += with_value;
                continue;
            }
            char resolved[PATH_MAX * 2], real[PATH_MAX];
            snprintf(resolved, sizeof resolved, "%s/%s", c.directory, a);
            if (a[0] != '-' &&
                (!strcmp(a, c.file) || (port::path_real(resolved, real) &&
                                        !strcmp(real, real_file.data()))))
                continue;
            j.argv.append(a);
        }
        for (size_t k = 0; k < extra_options.count; k++)
            j.argv.append(extra_options[k]);
        j.argv.append("-fsyntax-only");
        j.argv.append("-fcxx-dump=bindings");
        j.argv.append(names_option);
        j.argv.append(c.file);
        j.argv.append(nullptr);
        j.argv.count--;
        /* the translation units that cannot name the entity: none of the
           files their dependency file lists holds the old name */
        if (!state.types)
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
    Array<Job> split;
    for (size_t k = 0; k < state.jobs.count; k++) {
        Job &j = state.jobs[k];
        size_t first = state.chunks.count, parts = 0;
        if (!j.skipped)
            parts = unity_split(*j.c, part_bytes);
        if (!parts) {
            split.append(j);
            continue;
        }
        for (size_t p = 0; p < parts; p++) {
            Job part = j;
            part.argv = Array<const char *>();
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
Array<Record> first_pass_records()
{
    Array<Record> all;
    for (size_t k = 0; k < state.jobs.count; k++) {
        Job &j = state.jobs[k];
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

/* a token written in one place is one entity whatever the translation unit:
   two keys at a site (a forward declaration is the first declaration in one
   unit, the definition in another) are one entity, which gets the smaller of
   them; a site a macro made is not merged (its expansions differ) */
uint64_t key_of(const Record &r)
{
    return (static_cast<uint64_t>(r.key_file) << 32) | r.key_offset;
}

size_t stop_of(const Array<Record> &all, size_t i);

/* the merged keys and each one's parent in the merge */
Array<uint64_t> merged_keys;
Array<uint32_t> merged_parent;

/* the key an entity's key is merged into (its own when it is not) */
uint64_t key_canonical(uint64_t key)
{
    size_t lo = 0, hi = merged_keys.count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (merged_keys[mid] < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == merged_keys.count || merged_keys[lo] != key)
        return key;
    auto x = static_cast<uint32_t>(lo);
    while (merged_parent[x] != x)
        x = merged_parent[x];
    return merged_keys[x];
}

void keys_merge(Array<Record> &all)
{
    Array<uint64_t> keys;
    for (size_t i = 0; i < all.count; i++)
        if (all[i].key_file != UINT32_MAX)
            keys.append(key_of(all[i]));
    std::sort(keys.items, keys.items + keys.count,
              [](uint64_t x, uint64_t y) { return x < y; });
    size_t unique = 0;
    for (size_t i = 0; i < keys.count; i++)
        if (!unique || keys[i] != keys[unique - 1])
            keys[unique++] = keys[i];
    keys.count = unique;
    Array<uint32_t> parent;
    for (size_t i = 0; i < unique; i++)
        parent.append(static_cast<uint32_t>(i));
    auto id_of = [&](const Record &r) {
        uint64_t k = key_of(r);
        size_t lo = 0, hi = unique;
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            if (keys[mid] < k)
                lo = mid + 1;
            else
                hi = mid;
        }
        return static_cast<uint32_t>(lo);
    };
    auto root_of = [&](uint32_t x) {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };
    for (size_t i = 0; i < all.count;) {
        size_t stop = stop_of(all, i);
        uint32_t first = UINT32_MAX;
        bool macro = false;
        for (size_t q = i; q < stop; q++)
            macro |= all[q].role == 'e' || all[q].role == 'm';
        for (size_t q = i; q < stop && !macro; q++) {
            if (all[q].key_file == UINT32_MAX)
                continue;
            uint32_t id = root_of(id_of(all[q]));
            if (first == UINT32_MAX) {
                first = id;
                continue;
            }
            /* (the smaller key is the root) */
            if (id < first)
                parent[first] = id;
            else
                parent[id] = first;
            first = root_of(first);
        }
        i = stop;
    }
    for (size_t i = 0; i < all.count; i++) {
        if (all[i].key_file == UINT32_MAX)
            continue;
        uint64_t k = keys[root_of(id_of(all[i]))];
        all[i].key_file = static_cast<uint32_t>(k >> 32);
        all[i].key_offset = static_cast<uint32_t>(k);
    }
    /* (kept for key_canonical: the roots are final) */
    for (size_t i = 0; i < unique; i++)
        parent[i] = root_of(static_cast<uint32_t>(i));
    merged_keys = keys;
    merged_parent = parent;
}

/* the key of the entity the selected token names */
void entity_of(const Array<Record> &all, uint32_t file, uint32_t offset,
               uint32_t *key_file, uint32_t *key_offset)
{
    *key_file = UINT32_MAX;
    *key_offset = 0;
    for (size_t i = 0; i < all.count; i++) {
        const Record &r = all[i];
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
size_t edits_plan(const Array<Record> &all, uint32_t key_file,
                  uint32_t key_offset)
{
    size_t unbound = 0, occurrences = 0;
    for (size_t i = 0; i < all.count;) {
        size_t stop = i;
        bool mine = false, other = false, expanded = false, any_bound = false,
             renamed_spelling = false;
        while (stop < all.count && all[stop].file == all[i].file &&
               all[stop].offset == all[i].offset) {
            const Record &r = all[stop];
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
        RenameState::Edited *e = edit_of(all[i - 1].file);
        if (!e) {
            RenameState::Edited n = {};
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
        RenameState::Edited &e = state.edits[i];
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
        Job &j = state.jobs[k];
        for (size_t i = 0; i < j.first.count && !j.again; i++)
            j.again = edit_of(j.first[i].file) != nullptr;
        again += j.again;
    }
    return again;
}

/* the second pass's records of a job against its first pass's, moved */
void second_pass_check(Job &j)
{
    Array<Record> expected;
    for (size_t i = 0; i < j.first.count; i++) {
        Record r = j.first[i];
        if (state.types) {
            uint32_t now = respelled(r.file, r.offset);
            if (now != UINT32_MAX)
                r.spelling = now;
        } else if (edited_at(r.file, r.offset))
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
    common::keep_min(n, j.second.count);
    size_t i = 0;
    while (i < n && !record_order(expected[i], j.second[i]))
        i++;
    if (i == n && expected.count == j.second.count) {
        free(expected.items);
        return;
    }
    const Record *r = nullptr;
    if (i < expected.count)
        r = &expected[i];
    else if (i < j.second.count)
        r = &j.second[i];
    if (r)
        refuse("the rename changes name resolution in %s, near %s@%u",
               j.c->file, state.files.names[r->file], r->offset);
    refuse("the rename changes name resolution in %s", j.c->file);
}

/* ---- --types: every snake_case type to CamelCase ---- */

/* one type to rename */
struct TypeEntity {
    uint32_t key_file, key_offset;     /* its first declared name */
    uint32_t scope_file, scope_offset; /* the scope it is declared in */
    uint32_t old_spelling, new_spelling;
    const char *why = nullptr; /* left as it is, and why */
};

Array<TypeEntity> type_entities;
Array<const char *> under_prefixes; /* real paths, each with its '/' */

bool under_a_prefix(const char *path)
{
    for (size_t i = 0; i < under_prefixes.count; i++)
        if (!strncmp(path, under_prefixes[i], strlen(under_prefixes[i])))
            return true;
    return false;
}

bool snake_case(const char *s, size_t n)
{
    if (!n || !(s[0] >= 'a' && s[0] <= 'z'))
        return false;
    for (size_t i = 0; i < n; i++) {
        bool lower = s[i] >= 'a' && s[i] <= 'z',
             digit = s[i] >= '0' && s[i] <= '9';
        if (!lower && !digit && s[i] != '_')
            return false;
        if (s[i] == '_' && (i + 1 == n || s[i + 1] == '_' || i == 0))
            return false;
    }
    return true;
}

/* an enumerator to rename: words of one case, upper or lower, with
   underscores (FOO_BAR, foo_bar, default_) */
bool one_case(const char *s, size_t n)
{
    bool lower = false, upper = false;
    for (size_t i = 0; i < n; i++) {
        lower |= s[i] >= 'a' && s[i] <= 'z';
        upper |= s[i] >= 'A' && s[i] <= 'Z';
    }
    return lower != upper;
}

/* the CamelCase spelling: each word's first letter upper case, the rest
   lower, the underscores gone; a word of digits only (x86_64) keeps its
   place */
uint32_t camel_of(uint32_t spelling)
{
    const char *s = state.spellings[spelling];
    size_t n = state.spelling_lengths[spelling];
    char *t = static_cast<char *>(malloc(n + 1));
    if (!t)
        refuse("out of memory");
    size_t m = 0;
    bool word = true;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '_') {
            word = true;
            continue;
        }
        char c = s[i];
        if (word && c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
        else if (!word && c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
        t[m++] = c;
        word = false;
    }
    uint32_t id = spelling_of(t, m, true);
    free(t);
    return id;
}

int entity_order(const void *a, const void *b)
{
    const TypeEntity &x = *static_cast<const TypeEntity *>(a);
    const TypeEntity &y = *static_cast<const TypeEntity *>(b);
    if (int c = order_of(x.key_file, y.key_file))
        return c;
    return order_of(x.key_offset, y.key_offset);
}

TypeEntity *entity_at(uint32_t file, uint32_t offset)
{
    size_t lo = 0, hi = type_entities.count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        const TypeEntity &e = type_entities[mid];
        if (e.key_file < file || (e.key_file == file && e.key_offset < offset))
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo < type_entities.count && type_entities[lo].key_file == file &&
        type_entities[lo].key_offset == offset)
        return &type_entities[lo];
    return nullptr;
}

/* the types the first pass found: a declaration of a type that is its own
   key, spelled snake_case */
void entities_find(const Array<Record> &all, bool every_name)
{
    for (size_t i = 0; i < all.count; i++) {
        const Record &r = all[i];
        if (r.role != 'd' || r.kind == 'o' || r.key_file != r.file ||
            r.key_offset != r.offset)
            continue;
        if (!under_a_prefix(state.files.names[r.file]))
            continue;
        if (r.kind == 'k' && !state.enumerators)
            continue;
        const char *spelled = state.spellings[r.spelling];
        size_t length = state.spelling_lengths[r.spelling];
        bool wanted = snake_case(spelled, length);
        if (r.kind == 'k')
            wanted = one_case(spelled, length);
        if (!every_name && !wanted)
            continue;
        TypeEntity e = {};
        e.key_file = r.file;
        e.key_offset = r.offset;
        e.scope_file = r.scope_file;
        e.scope_offset = r.scope_offset;
        e.old_spelling = r.spelling;
        e.new_spelling = UINT32_MAX;
        type_entities.append(e);
    }
    /* (all is sorted by place, so by key; one entity declared twice by a
       macro would repeat) */
    size_t kept = 0;
    for (size_t i = 0; i < type_entities.count; i++)
        if (!kept || entity_order(&type_entities[i], &type_entities[kept - 1]))
            type_entities[kept++] = type_entities[i];
    type_entities.count = kept;
    for (size_t i = 0; i < type_entities.count; i++) {
        TypeEntity &e = type_entities[i];
        e.new_spelling = camel_of(e.old_spelling);
        /* (_2D would become 2d) */
        if (!identifier(state.spellings[e.new_spelling]))
            e.why = "its CamelCase spelling is no identifier";
    }
}

/* ---- the types as a list, and renamed from a list ---- */

const char *kind_word(char kind)
{
    switch (kind) {
    case 'c':
        return "class";
    case 'u':
        return "union";
    case 'e':
        return "enum";
    case 't':
        return "typedef";
    case 'k':
        return "enumerator";
    default:
        return "template";
    }
}

/* the types the first pass found, one per line: FILE:LINE:COLUMN, kind and
   name, tab separated; a script renames each with FILE LINE:COLUMN NEW */
void types_list(const Array<Record> &all, const char *cwd)
{
    size_t n = strlen(cwd);
    uint32_t file = UINT32_MAX;
    char *text = nullptr;
    size_t length = 0, at = 0;
    unsigned line = 1, column_from = 0;
    for (size_t i = 0; i < all.count; i++) {
        const Record &r = all[i];
        if (r.role != 'd' || r.kind == 'o' || r.key_file != r.file ||
            r.key_offset != r.offset || (r.kind == 'k' && !state.enumerators) ||
            !under_a_prefix(state.files.names[r.file]))
            continue;
        if (i && all[i - 1].file == r.file && all[i - 1].offset == r.offset)
            continue;
        if (r.file != file) {
            free(text);
            text = file_read(state.files.names[r.file], &length);
            file = r.file;
            at = 0;
            line = 1;
            column_from = 0;
        }
        while (at < r.offset && at < length) {
            if (text[at++] == '\n') {
                line++;
                column_from = static_cast<unsigned>(at);
            }
        }
        const char *label = state.files.names[r.file];
        if (!strncmp(label, cwd, n) && label[n] == '/')
            label += n + 1;
        printf("%s:%u:%u\t%s\t%s\n", label, line, (r.offset - column_from + 1),
               kind_word(r.kind), state.spellings[r.spelling]);
    }
    free(text);
}

/* the end of the records of the token at all[i] */
size_t stop_of(const Array<Record> &all, size_t i)
{
    size_t stop = i;
    while (stop < all.count && all[stop].file == all[i].file &&
           all[stop].offset == all[i].offset)
        stop++;
    return stop;
}

/* which entities stay as they are; the spellings the unbound tokens and the
   macros use */
void entities_block(const Array<Record> &all)
{
    /* spelling -> a token of it is bound to nothing: its place plus one */
    Array<uint64_t> loose;
    loose.items = static_cast<uint64_t *>(calloc(state.spellings.count + 1, 8));
    loose.count = state.spellings.count;
    Array<uint8_t> present;
    present.items =
        static_cast<uint8_t *>(calloc(state.spellings.count + 1, 1));
    present.count = state.spellings.count;
    for (size_t i = 0; i < all.count; i++)
        present[all[i].spelling] = 1;
    for (size_t i = 0; i < all.count;) {
        size_t stop = stop_of(all, i);
        size_t keys = 0, unkeyed = 0;
        bool expanded = false;
        for (size_t q = i; q < stop; q++) {
            expanded |= all[q].role == 'e';
            keys += all[q].key_file != UINT32_MAX;
            /* (a token bound to a variable, a function or the like has no
               key and is not a type's: only an unbound token, or a type
               with no declared name, counts) */
            unkeyed += all[q].key_file == UINT32_MAX &&
                       (all[q].role == 'n' || all[q].kind != 'o') &&
                       under_a_prefix(state.files.names[all[q].file]);
        }
        const Record &first = all[i];
        if (!keys && unkeyed && !loose[first.spelling] &&
            under_a_prefix(state.files.names[first.file]))
            loose[first.spelling] = (static_cast<uint64_t>(first.file) << 32) |
                                    first.offset | (1ull << 63);
        for (size_t q = i; q < stop; q++) {
            if (all[q].key_file == UINT32_MAX)
                continue;
            TypeEntity *e = entity_at(all[q].key_file, all[q].key_offset);
            if (!e || e->why)
                continue;
            /* (a token a macro made names its entity at the macro's place,
               where many entities can meet) */
            if (expanded)
                e->why = "a token made by ## or # names it";
            else if (unkeyed) {
                char *w = static_cast<char *>(malloc(PATH_MAX + 80));
                snprintf(w, PATH_MAX + 80,
                         "%s@%u: a token of its name is unbound or bound to "
                         "no declared name where %s",
                         state.files.names[first.file], first.offset,
                         "a macro was expanded");
                e->why = w;
            } else if (keys > 1) {
                for (size_t r = i; r < stop && !e->why; r++)
                    if (all[r].key_file != UINT32_MAX &&
                        !has_key(all[r], e->key_file, e->key_offset))
                        e->why = "its name is bound to another entity too";
            }
            /* a file the rename cannot edit names it (a library looking a
               member up by its name: value_type, iterator) */
            if (!e->why && !expanded &&
                !under_a_prefix(state.files.names[first.file])) {
                char *w = static_cast<char *>(malloc(PATH_MAX + 80));
                snprintf(w, PATH_MAX + 80, "%s@%u, outside --under, names it",
                         state.files.names[first.file], first.offset);
                e->why = w;
            }
            if (!e->why && first.spelling != e->old_spelling)
                e->why = "another spelling names it";
        }
        i = stop;
    }
    for (size_t k = 0; k < type_entities.count; k++) {
        TypeEntity &e = type_entities[k];
        if (!e.why && loose[e.old_spelling]) {
            char *w = static_cast<char *>(malloc(PATH_MAX + 80));
            uint64_t at = loose[e.old_spelling];
            snprintf(w, PATH_MAX + 80, "%s@%u is bound to nothing",
                     state.files.names[(at >> 32) & 0x7fffffff],
                     static_cast<uint32_t>(at));
            e.why = w;
        }
        /* the new name is spelled by another type: a clash when that type is
           declared in the same file (the same namespace, most often), and
           the second pass finds the rest */
        if (!e.why && present[e.new_spelling]) {
            for (size_t i = 0; i < all.count && !e.why; i++)
                if (all[i].spelling == e.new_spelling && all[i].role == 'd' &&
                    all[i].kind != 'o' && all[i].file == e.key_file &&
                    all[i].scope_file == e.scope_file &&
                    all[i].scope_offset == e.scope_offset)
                    e.why = "the new name is in use";
        }
    }
    /* two names of one scope that would become the same (foo_1, foo1) */
    for (size_t k = 0; k < type_entities.count; k++)
        for (size_t m = k + 1; m < type_entities.count; m++) {
            TypeEntity &a = type_entities[k], &b = type_entities[m];
            if (a.new_spelling == b.new_spelling &&
                a.old_spelling != b.old_spelling && a.key_file == b.key_file &&
                a.scope_file == b.scope_file &&
                a.scope_offset == b.scope_offset) {
                a.why = "another name here becomes the same";
                b.why = a.why;
            }
        }
    free(loose.items);
    free(present.items);
}

/* a macro of the type's name (#define UInt128 common::f128_u) makes the tokens
   of that spelling in a macro's body, which no translation unit sees as the
   type's name: the entity stays.  The files the records name are read for
   their #define lines */
void entities_block_macros(const Array<Record> &all)
{
    uint32_t last_file = UINT32_MAX;
    for (size_t i = 0; i < all.count; i++) {
        if (all[i].file == last_file)
            continue;
        last_file = all[i].file;
        size_t n = 0;
        char *text = file_read(state.files.names[last_file], &n);
        for (size_t p = 0; p < n;) {
            size_t q = p;
            while (q < n && (text[q] == ' ' || text[q] == '\t'))
                q++;
            if (q < n && text[q] == '#') {
                q++;
                while (q < n && (text[q] == ' ' || text[q] == '\t'))
                    q++;
                if (q + 6 < n && !memcmp(text + q, "define", 6) &&
                    (text[q + 6] == ' ' || text[q + 6] == '\t')) {
                    q += 6;
                    while (q < n && (text[q] == ' ' || text[q] == '\t'))
                        q++;
                    size_t e = q;
                    while (e < n && name_character(text[e]))
                        e++;
                    uint32_t spelling = spelling_of(text + q, e - q, false);
                    if (spelling != UINT32_MAX) {
                        for (size_t k = 0; k < type_entities.count; k++)
                            if (type_entities[k].old_spelling == spelling &&
                                !type_entities[k].why)
                                type_entities[k].why = "a macro has its name";
                    }
                }
            }
            while (p < n && text[p] != '\n')
                p++;
            p++;
        }
        free(text);
    }
}

/* the places to edit: every token bound to an entity that stays unblocked;
   the count */
size_t type_edits_plan(const Array<Record> &all)
{
    size_t occurrences = 0;
    for (size_t i = 0; i < all.count;) {
        size_t stop = i;
        TypeEntity *e = nullptr;
        while (stop < all.count && all[stop].file == all[i].file &&
               all[stop].offset == all[i].offset) {
            if (all[stop].key_file != UINT32_MAX && all[stop].role != 'e' && !e)
                e = entity_at(all[stop].key_file, all[stop].key_offset);
            stop++;
        }
        uint32_t file = all[i].file, offset = all[i].offset;
        i = stop;
        if (!e || e->why)
            continue;
        RenameState::Edited *ed = edit_of(file);
        if (!ed) {
            RenameState::Edited n = {};
            n.file = file;
            n.real = state.files.names[file];
            ed = &state.edits.append(n);
            while (state.edit_slot.count <= file)
                state.edit_slot.append(-1);
            state.edit_slot[file] = static_cast<int32_t>(state.edits.count - 1);
        }
        ed->offsets.append(offset);
        ed->entities.append(static_cast<uint32_t>(e - type_entities.items));
        occurrences++;
    }
    return occurrences;
}

uint32_t respelled_impl(uint32_t file, uint32_t offset)
{
    const RenameState::Edited *e = edit_of(file);
    if (!e)
        return UINT32_MAX;
    size_t lo = 0, hi = e->offsets.count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (e->offsets[mid] < offset)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo < e->offsets.count && e->offsets[lo] == offset)
        return type_entities[e->entities[lo]].new_spelling;
    return UINT32_MAX;
}

/* each edited file's new text, and the growth at each edit */
void type_edited_texts()
{
    for (size_t i = 0; i < state.edits.count; i++) {
        RenameState::Edited &e = state.edits[i];
        e.text = file_read(e.real, &e.length);
        common::Buffer b = {};
        size_t last = 0;
        int64_t shift = 0;
        for (size_t k = 0; k < e.offsets.count; k++) {
            uint32_t o = e.offsets[k];
            const TypeEntity &t = type_entities[e.entities[k]];
            size_t old_n = state.spelling_lengths[t.old_spelling];
            if (o + old_n > e.length ||
                memcmp(e.text + o, state.spellings[t.old_spelling], old_n))
                refuse("%s@%u: the source changed", e.real, o);
            common::buffer_append(&b, e.text + last, o - last);
            common::buffer_append(&b, state.spellings[t.new_spelling],
                                  state.spelling_lengths[t.new_spelling]);
            last = o + old_n;
            shift +=
                static_cast<int64_t>(state.spelling_lengths[t.new_spelling]) -
                static_cast<int64_t>(old_n);
            e.shifts.append(shift);
        }
        common::buffer_append(&b, e.text + last, e.length - last);
        e.updated = b.p;
        e.updated_length = b.n;
    }
}

/* types mode's second pass of one job against its first, moved.  The
   translation units write the non-type tokens spelled like a type, so a
   rename changes what they write: a token spelled like a renamed type's old
   name that is not edited is no longer written (the type is gone), and one
   spelled like a new name is written now.  The second kind is a name clash
   (a variable, a member or a function of the new name, which the first pass
   could not see): that entity stays as it is, and the plan is made again.
   False when one did.  Any other difference is fatal as in the first mode. */
bool types_second_check(Job &j, const Array<uint8_t> &old_of_renamed,
                        const Array<int32_t> &entity_of_new)
{
    /* (the front end lists an unbound token by the hash of its spelling, so
       a token another spelling collides with comes and goes with the set
       of type spellings: only a token of a renamed spelling counts; nor one of a file the
       rename cannot edit) */
    auto collision = [&](const Record &r) {
        /* (a library's template instantiated or not, and the bindings
           inside it with it: no rename of ours edits those files) */
        if (!under_a_prefix(state.files.names[r.file]))
            return true;
        if (r.kind != 'o' || r.spelling >= old_of_renamed.count)
            return false;
        return entity_of_new[r.spelling] < 0;
    };
    Array<Record> expected;
    Array<uint64_t> skipped_others;
    for (size_t i = 0; i < j.first.count; i++) {
        Record r = j.first[i];
        if (collision(r)) {
            /* (a constructor's or destructor's name is such a token: the
               second pass has it with the new spelling there) */
            if (r.kind == 'o')
                skipped_others.append((static_cast<uint64_t>(r.file) << 32) |
                                      moved(r.file, r.offset));
            continue;
        }
        uint32_t now = respelled(r.file, r.offset);
        if (now != UINT32_MAX)
            r.spelling = now;
        else if (r.key_file != UINT32_MAX) {
            /* (an unedited token of a renamed entity: the entity's old name
               is not written any more) */
            uint64_t canonical = key_canonical(key_of(r));
            const TypeEntity *named =
                entity_at(static_cast<uint32_t>(canonical >> 32),
                          static_cast<uint32_t>(canonical));
            if (named && !named->why)
                continue;
        }
        r.offset = moved(r.file, r.offset);
        if (r.key_file != UINT32_MAX)
            r.key_offset = moved(r.key_file, r.key_offset);
        expected.append(r);
    }
    records_sort(expected);
    records_read(j, j.second);
    records_sort(j.second);
    size_t a = 0, b = 0;
    bool clash = false;
    while (a < expected.count || b < j.second.count) {
        int c = 0;
        if (a == expected.count)
            c = 1;
        else if (b == j.second.count)
            c = -1;
        else
            c = record_order(expected[a], j.second[b]);
        if (!c) {
            a++;
            b++;
            continue;
        }
        if (c < 0 && collision(expected[a])) {
            a++;
            continue;
        }
        if (c < 0) {
            refuse("the rename changes name resolution in %s, near %s@%u: "
                   "%s is no longer written",
                   j.c->file, state.files.names[expected[a].file],
                   expected[a].offset, state.spellings[expected[a].spelling]);
        }
        const Record &x = j.second[b++];
        if (collision(x))
            continue;
        if (x.kind == 'o') {
            uint64_t at = (static_cast<uint64_t>(x.file) << 32) | x.offset;
            bool same = false;
            for (size_t q = 0; q < skipped_others.count && !same; q++)
                same = skipped_others[q] == at;
            if (same)
                continue;
        }
        if (x.spelling < entity_of_new.count &&
            entity_of_new[x.spelling] >= 0) {
            TypeEntity &t =
                type_entities[static_cast<size_t>(entity_of_new[x.spelling])];
            if (!t.why) {
                char *w = static_cast<char *>(malloc(PATH_MAX + 80));
                snprintf(w, PATH_MAX + 80, "%s@%u is spelled like its new name",
                         state.files.names[x.file], x.offset);
                t.why = w;
            }
            clash = true;
            continue;
        }
        refuse("the rename changes name resolution in %s, near %s@%u: %s is "
               "written now",
               j.c->file, state.files.names[x.file], x.offset,
               state.spellings[x.spelling]);
    }
    free(expected.items);
    free(skipped_others.items);
    return !clash;
}

int types_main(const Options &o)
{
    state.types = true;
    state.enumerators = o.enumerators;
    {
        std::array<char, PATH_MAX> cwd_real;
        Array<const char *> under = o.under;
        if (!under.count)
            under.append(".");
        for (size_t i = 0; i < under.count; i++) {
            if (!port::path_real(under[i], cwd_real.data()))
                refuse("--under %s: %s", under[i], strerror(errno));
            std::array<char, PATH_MAX + 2> with_slash;
            /* the separator that port::path_real's paths use (Windows: '\\') */
            const char *separator = "/";

            if (strchr(cwd_real.data(), '\\'))
                separator = "\\";
            snprintf(with_slash.data(), sizeof with_slash, "%s%s",
                     cwd_real.data(), separator);
            under_prefixes.append(
                copy_of(with_slash.data(), strlen(with_slash.data())));
        }
    }
    state.old_name = state.new_name = "";
    state.old_length = 0;
    state.new_length = SIZE_MAX;
    std::array<char, PATH_MAX> cwd;
    if (!port::path_current_directory(cwd.data(), sizeof cwd))
        refuse("no current directory");
    state.commands = commands_read(o.commands);
    jobs_make();
    if (!state.jobs.count)
        refuse("no compile commands in %s", o.commands);
    size_t units = state.jobs.count;
    jobs_split(o.part_bytes);
    cplusplus_source_overlay_set(overlay, nullptr);

    /* 1: every translation unit's types */
    pass_run(o.width);
    Array<Record> all = first_pass_records();
    if (o.list_types) {
        types_list(all, cwd.data());
        return 0;
    }

    /* 2: the entities and what stops each, the edits; 3: the translation
       units that read an edited file, again (a clash a second pass shows
       leaves its entity alone and plans again) */
    keys_merge(all);
    entities_find(all, false);
    entities_block(all);
    entities_block_macros(all);
    size_t occurrences = 0, again = 0;
    for (int round = 0;; round++) {
        for (size_t i = 0; i < state.edits.count; i++)
            free(state.edits[i].offsets.items);
        state.edits.count = 0;
        state.edit_slot.count = 0;
        for (size_t k = 0; k < state.jobs.count; k++)
            state.jobs[k].again = false;
        state.second_pass = false;
        occurrences = type_edits_plan(all);
        type_edited_texts();
        again = jobs_again();
        if (!o.verify)
            break;
        state.second_pass = true;
        pass_run(o.width);
        Array<uint8_t> old_of_renamed;
        old_of_renamed.items =
            static_cast<uint8_t *>(calloc(state.spellings.count + 1, 1));
        old_of_renamed.count = state.spellings.count;
        Array<int32_t> entity_of_new;
        entity_of_new.items =
            static_cast<int32_t *>(calloc(state.spellings.count + 1, 4));
        entity_of_new.count = state.spellings.count;
        for (size_t k = 0; k < state.spellings.count; k++)
            entity_of_new[k] = -1;
        for (size_t k = 0; k < type_entities.count; k++) {
            if (type_entities[k].why)
                continue;
            old_of_renamed[type_entities[k].old_spelling] = 1;
            entity_of_new[type_entities[k].new_spelling] =
                static_cast<int32_t>(k);
        }
        /* (a spelling another type, left alone, still has is still written) */
        for (size_t k = 0; k < type_entities.count; k++)
            if (type_entities[k].why)
                old_of_renamed[type_entities[k].old_spelling] = 0;
        bool clean = true;
        for (size_t k = 0; k < state.jobs.count; k++)
            if (state.jobs[k].again)
                clean &= types_second_check(state.jobs[k], old_of_renamed,
                                            entity_of_new);
        free(old_of_renamed.items);
        free(entity_of_new.items);
        if (clean)
            break;
        if (round > 20)
            refuse("the name clashes do not settle");
    }
    cplusplus_source_overlay_set(nullptr, nullptr);

    /* 4: the patch; the entities left alone */
    size_t n = strlen(cwd.data()), kept = 0;
    for (size_t i = 0; i < state.edits.count; i++) {
        RenameState::Edited &e = state.edits[i];
        const char *label = e.real;
        if (!strncmp(label, cwd.data(), n) && label[n] == '/')
            label += n + 1;
        diff_print(label, e.text, e.length, e.updated, e.updated_length);
    }
    fflush(stdout);
    for (size_t i = 0; i < type_entities.count; i++) {
        const TypeEntity &t = type_entities[i];
        if (t.why)
            fprintf(stderr, "vpp: rename-symbol: %s@%u: %s stays: %s\n",
                    state.files.names[t.key_file], t.key_offset,
                    state.spellings[t.old_spelling], t.why);
        else
            kept++;
    }
    fprintf(stderr,
            "vpp: rename-symbol: %zu types, %zu occurrences in %zu files "
            "(%zu types left alone); %zu translation units, %zu jobs, %zu "
            "checked again\n",
            kept, occurrences, state.edits.count, type_entities.count - kept,
            units, state.jobs.count, again);
    return 0;
}

uint32_t respelled(uint32_t file, uint32_t offset)
{
    return respelled_impl(file, offset);
}

} // namespace

int rename_symbol_main(int argc, char **argv)
{
    Options o = options_read(argc, argv);
    if (o.width > 0)
        port::task_budget_set(o.width);
    for (size_t k = 0; k < o.system_includes.count; k++) {
        extra_options.append("-isystem");
        extra_options.append(o.system_includes[k]);
    }
    if (o.types)
        return types_main(o);
    std::array<char, PATH_MAX> cwd;
    if (!port::path_current_directory(cwd.data(), sizeof cwd))
        refuse("no current directory");
    uint32_t selected_file = 0, selected = 0;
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
    Array<Record> all = first_pass_records();

    /* 2: the entity, its tokens, the edits */
    uint32_t key_file = 0, key_offset = 0;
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
        RenameState::Edited &e = state.edits[i];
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
