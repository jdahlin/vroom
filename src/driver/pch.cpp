/*
 * pch.cpp: precompiled headers with clang's command line (doc/PLAN-pch.md P1).
 *
 * A vcc PCH is a recipe, not clang's format: the header it was made from, the
 * options that must match, the -D of its command line and every input file
 * with size and modification time.  Using it validates those, then includes
 * the header first, as -include would (the front end analyses it again, or
 * takes it from a prefix worker later).  A clang-made .pch is "not a PCH".
 */
#include "driver-internal.h"

#include "common/digest.h"

#include <sys/stat.h>

namespace driver
{

static const char magic[] = "VCCPCH 1\n";

/* the options a PCH must be used with unchanged */
static void pch_options_text(const Job *job, char *out, size_t cap)
{
    snprintf(out, cap, "lang %d %d\nopt %d\npic %d %d\nfast %d\n", job->cxx,
             job->standard, job->optimization_level, job->pic, job->pie,
             job->fast_math);
}

/* "#define N V" lines: the name of one, and where its value starts */
static bool define_split(const char *line, size_t n, char *name, size_t cap,
                         const char **value, size_t *value_length)
{
    if (n < 9 || strncmp(line, "#define ", 8))
        return false;
    size_t k = 0;
    const char *s = line + 8;
    const char *end = line + n;
    while (s + k < end && s[k] != ' ' && k + 1 < cap) {
        name[k] = s[k];
        k++;
    }
    name[k] = 0;
    *value = s + k + (s + k < end);
    *value_length = static_cast<size_t>(end - *value);
    return true;
}

/* The file's text up to its end, or nullptr */
static char *file_read(const char *path, size_t *length)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return nullptr;
    size_t cap = 1 << 16, n = 0;
    char *s = static_cast<char *>(malloc(cap + 1));
    size_t r;
    while ((r = fread(s + n, 1, cap - n, f)) > 0) {
        n += r;
        if (n == cap) {
            cap *= 2;
            s = static_cast<char *>(realloc(s, cap + 1));
        }
    }
    fclose(f);
    s[n] = 0;
    *length = n;
    return s;
}

/* the build's options a worker analyses the prefix with: not the files, the
   output and dependency options, the PCH options (one `arg` line each) */
static void pch_arguments(Buffer *b, int argc, char **argv)
{
    static const char *const with_value[] = {
        "-o", "-MF",      "-MT",          "-MQ",
        "-x", "-include", "-include-pch", "-imacros"};
    char text[64];

    snprintf(text, sizeof text, "arguments\n");
    driver::buffer_append_string(b, text);
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool skip = false;

        if (!strcmp(a, "-Xclang") && i + 1 < argc)
            a = argv[++i];
        for (const char *w : with_value)
            if (!strcmp(a, w)) {
                skip = true;
                i++;
                if (i < argc && !strcmp(argv[i], "-Xclang") && i + 1 < argc)
                    i++;
            }
        if (skip || a[0] != '-' || !strcmp(a, "-c") || !strcmp(a, "-MD") ||
            !strcmp(a, "-MMD") || !strcmp(a, "-emit-pch") ||
            !strncmp(a, "-fpch-", 6) || !strcmp(a, "-fno-pch-timestamp") ||
            !strcmp(a, "-Winvalid-pch") || strchr(a, 0x0a))
            continue;
        driver::buffer_append_string(b, "arg ");
        driver::buffer_append_string(b, a);
        driver::buffer_append_string(b, "\n");
    }
}

VPRIV int pch_write(const Job *job, const pp::Context *p, const char *cwd,
                    const char *output, int argc, char **argv)
{
    static _Thread_local const char **names;
    static _Thread_local size_t cap;
    size_t n;
    char real[4096], text[512];
    Buffer b = {.region = &driver::buffer_region[3]};

    if (!realpath(job->main_file, real))
        snprintf(real, sizeof real, "%s", job->main_file);
    while (!names || (n = pp::file_names(p, names, cap, 0)) == cap) {
        free(names);
        if (cap)
            cap = 2 * cap;
        else
            cap = 4096;
        names = static_cast<const char **>(malloc(cap * sizeof(*names)));
    }
    driver::buffer_append_string(&b, magic);
    pch_options_text(job, text, sizeof text);
    driver::buffer_append_string(&b, text);
    /* the build's own -include files, after a chained parent's text: the
       header the TU includes may be the main file's alone (CMake) */
    size_t pre = strlen(job->pch_header) + job->include_text.length;
    if (pre) {
        snprintf(text, sizeof text, "parent %zu\n", pre);
        driver::buffer_append_string(&b, text);
        driver::buffer_append_string(&b, job->pch_header);
        driver::buffer_append(&b, job->include_text.data,
                              job->include_text.length);
    }
    driver::buffer_append_string(&b, "header ");
    driver::buffer_append_string(&b, real);
    driver::buffer_append_string(&b, "\n");
    snprintf(text, sizeof text, "defines %zu\n",
             job->command_line_defines.length);
    driver::buffer_append_string(&b, text);
    driver::buffer_append(&b, job->command_line_defines.data,
                          job->command_line_defines.length);
    for (size_t i = 0; i < n; i++) {
        struct stat st;
        char path[4096];
        const char *f = names[i];

        if (!strcmp(f, "<stdin>"))
            continue;
        if (!realpath(f, path))
            snprintf(path, sizeof path, "%s", f);
        if (stat(path, &st))
            continue;
        unsigned long long hash = 0;
        if (job->pch_content) {
            size_t fl;
            char *c = file_read(path, &fl);
            if (c) {
                hash = common::digest_xxh3(c, fl);
                free(c);
            }
        }
        snprintf(text, sizeof text, "input %lld %lld %llx ",
                 static_cast<long long>(st.st_size),
                 static_cast<long long>(st.st_mtime), hash);
        driver::buffer_append_string(&b, text);
        driver::buffer_append_string(&b, path);
        driver::buffer_append_string(&b, "\n");
    }
    pch_arguments(&b, argc, argv);
    driver::buffer_append_string(&b,
                                 "end\n"); /* a truncated file is not a PCH */
    return driver::output_file_write(cwd, output, b.data, b.length, job->errfd);
}

/* -include-pch: validate PCH against the job's options (parsed in full) and
   make its header the first thing included.  1: reported, the job ends. */
VPRIV int pch_use(Job *job)
{
    const char *path = job->pch_path;
    char abs[4096], resolved[4096];
    if (!path)
        return 0;
    /* relative to the job's directory (vccd's own is not the client's) */
    path = driver::path_resolve(job->pch_cwd, path, resolved, sizeof resolved);
    if (!realpath(path, abs))
        snprintf(abs, sizeof abs, "%s", path);
    size_t length;
    char *s = file_read(path, &length);
    int fd = job->errfd;

    if (!s) {
        dprintf(fd,
                "error: unable to read PCH file %s: 'No such file or "
                "directory'\nfatal error: PCH file '%s' not found\n"
                "2 errors generated.\n",
                abs, abs);
        return 1;
    }
    if (strncmp(s, magic, sizeof magic - 1)) {
        dprintf(fd,
                "error: input is not a PCH file: '%s'\nfatal error: file '%s' "
                "is not a valid PCH file: file doesn't start with "
                "precompiled file magic\n2 errors generated.\n",
                abs, abs);
        free(s);
        return 1;
    }
    char want[512];
    pch_options_text(job, want, sizeof want);
    const char *q = s + sizeof magic - 1;
    int status = 0;
    const char *header = nullptr;
    size_t header_length = 0;

    /* options */
    {
        int c, st, o, pic, pie, fast;
        int k = 0;
        if (sscanf(q, "lang %d %d\nopt %d\npic %d %d\nfast %d\n%n", &c, &st, &o,
                   &pic, &pie, &fast, &k) < 6) {
            dprintf(fd, "error: input is not a PCH file: '%s'\n", abs);
            free(s);
            return 1;
        }
        q += k;
        if (c != job->cxx || st != job->standard) {
            if (c && job->cxx)
                dprintf(fd,
                        "error: C++%d was disabled in precompiled file '%s' "
                        "but is currently enabled\n1 error generated.\n",
                        job->cxx, abs);
            else if (!c)
                dprintf(fd,
                        "error: C%d was enabled in precompiled file '%s' but "
                        "is currently disabled\n1 error generated.\n",
                        st, abs);
            else
                dprintf(fd,
                        "error: C++%d was enabled in precompiled file '%s' "
                        "but is currently disabled\n1 error generated.\n",
                        c, abs);
            status = 1;
        } else if (o != job->optimization_level) {
            dprintf(fd,
                    "error: OptimizationLevel differs in precompiled file "
                    "'%s' vs. current file\n1 error generated.\n",
                    abs);
            status = 1;
        } else if (pie != job->pie) {
            dprintf(fd,
                    "error: is pie differs in precompiled file '%s' vs. "
                    "current file\n1 error generated.\n",
                    abs);
            status = 1;
        } else if (fast != job->fast_math) {
            dprintf(fd,
                    "error: errno in math functions was enabled in "
                    "precompiled file '%s' but is currently disabled\n"
                    "1 error generated.\n",
                    abs);
            status = 1;
        }
    }
    char parents[8192];
    parents[0] = 0;
    if (!status && !strncmp(q, "parent ", 7)) {
        size_t pl = strtoull(q + 7, nullptr, 10);
        const char *d = strchr(q, 0x0a);
        if (!d || pl > strlen(d + 1)) {
            dprintf(fd, "error: input is not a PCH file: '%s'\n", abs);
            free(s);
            return 1;
        }
        d++;
        if (pl < sizeof parents)
            snprintf(parents, sizeof parents, "%.*s", static_cast<int>(pl), d);
        q = d + pl;
    }
    if (!status && !strncmp(q, "header ", 7)) {
        header = q + 7;
        const char *e = strchr(header, '\n');
        header_length = strlen(header);
        q = header + header_length;
        if (e) {
            header_length = static_cast<size_t>(e - header);
            q = e + 1;
        }
    }
    if (!status && !header) {
        dprintf(fd, "error: input is not a PCH file: '%s'\n", abs);
        free(s);
        return 1;
    }
    /* macros of the PCH's command line that the TU defines otherwise */
    if (!status && !strncmp(q, "defines ", 8)) {
        size_t dl = strtoull(q + 8, nullptr, 10);
        const char *d = strchr(q, '\n');
        if (!d || dl > strlen(d + 1)) {
            dprintf(fd, "error: input is not a PCH file: '%s'\n", abs);
            free(s);
            return 1;
        }
        d++;
        const char *de = d + dl;
        q = de;
        while (d < de) {
            const char *e = static_cast<const char *>(
                memchr(d, 0x0a, static_cast<size_t>(de - d)));
            char name[256];
            const char *v;
            size_t vl;
            if (!e)
                break;
            if (define_split(d, static_cast<size_t>(e - d), name, sizeof name,
                             &v, &vl)) {
                const char *t = job->command_line_defines.data;
                const char *te = t + job->command_line_defines.length;
                while (t < te) {
                    const char *f = static_cast<const char *>(
                        memchr(t, 0x0a, static_cast<size_t>(te - t)));
                    char n2[256];
                    const char *v2;
                    size_t vl2;
                    if (!f)
                        break;
                    if (define_split(t, static_cast<size_t>(f - t), n2,
                                     sizeof n2, &v2, &vl2) &&
                        !strcmp(name, n2) && (vl != vl2 || memcmp(v, v2, vl))) {
                        dprintf(
                            fd,
                            "error: definition of macro '%s' differs "
                            "between the precompiled file '%s' ('%.*s') and "
                            "the command line ('%.*s')\n1 error generated.\n",
                            name, abs, static_cast<int>(vl), v,
                            static_cast<int>(vl2), v2);
                        status = 1;
                    }
                    t = f + 1;
                }
            }
            d = e + 1;
        }
    }
    /* input files */
    while (!status && !strncmp(q, "input ", 6)) {
        long long size, mtime;
        unsigned long long hash = 0;
        int k = 0;
        if (sscanf(q + 6, "%lld %lld %llx %n", &size, &mtime, &hash, &k) < 3 ||
            k == 0) {
            dprintf(fd, "error: input is not a PCH file: '%s'\n", abs);
            free(s);
            return 1;
        }
        const char *f = q + 6 + k;
        const char *e = strchr(f, '\n');
        char file[4096];
        struct stat st;
        size_t fl = strlen(f);
        if (e)
            fl = static_cast<size_t>(e - f);

        snprintf(file, sizeof file, "%.*s", static_cast<int>(fl), f);
        q = f + fl;
        if (e)
            q = e + 1;
        bool exists = !stat(file, &st);
        bool same_time = exists && (job->pch_no_validate ||
                                    st.st_mtime == mtime || mtime == 0);
        if (exists && !same_time && hash && st.st_size == size) {
            size_t fl2;
            char *c = file_read(file, &fl2);
            if (c) { /* built with -fpch-validate-input-files-content: the bytes decide */
                same_time = common::digest_xxh3(c, fl2) == hash;
                free(c);
            }
        }
        if (!exists || st.st_size != size || !same_time) {
            dprintf(fd,
                    "fatal error: file '%s' has been modified since the "
                    "precompiled header '%s' was built\n",
                    file, abs);
            if (!stat(file, &st) && st.st_size != size)
                dprintf(fd, "note: size changed from expected %lld to %lld\n",
                        size, static_cast<long long>(st.st_size));
            else if (!stat(file, &st))
                dprintf(fd, "note: mtime changed from expected %lld to %lld\n",
                        mtime, static_cast<long long>(st.st_mtime));
            dprintf(fd, "note: earlier input file validation has covered only "
                        "user files\n1 error generated.\n");
            status = 1;
        }
    }
    if (!status && !strncmp(q, "arguments\n", 10)) {
        q += 10;
        while (!strncmp(q, "arg ", 4)) {
            const char *e = strchr(q, 0x0a);
            if (!e)
                break;
            q = e + 1;
        }
    }
    if (!status && !strncmp(q, "arguments\n", 10)) {
        q += 10;
        while (!strncmp(q, "arg ", 4)) {
            const char *e = strchr(q, 0x0a);
            if (!e)
                break;
            q = e + 1;
        }
    }
    if (!status && strcmp(q, "end\n")) {
        dprintf(fd, "error: input is not a PCH file: '%s'\n", abs);
        free(s);
        return 1;
    }
    if (!status && header)
        snprintf(job->pch_header, sizeof job->pch_header,
                 "%s#include \"%.*s\"\n", parents,
                 static_cast<int>(header_length), header);
    free(s);
    return status;
}

} // namespace driver

namespace driver
{

/* the file beside F (F.pch, then F.gch) that is a PCH, or nullptr */
static bool pch_beside(const Job *job, const char *header, char *out,
                       size_t cap)
{
    static const char *const suffixes[] = {".pch", ".gch"};
    struct stat st;

    for (const char *suffix : suffixes) {
        char full[4200], where[4200];

        snprintf(out, cap, "%s%s", header, suffix);
        snprintf(full, sizeof full, "%s", out);
        if (!stat(driver::path_resolve(job->pch_cwd, full, where, sizeof where),
                  &st) &&
            S_ISREG(st.st_mode))
            return true;
    }
    return false;
}

/* -include F with F.pch or F.gch beside it: the PCH, for the first -include only
   (clang); an unusable file is skipped silently, a later -include warns */
VPRIV void pch_implicit(Job *job)
{
    char file[4096];

    if (job->pch_path || job->pch_ignore)
        return;
    for (int i = 1; i < job->include_file_count && i < 17; i++)
        if (pch_beside(job, job->include_later[i - 1], file, sizeof file))
            dprintf(job->errfd,
                    "vcc: warning: precompiled header '%s' was ignored because "
                    "'-include %s' is not first '-include'\n",
                    file, job->include_later[i - 1]);
    if (!job->include_first ||
        !pch_beside(job, job->include_first, file, sizeof file))
        return;
    int errfd = job->errfd;
    job->errfd = -1;
    job->pch_path = file;
    int bad = driver::pch_use(job);
    job->errfd = errfd;
    job->pch_path = nullptr;
    if (bad || !job->pch_header[0]) {
        job->pch_header[0] = 0;
        return;
    }
    /* the PCH replaces the -include: its line is the first of the text */
    char *nl = static_cast<char *>(
        memchr(job->include_text.data, 0x0a, job->include_text.length));
    if (nl) {
        size_t cut = static_cast<size_t>(nl + 1 - job->include_text.data);
        memmove(job->include_text.data, nl + 1, job->include_text.length - cut);
        job->include_text.length -= cut;
    }
}

} // namespace driver

namespace driver
{
/* ---- a precompiled header's recipe (pch.cpp) -------------------------- */

struct PchRecipe {
    char *text;
    size_t length;
    char hash[24];
    char header[4096];
    char *arguments[512];
    int argument_count;
    char *includes[16];
    int include_count;
};

static bool pch_recipe_read(const char *path, const char *cwd, PchRecipe *r)
{
    char full[4096];
    struct stat st;

    memset(r, 0, sizeof *r);
    if (path[0] == '/')
        snprintf(full, sizeof full, "%s", path);
    else
        snprintf(full, sizeof full, "%s/%s", cwd, path);
    int fd = open(full, O_RDONLY | O_CLOEXEC);

    if (fd < 0 || fstat(fd, &st) || st.st_size < 16 || st.st_size > (1 << 24)) {
        if (fd >= 0)
            close(fd);
        return false;
    }
    r->length = static_cast<size_t>(st.st_size);
    r->text = static_cast<char *>(malloc(r->length + 1));
    if (!r->text || read(fd, r->text, r->length) != st.st_size) {
        close(fd);
        return false;
    }
    close(fd);
    r->text[r->length] = 0;
    snprintf(r->hash, sizeof r->hash, "%llx",
             static_cast<unsigned long long>(
                 common::digest_xxh3(r->text, r->length)));
    char *q = r->text;
    bool cplusplus = false, header = false;

    if (strncmp(q, "VCCPCH 1\n", 9))
        return false;
    while (*q) {
        char *e = strchr(q, 0x0a);

        if (!e)
            return false;
        *e = 0;
        if (!strncmp(q, "lang ", 5)) {
            cplusplus = atoi(q + 5) != 0;
        } else if (!strncmp(q, "header ", 7)) {
            snprintf(r->header, sizeof r->header, "%s", q + 7);
            header = true;
        } else if (!strncmp(q, "arg ", 4)) {
            if (r->argument_count >= 511)
                return false;
            r->arguments[r->argument_count++] = q + 4;
        } else if (!strncmp(q, "parent ", 7) || !strncmp(q, "defines ", 8)) {
            /* a block of N bytes after the line */
            size_t n = strtoull(strchr(q, 0x20) + 1, nullptr, 10);
            char *block = e + 1;

            if (n > strlen(block))
                return false;
            if (q[0] == 'p') {
                char *t = block;
                char *end = block + n;

                while (t < end) {
                    char *f = static_cast<char *>(
                        memchr(t, 0x0a, static_cast<size_t>(end - t)));

                    if (!f)
                        return false;
                    *f = 0;
                    if (strncmp(t, "#include \"", 10) || f[-1] != 0x22 ||
                        r->include_count >= 16)
                        return false;
                    f[-1] = 0;
                    r->includes[r->include_count++] = t + 10;
                    t = f + 1;
                }
            }
            q = block + n;
            continue;
        }
        q = e + 1;
    }
    return cplusplus && header;
}

/* the line the worker analyses the prefix with: the recipe's options and
   includes, the unit's own other than those a PCH's use changes (include
   path, warnings, macros, -include of the recipe's own files, -include-pch)
   and -fcxx-prefix= the recipe's header */
static bool pch_prefix_line(int argc, char **argv, const PchRecipe *r,
                            int *argc2, char ***argv2)
{
    char **v = static_cast<char **>(calloc(
        static_cast<size_t>(argc + r->argument_count + 2 * r->include_count) +
            4,
        sizeof *v));
    int n = 0;

    if (!v)
        return false;
    v[n++] = argv[0];
    for (int i = 0; i < r->argument_count; i++)
        v[n++] = r->arguments[i];
    for (int i = 0; i < r->include_count; i++) {
        v[n++] = const_cast<char *>("-include");
        v[n++] = r->includes[i];
    }
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool value = !strcmp(a, "-I") || !strcmp(a, "-isystem") ||
                     !strcmp(a, "-iquote") || !strcmp(a, "-idirafter") ||
                     !strcmp(a, "-D") || !strcmp(a, "-U") ||
                     !strcmp(a, "-include-pch");

        if (!strcmp(a, "-include") && i + 1 < argc) {
            bool known = false;

            for (int k = 0; k < r->include_count; k++)
                known |= !strcmp(argv[i + 1], r->includes[k]);
            if (!known) {
                free(v);
                return false; /* a file the prefix does not have: not ours */
            }
            i++;
            continue;
        }
        if (value) {
            i++;
            continue;
        }
        if (!strncmp(a, "-I", 2) || !strncmp(a, "-isystem", 8) ||
            !strncmp(a, "-iquote", 7) || !strncmp(a, "-idirafter", 10) ||
            !strncmp(a, "-D", 2) || !strncmp(a, "-U", 2) ||
            (a[0] == 0x2d && a[1] == 0x57) || !strcmp(a, "-pedantic") ||
            !strcmp(a, "-pedantic-errors") || !strncmp(a, "-include-pch", 12))
            continue;
        v[n++] = argv[i];
    }
    static _Thread_local char prefix[4200];

    snprintf(prefix, sizeof prefix, "-fcxx-prefix=%s", r->header);
    v[n++] = prefix;
    *argc2 = n;
    *argv2 = v;
    return true;
}

bool pch_prefix_open(const char *cwd, int argc, char **wrapped, PchPrefix *out)
{
    PchRecipe recipe = {};
    /* -Xclang X is X (CMake passes its PCH options so) */
    char **argv = static_cast<char **>(
        calloc(static_cast<size_t>(argc) + 1, sizeof *argv));
    int kept = 0;

    if (!argv)
        return false;
    for (int i = 0; i < argc; i++)
        if (!i || strcmp(wrapped[i], "-Xclang") || i + 1 >= argc)
            argv[kept++] = wrapped[i];
    argc = kept;
    const char *pch = nullptr;
    bool compile = false;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (!strcmp(a, "-include-pch") && i + 1 < argc)
            pch = argv[++i];
        else if (!strcmp(a, "-c"))
            compile = true;
        else if (!strncmp(a, "-g", 2) || !strcmp(a, "-E") || !strcmp(a, "-S") ||
                 !strcmp(a, "-fsyntax-only") || !strncmp(a, "-fcxx-", 6) ||
                 !strcmp(a, "-")) {
            free(argv);
            return false;
        }
    }
    if (!pch || !compile || !pch_recipe_read(pch, cwd, &recipe) ||
        !pch_prefix_line(argc, argv, &recipe, &out->argc, &out->argv)) {
        free(recipe.text);
        free(argv);
        return false;
    }
    free(argv);
    memcpy(out->hash, recipe.hash, sizeof out->hash);
    out->text = recipe.text; /* the lines of argv point into it */
    return true;
}

void pch_prefix_close(PchPrefix *p)
{
    free(p->text);
    free(p->argv);
    p->text = nullptr;
    p->argv = nullptr;
}

} // namespace driver
