/*
 * Snapshot suites: a case is a few compiles of one input, each run in this process
 * (driver::job_run, on the pool, its descriptors and environment its own), and the text they
 * write is compared with a checked-in file (NAME.c.stderr, NAME.expect).  `--bless` rewrites
 * the file.  No build step, no run step, no other compiler.
 */
#include "collect.h"
#include "check-internal.h"
#include "run-record.h"
#include "port/tree.h"
#include <atomic>
#include <stddef.h>
#include "common/digest.h"
#include "driver/driver.h"
#include "ld/ld.h"
#include "port/fd.h"
#include "port/clock.h"
#include "port/task.h"
#include <array>
#include <host/posix.h>
#include "port/sync.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

Probe &probe_add(Case *c, const char *const *argv, int argc,
                 const char *expect_path)
{
    Probe &p = c->probes.emplace_back();
    p.compile.argv = static_cast<char **>(
        calloc(static_cast<size_t>(argc) + 2, sizeof(char *)));
    for (int i = 0; i < argc; i++)
        p.compile.argv[p.compile.argc++] = text_dup(argv[i]);
    if (expect_path)
        p.expect_path = text_dup(expect_path);
    return p;
}

namespace
{

struct Result {
    bool ok = true;
    bool skipped = false; /* Probe::skip_if_fails */
    bool judged = false;  /* judge_case ran to the end: else NOT-RUN */
    char *detail = nullptr;
    double milliseconds = 0;
};

struct Run {
    const Options *options = nullptr;
    common::vector<Case> *cases = nullptr;
    common::vector<Result> *results = nullptr;
    const char *directory = nullptr;
};
Run run_state;

struct Captured {
    int status = 0;
    char *out = nullptr;
    char *err = nullptr;
};

char *capture_read(const char *path)
{
    size_t n = 0;
    char *text = file_text(path, &n);
    if (!text)
        return text_dup("");
    return text;
}

/* one compile in this process: the status and what it wrote to stdout and stderr */
char *replace_all(const char *text, const char *from, const char *to);

/* the link of a v++ command line, in this process */
struct InnerLink {
    port::Directory *directory;
    FILE *out, *err;
};

int link_inside(int argc, char **argv, void *context)
{
    auto *inner = static_cast<InnerLink *>(context);
    return ld::ld_main(argc, argv, inner->directory->dir(), inner->err,
                       inner->out);
}

Captured compile_run(const Case &c, const Probe &p, const char *tag,
                     const char *cwd, const char *extra_flag)
{
    /* reuse per-thread scratch files for stdout/stderr when p.verify doesn't need named files on disk */
    static thread_local int scratch_out = -1, scratch_err = -1;
    bool keep_files = false;
    for (int k = 0; k < std::ssize(c.probes); k++)
        keep_files |= c.probes[k].verify_reads_streams;
    char *out_path = nullptr;
    char *err_path = nullptr;
    int out_fd = -1, err_fd = -1;
    if (keep_files) {
        out_path = text_format("%s/%s.%s.out", run_state.directory, c.id, tag);
        err_path = text_format("%s/%s.%s.err", run_state.directory, c.id, tag);
        out_fd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        err_fd = open(err_path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    } else {
        if (scratch_out < 0) {
            std::array<char, 4096> path = {};
            scratch_out =
                port::file_temporary("snap-out", path.data(), path.size());
            scratch_err =
                port::file_temporary("snap-err", path.data(), path.size());
        }
        out_fd = scratch_out;
        err_fd = scratch_err;
        for (int fd : {out_fd, err_fd}) {
            if (ftruncate(fd, 0) == 0)
                port::file_seek(fd, 0, SEEK_SET);
        }
    }
    common::vector<char *> argv;
    argv.push_back(p.compile.argv[0]);
    if (extra_flag)
        argv.push_back(const_cast<char *>(extra_flag));
    for (int i = 1; i < p.compile.argc; i++) {
        /* (NAME=@OBJECT@: an --extern's) */
        const char *value = strstr(p.compile.argv[i], "=@OBJECT@");
        if (value)
            argv.push_back(text_format(
                "%.*s=%s/%s.obj", static_cast<int>(value - p.compile.argv[i]),
                p.compile.argv[i], run_state.directory, c.id));
        else if (!strcmp(p.compile.argv[i], "@OBJECT@"))
            argv.push_back(text_format("%s/%s.obj", run_state.directory, c.id));
        else if (!strcmp(p.compile.argv[i], "@ASSEMBLY@"))
            argv.push_back(text_format("%s/%s.s", run_state.directory, c.id));
        else if (!strcmp(p.compile.argv[i], "@THIRD_OBJECT@"))
            argv.push_back(
                text_format("%s/%s.third.obj", run_state.directory, c.id));
        else if (!strcmp(p.compile.argv[i], "@ALT_OBJECT@"))
            argv.push_back(
                text_format("%s/%s.alt.obj", run_state.directory, c.id));
        else
            argv.push_back(p.compile.argv[i]);
    }
    argv.push_back(nullptr);
    common::vector<char *> env;
    for (int i = 0; i < std::ssize(p.environment); i++)
        env.push_back(p.environment[i]);
    env.push_back(nullptr);
    driver::Environment e = {
        .cwd = cwd, .outfd = out_fd, .errfd = err_fd, .direct_output = true};
    if (!p.environment.empty())
        e.envp = env.data();
    Captured r;
    if (p.link) {
        /* vlink in this process, as vtest build does: the arguments are vlink's, relative to cwd */
        port::Directory dir(cwd);
        int dup_err = err_fd;
        if (!keep_files)
            dup_err = dup(err_fd);
        FILE *err = fdopen(dup_err, "a");
        r.status = 1;
        if (dir && err) {
            /* argv[0] picks the tool as it does for the standalone programs */
            FILE *out = fdopen(dup(out_fd), "a");
            /* (objcopy and nm keep their state in globals: one at a time) */
            static port::Mutex tools = PORT_MUTEX_INIT;
            if (!strcmp(argv[0], "vobjcopy")) {
                port::mutex_lock(&tools);
                r.status = ld::objcopy_main(static_cast<int>(argv.size()) - 1,
                                            argv.data(), dir.dir(), err);
                port::mutex_unlock(&tools);
            } else if (!strcmp(argv[0], "vnm")) {
                port::mutex_lock(&tools);
                r.status = ld::nm_main(static_cast<int>(argv.size()) - 1,
                                       argv.data(), dir.dir(), out, err);
                port::mutex_unlock(&tools);
            } else if (!strcmp(argv[0], "v++")) {
                InnerLink inner = {.directory = &dir, .out = out, .err = err};
                /* as v++'s main chooses: a Mac's link, or a Linux one */
                const int count = static_cast<int>(argv.size()) - 1;
                if (driver::darwin_link_wanted(count, argv.data()))
                    r.status = driver::darwin_link_run(count, argv.data(), &e,
                                                       link_inside, &inner);
                else
                    r.status = driver::linux_link_run(count, argv.data(), &e,
                                                      link_inside, &inner);
            } else
                r.status = ld::ld_main(static_cast<int>(argv.size()) - 1,
                                       argv.data(), dir.dir(), err, out);
            if (out)
                fclose(out);
        }
        if (err)
            fclose(err);
        else if (dup_err >= 0)
            close(dup_err);
        if (keep_files)
            err_fd = -1;
    } else {
        r.status =
            driver::job_run(static_cast<int>(argv.size()) - 1, argv.data(), &e);
        if (keep_files)
            close(err_fd);
    }
    if (keep_files) {
        close(out_fd);
        /* the status beside the captured text (Probe::verify reads it) */
        char *status_path =
            text_format("%s/%s.%s.status", run_state.directory, c.id, tag);
        FILE *sf = fopen(status_path, "w");
        if (sf) {
            fprintf(sf, "%d\n", r.status);
            fclose(sf);
        }
        free(status_path);
        r.out = capture_read(out_path);
        r.err = capture_read(err_path);
        free(out_path);
        free(err_path);
    } else {
        size_t out_len = 0, err_len = 0;
        r.out = bytes_of(out_fd, &out_len);
        r.err = bytes_of(err_fd, &err_len);
    }
    if (p.link) {
        /* the linker's name in front of its messages is not the oracle's (lld's "ld.lld: ") */
        r.err = replace_all(r.err, "vld: error: ", "error: ");
        r.err = replace_all(r.err, "vld: warning: ", "warning: ");
    }
    return r;
}

/* the text without the job's working directory in front of its paths (v++, run in that directory, writes them relative) */
char *replace_all(const char *text, const char *from, const char *to)
{
    size_t from_length = strlen(from);
    size_t to_length = strlen(to);
    size_t count = 0;
    for (const char *at = text; (at = strstr(at, from)); at += from_length)
        count++;
    char *result =
        static_cast<char *>(malloc(strlen(text) + count * (to_length + 1) + 1));
    size_t n = 0;
    for (const char *at = text; *at;) {
        if (!strncmp(at, from, from_length)) {
            memcpy(result + n, to, to_length);
            n += to_length;
            at += from_length;
            continue;
        }
        result[n++] = *at++;
    }
    result[n] = 0;
    return result;
}

char *relative_paths(const char *original, const char *cwd)
{
    const char *drive_slash = "/"; /* C:/dir is file:///C:/dir */
    if (cwd[0] == '/')
        drive_slash = "";
    char *uri = text_format("file://%s%s/", drive_slash, cwd);
    const char *text = replace_all(original, uri, "file:///SRCROOT/");
    free(uri);
    char *prefix = text_format("%s/", cwd);
    size_t plen = strlen(prefix);
    char *result = static_cast<char *>(malloc(strlen(text) + 1));
    size_t n = 0;
    for (const char *at = text; *at;) {
        if (!strncmp(at, prefix, plen)) {
            at += plen;
            continue;
        }
        result[n++] = *at++;
    }
    result[n] = 0;
    free(prefix);
    return result;
}

/* vcc's own source locations in a refusal moved with every edit: `PATH/frontend/cplusplus/X:12`, the same
   relative to src/ (a file-by-file build) and `refused by vcc's X:12 ` are compared as N */
char *refusal_normal(const char *text)
{
    const char *marker = "/frontend/cplusplus/";
    const char *relative_marker = "frontend/cplusplus/";
    const char *refused = "refused by vcc's ";
    size_t n = strlen(text);
    char *out = static_cast<char *>(malloc(n + 16));
    size_t at = 0;
    for (size_t i = 0; i < n;) {
        bool at_marker = !strncmp(text + i, marker, strlen(marker));
        bool at_relative =
            !at_marker &&
            !strncmp(text + i, relative_marker, strlen(relative_marker)) &&
            (i == 0 || text[i - 1] == ' ' || text[i - 1] == '\n' ||
             text[i - 1] == '\t');
        if (at_marker || at_relative) {
            /* drop the token's start already copied */
            while (at > 0 && out[at - 1] != ' ' && out[at - 1] != '\n' &&
                   out[at - 1] != '\t')
                at--;
            size_t k = i;
            if (at_marker)
                k = i + 1;
            size_t start = k;
            while (k < n && text[k] != ' ' && text[k] != ':' && text[k] != '\n')
                k++;
            memcpy(out + at, text + start, k - start);
            at += k - start;
            i = k;
            size_t d = i + 1;
            if (text[i] == ':' && d < n && text[d] >= '0' && text[d] <= '9') {
                while (d < n && text[d] >= '0' && text[d] <= '9')
                    d++;
                memcpy(out + at, ":N", 2);
                at += 2;
                i = d;
            }
            continue;
        }
        if (!strncmp(text + i, refused, strlen(refused))) {
            size_t k = i + strlen(refused);
            memcpy(out + at, text + i, k - i);
            at += k - i;
            size_t start = k;
            while (k < n && text[k] != ' ' && text[k] != ':' && text[k] != '\n')
                k++;
            memcpy(out + at, text + start, k - start);
            at += k - start;
            size_t d = k + 1;
            if (k < n && text[k] == ':' && d < n && text[d] >= '0' &&
                text[d] <= '9') {
                while (d < n && text[d] >= '0' && text[d] <= '9')
                    d++;
                memcpy(out + at, ":N", 2);
                at += 2;
                k = d;
            }
            i = k;
            continue;
        }
        out[at++] = text[i++];
    }
    out[at] = 0;
    return out;
}

namespace
{

int line_length(const char *text)
{
    return static_cast<int>(strcspn(text, "\n"));
}

/* where got goes another way than want: both there, for a log from a machine
   that is not at hand */
char *first_difference(const char *path, const char *want, const char *got)
{
    uint32_t line = 1;
    for (;;) {
        const int wanted = line_length(want), found = line_length(got);
        const bool same = wanted == found &&
                          !memcmp(want, got, static_cast<size_t>(wanted)) &&
                          want[wanted] == got[found];
        if (!same || !want[wanted])
            break;
        want += wanted + 1;
        got += found + 1;
        line++;
    }
    return text_format("the text differs from %s, first at line %u:\n"
                       "  want: %.*s\n  got:  %.*s",
                       path, line, line_length(want), want, line_length(got),
                       got);
}

} // namespace

} // namespace

bool snapshot_compare(const Options &o, const char *path, const char *got,
                      char **detail)
{
    size_t length = 0;
    char *want = file_text(path, &length);
    bool same = want && !strcmp(want, got);
    if (same || o.bless)
        free(want);
    if (same)
        return true;
    if (o.bless) {
        FILE *f = fopen(path, "wb");
        if (f) {
            fputs(got, f);
            fclose(f);
        }
        return true;
    }
    if (!want)
        *detail = text_format("no %s (vtest suite --bless makes it)", path);
    else
        *detail = first_difference(path, want, got);
    free(want);
    return false;
}

namespace
{

/* a line of a diagnostic: FILE:LINE:COL: error|warning|note|...: text */
bool is_head(const char *line, const char *end)
{
    const char *p = line;
    int colons = 0;
    while (p < end && colons < 3) {
        if (*p == ':')
            colons++;
        p++;
    }
    if (colons < 3)
        return false;
    return p < end && *p == ' ' &&
           (!strncmp(p + 1, "error: ", 7) || !strncmp(p + 1, "warning: ", 9) ||
            !strncmp(p + 1, "note: ", 6) ||
            !strncmp(p + 1, "fatal error: ", 13) ||
            !strncmp(p + 1, "remark: ", 8));
}

/* the first diagnostic line of TEXT that does not end in an id, or null */
const char *line_without_id(const char *text, char **copy)
{
    for (const char *line = text; *line;) {
        const char *end = strchr(line, '\n');
        if (!end)
            end = line + strlen(line);
        if (is_head(line, end)) {
            const char *close = end;
            bool has = end > line && end[-1] == ']';
            const char *open = nullptr;
            if (has) {
                for (open = close - 1; open > line && *open != '['; open--) {
                }
                has = *open == '[' && (end - open) > 3;
            }
            bool unknown = has && !strncmp(open, "[vcc_unknown]", 13);
            if (!has || unknown) {
                *copy = text_format("%.*s", static_cast<int>(end - line), line);
                return *copy;
            }
        }
        if (!*end)
            break;
        line = end + 1;
    }
    return nullptr;
}

bool has_error(const char *text)
{
    for (const char *line = text; *line;) {
        const char *end = strchr(line, '\n');
        if (!end)
            end = line + strlen(line);
        if (is_head(line, end)) {
            const char *p = strstr(line, ": error: ");
            const char *q = strstr(line, ": fatal error: ");
            if ((p && p < end) || (q && q < end))
                return true;
        }
        if (!*end)
            break;
        line = end + 1;
    }
    return false;
}

/* --fix on a copy, again while it changes something; the file is the snapshot, and it settles */
bool fix_check(const Options &o, const Case &c, const Probe &p, char **detail)
{
    char *dir = text_format("%s/%s.fix", run_state.directory, c.id);
    if (!port::tree_remove(dir) || !port::tree_make(dir)) {
        *detail = text_dup("cannot make the --fix directory");
        return false;
    }
    port::DirList entries(c.cwd);
    while (const char *name = entries.next()) {
        size_t length = strlen(name);
        if (length > 2 && !strcmp(name + length - 2, ".h"))
            port::file_copy(text_format("%s/%s", c.cwd, name),
                            text_format("%s/%s", dir, name));
    }
    const char *slash = strrchr(c.path, '/');
    port::file_copy(c.path, text_format("%s/%s", dir, slash + 1));
    char *copy = text_format("%s/%s", dir, slash + 1);
    bool settled = false;
    for (int pass = 0; pass < 4; pass++) {
        Captured r = compile_run(c, p, "fix", dir, "--fix");
        settled = !strstr(r.err, "note: applied");
        if (settled)
            break;
    }
    if (!settled) {
        *detail = text_dup("--fix still changes the file after 4 passes");
        return false;
    }
    size_t n = 0;
    char *got = file_text(copy, &n);
    bool ok = got && snapshot_compare(o, p.expect_path, got, detail);
    free(got);
    free(copy);
    free(dir);
    return ok;
}

/* a copy of the probe's directory for the job to run in (it may write there); LINKS makes hard links */
char *work_directory_make(const Case &c, const Probe &p, int index)
{
    char *dir = text_format("%s/%s.work%d", run_state.directory, c.id, index);
    if (!port::tree_remove(dir) || !port::tree_copy(p.copy_directory, dir))
        return nullptr;
    char *links = text_format("%s/LINKS", dir);
    size_t n = 0;
    char *text = file_text(links, &n);
    for (char *line = text; text && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        char *rest = line;
        char *fresh = strsep(&rest, " \t");
        char *existing = rest;
        if (fresh && *fresh && existing && *existing) {
            char *from = text_format("%s/%s", dir, existing);
            char *to = text_format("%s/%s", dir, fresh);
            if (link(from, to)) {
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
    return dir;
}

/* whether needle is within [line, end) */
static bool line_has(const char *line, const char *end, const char *needle)
{
    size_t n = strlen(needle);

    for (const char *q = line; q + n <= end; q++)
        if (!strncmp(q, needle, n))
            return true;
    return false;
}

/* stdout as a token a line, then the diagnostics' lines */
char *tokens_and_diagnostics(const char *out, const char *err)
{
    char *copy = text_dup(out);
    char *text = text_dup("");
    char *rest = copy;
    for (char *w = nullptr; (w = strsep(&rest, " \t\n\r"));)
        if (*w)
            text = text_format("%s%s\n", text, w);
    text = text_format("%s--diagnostics\n", text);
    for (const char *line = err; *line;) {
        const char *end = strchr(line, '\n');
        if (!end)
            end = line + strlen(line);
        if (is_head(line, end) && !line_has(line, end, ": note: ") &&
            !line_has(line, end, ": remark: "))
            text = text_format("%s%.*s\n", text, static_cast<int>(end - line),
                               line);
        if (!*end)
            break;
        line = end + 1;
    }
    return text;
}

/* where the job wrote Probe::output_file: "@OBJECT@" is a file of the run's directory, else relative to cwd */
char *output_path(const Case &c, const Probe &p, const char *cwd)
{
    if (!strcmp(p.output_file, "@OBJECT@"))
        return text_format("%s/%s.obj", run_state.directory, c.id);
    return text_format("%s/%s", cwd, p.output_file);
}

/* the places of the errors and notes of a failed assembly: FILE:LINE (a column may follow the line) */
char *error_locations(const char *err)
{
    char *text = text_dup("");
    for (const char *line = err; *line;) {
        const char *end = strchr(line, '\n');
        if (!end)
            end = line + strlen(line);
        if (!strncmp(line, "vcc: error: ", 12))
            line += 12; /* (the driver's own prefix) */
        const char *colon = static_cast<const char *>(
            memchr(line, ':', static_cast<size_t>(end - line)));
        if (colon && colon > line && colon[1] >= '0' && colon[1] <= '9') {
            const char *after = colon + 1;
            while (*after >= '0' && *after <= '9')
                after++;
            const char *number_end = after;
            if (*after == ':' && after[1] >= '0' && after[1] <= '9') {
                after++;
                while (*after >= '0' && *after <= '9')
                    after++;
            }
            if (!strncmp(after, ": error", 7) || !strncmp(after, ": note", 6))
                text = text_format("%s%.*s\n", text,
                                   static_cast<int>(number_end - line), line);
        }
        if (!*end)
            break;
        line = end + 1;
    }
    return text;
}

char *object_digest_text(const char *path)
{
    size_t length = 0;
    char *bytes = file_text(path, &length);
    if (!bytes)
        return text_dup("(no object)\n");
    std::array<uint8_t, 32> digest = {};
    common::digest_sha256(bytes, length, digest.data());
    char *text = text_dup("sha256 ");
    for (uint8_t b : digest)
        text = text_format("%s%02x", text, b);
    return text_format("%s %zu\n", text, length);
}

void judge_case_body(size_t k)
{
    const Options &o = *run_state.options;
    Case &c = (*run_state.cases)[static_cast<int>(k)];
    Result &r = (*run_state.results)[static_cast<int>(k)];
    double started = port::clock_seconds();
    char *combined = text_dup("");
    const char *combined_path = nullptr;
    for (int i = 0; i < std::ssize(c.probes) && r.ok; i++) {
        Probe &p = c.probes[i];
        char *detail = nullptr;
        if (p.checks & check_fix_converges) {
            r.ok = fix_check(o, c, p, &detail);
            r.detail = detail;
            continue;
        }
        const char *cwd = c.cwd;
        if (p.copy_directory) {
            cwd = work_directory_make(c, p, i);
            if (!cwd) {
                r.ok = false;
                r.detail = text_dup("cannot copy the case's directory");
                break;
            }
        }
        Captured got = compile_run(c, p, text_format("p%d", i), cwd, nullptr);
        if (p.skip_if_fails && got.status) {
            r.skipped = true;
            break;
        }
        char *text = relative_paths(got.err, cwd);
        if (p.format == ProbeFormat::Report) {
            char *exit_line = text_dup("");
            if (got.status)
                exit_line = text_format("exit %d\n", got.status);
            const char *stderr_head = "";
            if (*got.err)
                stderr_head = "stderr:\n";
            text = text_format("%s%s%s%s", relative_paths(got.out, cwd),
                               exit_line, stderr_head, text);
        }
        if (p.format == ProbeFormat::Refusal ||
            p.format == ProbeFormat::RefusalDump) {
            if (p.format == ProbeFormat::RefusalDump)
                text = relative_paths(got.out, cwd);
            else if (got.status != 1) {
                r.ok = false;
                r.detail = text_format("exit status %d, not 1", got.status);
                break;
            }
            /* (what an earlier probe of the case has made) */
            text = relative_paths(text, run_state.directory);
            text = refusal_normal(text);
        }
        if (p.format == ProbeFormat::Stdout) {
            if (got.status || *got.err) {
                r.ok = false;
                r.detail = text_format("exit %d: %s", got.status, got.err);
                break;
            }
            text = got.out;
        }
        if (p.format == ProbeFormat::TokensAndDiagnostics)
            text = tokens_and_diagnostics(got.out, text);
        if (p.format == ProbeFormat::Assembled) {
            if (got.status) {
                text = error_locations(text);
                text = text_format("failed\n%s", text);
            } else {
                text = object_digest_text(output_path(c, p, cwd));
            }
        }
        if (p.format == ProbeFormat::Tokens) {
            char *joined = replace_all(got.out, "\\\n", " ");
            text = text_dup("");
            char *rest = joined;
            for (char *w = nullptr; (w = strsep(&rest, " \t\n\r"));)
                if (*w)
                    text = text_format("%s%s\n", text, w);
        }
        if (p.format == ProbeFormat::DiagnosticLines) {
            text = text_dup("");
            for (const char *line = got.err; *line;) {
                const char *end = strchr(line, '\n');
                if (!end)
                    end = line + strlen(line);
                if (is_head(line, end))
                    text = text_format("%s%.*s\n", text,
                                       static_cast<int>(end - line), line);
                if (!*end)
                    break;
                line = end + 1;
            }
        }
        if (p.format == ProbeFormat::ElfData) {
            if (got.status)
                text = text_format("failed\n%s", text);
            else
                text =
                    elf_data_text(output_path(c, p, cwd), p.mask_x87_padding);
        }
        if (p.format == ProbeFormat::ElfSummary ||
            p.format == ProbeFormat::ObjectSections) {
            if (got.status) {
                text = text_format("failed\n%s", text);
            } else {
                text =
                    elf_summary_text(output_path(c, p, cwd),
                                     p.format == ProbeFormat::ObjectSections);
            }
        }
        if (p.section) {
            combined = text_format("%s## %s\n%s", combined, p.section, text);
            combined_path = p.expect_path;
            r.detail = nullptr;
            continue;
        }
        if (p.format == ProbeFormat::Rendered && p.render) {
            char *base = text_format("%s/%s", run_state.directory, c.id);
            text = p.render(base, p.render_argument);
        }
        if (p.format == ProbeFormat::OutputFile) {
            char *file = output_path(c, p, cwd);
            size_t length = 0;
            text = file_text(file, &length);
            if (!text)
                text = text_dup("(none)\n");
        }
        if (p.expect_path)
            r.ok = snapshot_compare(o, p.expect_path, text, &detail);
        if (r.ok && (p.checks & check_refused) &&
            (!got.status || !strstr(got.err, p.error_contains))) {
            r.ok = false;
            detail = text_format("not refused with '%s': exit %d, stderr %s",
                                 p.error_contains, got.status, got.err);
        }
        if (r.ok && (p.checks & check_links_or_errors) && got.status &&
            !strstr(got.err, "error:")) {
            r.ok = false;
            detail = text_format("exit %d without an error line, stderr %s",
                                 got.status, got.err);
        }
        if (r.ok && (p.checks & check_same_as_alternative)) {
            Probe other = p;
            other.compile = p.alternative;
            Captured alt = compile_run(c, other, "alt", cwd, nullptr);
            char *first_object =
                text_format("%s/%s.obj", run_state.directory, c.id);
            char *second_object =
                text_format("%s/%s.alt.obj", run_state.directory, c.id);
            size_t first_length = 0;
            size_t second_length = 0;
            char *first_bytes = file_text(first_object, &first_length);
            char *second_bytes = file_text(second_object, &second_length);
            bool same_object = first_length == second_length;
            if (same_object && first_bytes)
                same_object = !memcmp(first_bytes, second_bytes, first_length);
            if (!same_object && p.compare_as_elf && first_bytes && second_bytes)
                same_object = !strcmp(elf_canonical_text(first_object),
                                      elf_canonical_text(second_object));
            if (alt.status != got.status) {
                r.ok = false;
                detail = text_format("exit status %d, the alternative %d",
                                     got.status, alt.status);
            } else if (strcmp(relative_paths(alt.err, cwd),
                              relative_paths(got.err, cwd))) {
                r.ok = false;
                detail = text_format(
                    "diagnostics differ from the alternative's: %s", alt.err);
            } else if (!same_object) {
                r.ok = false;
                detail = text_dup("the object differs from the alternative's");
            }
            if (r.ok) {
                unlink(first_object);
                unlink(second_object);
            }
        }
        if (r.ok && (p.checks & check_no_output) && *got.out) {
            r.ok = false;
            detail = text_format("standard output not empty: %s", got.out);
        }
        if (r.ok && (p.checks & check_silent) &&
            (got.status || *got.out || *got.err)) {
            r.ok = false;
            detail = text_format("not silent: exit %d, stdout %s, stderr %s",
                                 got.status, got.out, got.err);
        }
        if (r.ok && (p.checks & check_exit_matches_errors) &&
            (got.status != 0) != has_error(got.err)) {
            r.ok = false;
            if (has_error(got.err))
                detail = text_format("exit status %d with an error reported",
                                     got.status);
            else
                detail = text_format("exit status %d without an error reported",
                                     got.status);
        }
        if (r.ok && (p.checks & check_every_diagnostic_has_id)) {
            Captured ids =
                compile_run(c, p, "id", c.cwd, "-fdiagnostics-show-id");
            char *line = nullptr;
            if (line_without_id(ids.err, &line)) {
                r.ok = false;
                detail = text_format("diagnostic without an id: %s", line);
            }
        }
        if (r.ok && p.verify) {
            char *base = text_format("%s/%s", run_state.directory, c.id);
            if (!p.verify(base, p.render_argument, &detail))
                r.ok = false;
        }
        r.detail = detail;
    }
    if (combined_path && r.ok) {
        char *detail = nullptr;
        r.ok = snapshot_compare(o, combined_path, combined, &detail);
        r.detail = detail;
    }
    r.milliseconds = (port::clock_seconds() - started) * 1000;
}

void judge_case(void *, size_t k)
{
    judge_case_body(k);
    (*run_state.results)[static_cast<int>(k)].judged = true;
}

void junit_write(const Options &o, const char *suite,
                 common::vector<Case> &cases, common::vector<Result> &results,
                 double seconds)
{
    FILE *f = fopen(o.junit, "w");
    if (!f)
        return;
    int failures = 0;
    for (int i = 0; i < std::ssize(results); i++)
        failures += !results[i].ok;
    fprintf(f, R"(<?xml version="1.0"?>
<testsuite name="%s" tests="%d" failures="%d" time="%.3f">
)",
            suite, static_cast<int>(cases.size()), failures, seconds);
    for (int i = 0; i < std::ssize(cases); i++) {
        fprintf(f, R"(<testcase name="%s" time="%.3f")", cases[i].name,
                results[i].milliseconds / 1000);
        if (results[i].ok) {
            fprintf(f, "/>\n");
            continue;
        }
        fprintf(f, R"(><failure message=")");
        for (const char *p = results[i].detail; p && *p; p++) {
            if (*p == '<' || *p == '>' || *p == '&' || *p == '"')
                fprintf(f, "&#%d;", *p);
            else if (static_cast<unsigned char>(*p) >= 32)
                fputc(*p, f);
        }
        fprintf(f, R"("/></testcase>
)");
    }
    fprintf(f, "</testsuite>\n");
    fclose(f);
}

} // namespace

int snapshot_run(const Suite &suite, const Options &o,
                 common::vector<Case> &cases, int dropped, double started)
{
    /* suite_main made the directory (empty) before collecting: a suite's generated inputs are in it */
    const char *directory = o.out_directory;
    common::vector<Result> results;
    for (int i = 0; i < std::ssize(cases); i++)
        results.emplace_back();
    run_state = {.options = &o,
                 .cases = &cases,
                 .results = &results,
                 .directory = realpath(directory, nullptr)};
    RunRecord record;
    if (o.record) {
        if (!run_record_open(&record, o.record, suite.name, o.level, o.seed)) {
            fprintf(stderr, "%s: cannot write %s/run.jsonl\n", suite.name,
                    o.record);
            return 2;
        }
        for (int i = 0; i < std::ssize(cases); i++)
            run_record_case(&record, cases[i].name);
        fflush(record.file);
    }
    port::task_budget_set(o.jobs);
    double ran0 = port::clock_seconds();
    port::task_parallel_for(cases.size(), o.jobs, judge_case, nullptr, 0);
    double ran = port::clock_seconds();
    int pass = 0, fail = 0, xfail = 0, xpass = 0, not_run = 0;
    for (int i = 0; i < std::ssize(cases); i++) {
        Case &c = cases[i];
        if (results[i].skipped) {
            dropped++;
            run_record_result(&record, c.name, "SKIP", nullptr, 0,
                              "a probe the host cannot run");
            continue;
        }
        if (!results[i].judged) {
            not_run++;
            run_record_result(&record, c.name, "NOT-RUN", nullptr, 0,
                              "no verdict");
            continue;
        }
        bool ok = results[i].ok;
        if (c.xfail && !ok)
            xfail++;
        else if (c.xfail) {
            xpass++;
            results[i].ok = false;
            results[i].detail =
                text_format("passes now: remove the xfail (%s)", c.xfail);
            printf("XPASS %s %s\n", c.name, results[i].detail);
        } else if (ok)
            pass++;
        else {
            fail++;
            if (!o.quiet)
                printf("FAIL %s: %s\n", c.name, results[i].detail);
        }
        const char *label = "PASS";
        if (c.xfail && !ok)
            label = "XFAIL";
        else if (c.xfail)
            label = "XPASS";
        else if (!ok)
            label = "FAIL";
        run_record_result(&record, c.name, label, nullptr,
                          results[i].milliseconds, results[i].detail);
        if (c.xfail && !ok)
            results[i].ok = true;
    }
    double done = port::clock_seconds();
    if (o.junit)
        junit_write(o, suite.name, cases, results, done - started);
    progress_finish();
    printf(
        "%s: %d passed, %d failed, %d not run, %d xfail, %d xpass, %d dropped  "
        "(%.2f s: collect %.2f, run %.2f)\n",
        suite.name, pass, fail, not_run, xfail, xpass, dropped, done - started,
        ran0 - started, ran - ran0);
    if (!run_record_end(&record, true))
        return 2;
    if (fail || xpass || not_run)
        return 1;
    return 0;
}

} // namespace vtest_suite
