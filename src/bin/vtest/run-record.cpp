#ifndef _WIN32
#include <sys/ioctl.h>
#endif
#include "run-record.h"
#include "named-run.h"
#include "check.h"
#include <ctype.h>
#include <string.h>
#include "common/digest.h"
#include "port/tree.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <sys/stat.h>
#include <unistd.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

constexpr int record_version = 1;

const char *requested_program = "auto"; /* from --program on the command line */
const char *requested_compiler = "auto"; /* from --compiler */
int saved_argc = 0;
char **saved_argv = nullptr;

void json_string(FILE *f, const char *s, size_t limit)
{
    fputc('"', f);
    for (size_t i = 0; s && s[i] && i < limit; i++) {
        auto c = static_cast<unsigned char>(s[i]);
        if (c == '"' || c == '\\')
            fprintf(f, "\\%c", c);
        else if (c < 32)
            fprintf(f, "\\u%04x", c);
        else
            fputc(c, f);
    }
    fputc('"', f);
}

void begin(RunRecord *r, const char *kind)
{
    fprintf(r->file, R"j({"seq":%d,"kind":"%s")j", r->sequence++, kind);
}

/* the text after `"KEY":"` up to the closing quote, copied with its escapes as they are; null when absent */
char *field_string(const char *line, const char *key)
{
    char *needle = text_format(R"j("%s":")j", key);
    const char *p = strstr(line, needle);
    free(needle);
    if (!p)
        return nullptr;
    p = strchr(p, ':') + 2;
    const char *q = p;
    while (*q && *q != '"') {
        if (*q == '\\' && q[1])
            q++;
        q++;
    }
    return text_format("%.*s", static_cast<int>(q - p), p);
}

char *unescape(const char *s)
{
    if (!s)
        return nullptr;
    char *out = static_cast<char *>(malloc(strlen(s) + 1));
    size_t n = 0;
    for (const char *p = s; *p; p++) {
        if (*p != '\\' || !p[1]) {
            out[n++] = *p;
            continue;
        }
        p++;
        if (*p == 'u' && isxdigit(static_cast<unsigned char>(p[1])) &&
            isxdigit(static_cast<unsigned char>(p[2])) &&
            isxdigit(static_cast<unsigned char>(p[3])) &&
            isxdigit(static_cast<unsigned char>(p[4]))) {
            std::array<char, 5> hex = {p[1], p[2], p[3], p[4], 0};
            out[n++] = static_cast<char>(strtol(hex.data(), nullptr, 16));
            p += 4;
        } else
            out[n++] = *p;
    }
    out[n] = 0;
    return out;
}

bool field_int(const char *line, const char *key, int *value)
{
    char *needle = text_format(R"j("%s":)j", key);
    const char *p = strstr(line, needle);
    free(needle);
    if (!p)
        return false;
    p = strchr(p, ':') + 1;
    if (!isdigit(static_cast<unsigned char>(*p)))
        return false;
    char *end = nullptr;
    errno = 0;
    long long wide = strtoll(p, &end, 10);
    if (errno || (*end != ',' && *end != '}' && *end != 0) || wide > INT_MAX)
        return false;
    *value = static_cast<int>(wide);
    return true;
}

bool known_outcome(const char *outcome)
{
    bool known = false;
    for (const char *name :
         {"PASS", "FAIL", "ERROR", "CRASH", "TIMEOUT", "XFAIL", "XPASS",
          "NOT-RUN", "SKIP", "UNSUPPORTED"})
        if (!strcmp(outcome, name))
            known = true;
    return known;
}

/* a non-negative integer of the width the writer used (nanoseconds do not fit an int); false when it is not one */
bool field_long(const char *line, const char *key, long long *value)
{
    char *needle = text_format(R"j("%s":)j", key);
    const char *p = strstr(line, needle);
    free(needle);
    if (!p)
        return false;
    p = strchr(p, ':') + 1;
    if (!isdigit(static_cast<unsigned char>(*p)))
        return false;
    char *end = nullptr;
    errno = 0;
    long long wide = strtoll(p, &end, 10);
    if (errno || (*end != ',' && *end != '}' && *end != 0))
        return false;
    *value = wide;
    return true;
}

} // namespace

namespace
{

/* the digest of a file's bytes as 16 hex digits (xxh3), "unknown" when it cannot be read */
char *file_digest(const char *path)
{
    size_t n = 0;
    char *bytes = file_text(path, &n);
    if (!bytes)
        return text_dup("unknown");
    char *out = text_format("%016llx", static_cast<unsigned long long>(
                                           common::digest_xxh3(bytes, n)));
    free(bytes);
    return out;
}

/* the first line of /proc/cpuinfo that starts with KEY, its value after the colon ("" when absent) */
char *cpuinfo_value(const char *text, const char *key)
{
    size_t length = strlen(key);
    for (const char *p = text; p && *p;) {
        if (!strncmp(p, key, length) &&
            (p[length] == '\t' || p[length] == ' ' || p[length] == ':')) {
            const char *colon = strchr(p, ':');
            const char *end = strchr(p, '\n');
            if (colon && end && colon < end) {
                colon++;
                while (*colon == ' ')
                    colon++;
                return text_format("%.*s", static_cast<int>(end - colon),
                                   colon);
            }
        }
        p = strchr(p, '\n');
        if (p)
            p++;
    }
    return text_dup("");
}

} // namespace

char *host_cpu_model()
{
    size_t length = 0;
    char *cpuinfo = file_text("/proc/cpuinfo", &length);
    if (!cpuinfo)
        return text_dup("");
    return cpuinfo_value(cpuinfo, "model name");
}

namespace
{

/* the machine the run was made on, one record: what a failure that shows in CI only is compared against (CPU model
   and flags, whether it is emulated, the kernel, this process's own x87 and SSE control state at the start) */
void host_record(RunRecord *r)
{
    size_t length = 0;
    char *cpuinfo = file_text("/proc/cpuinfo", &length);
    if (!cpuinfo)
        cpuinfo = text_dup("");
    char *version = file_text("/proc/version", &length);
    if (!version)
        version = text_dup("");
    char *newline = strchr(version, '\n');
    if (newline)
        *newline = 0;
    begin(r, "host");
    fprintf(r->file, R"j(,"cpu_model":)j");
    json_string(r->file, cpuinfo_value(cpuinfo, "model name"), 256);
    fprintf(r->file, R"j(,"cpu_flags":)j");
    json_string(r->file, cpuinfo_value(cpuinfo, "flags"), 4096);
    fprintf(r->file, R"j(,"cpu_microcode":)j");
    json_string(r->file, cpuinfo_value(cpuinfo, "microcode"), 64);
    fprintf(r->file, R"j(,"kernel":)j");
    json_string(r->file, version, 512);
    char *flags = cpuinfo_value(cpuinfo, "flags");
    if (strstr(flags, " hypervisor"))
        fprintf(r->file, R"j(,"virtualized":true)j");
    else
        fprintf(r->file, R"j(,"virtualized":false)j");
#if defined(__x86_64__)
    std::array<uint32_t, 7> env = {};
    uint32_t mxcsr = 0;
    __asm__ volatile("fnstenv %0" : "=m"(env));
    __asm__ volatile("fldenv %0" : : "m"(env));
    __asm__ volatile("stmxcsr %0" : "=m"(mxcsr));
    fprintf(r->file, R"j(,"x87":"cw=0x%x sw=0x%x tag=0x%x mxcsr=0x%x")j",
            env[0] & 0xffff, env[1] & 0xffff, env[2] & 0xffff, mxcsr);
#endif
    fprintf(r->file, "}\n");
    free(cpuinfo);
    free(version);
}

} // namespace

void run_record_command(int argc, char **argv)
{
    saved_argc = argc;
    saved_argv = argv;
    for (int i = 0; i < argc; i++) {
        if (!strncmp(argv[i], "--program=", 10))
            requested_program = argv[i] + 10;
        else if (!strcmp(argv[i], "--program") && i + 1 < argc)
            requested_program = argv[i + 1];
        else if (!strncmp(argv[i], "--compiler=", 11))
            requested_compiler = argv[i] + 11;
        else if (!strcmp(argv[i], "--compiler") && i + 1 < argc)
            requested_compiler = argv[i + 1];
    }
}

bool run_record_open(RunRecord *r, const char *directory, const char *suite,
                     const char *level, uint64_t seed)
{
    port::tree_make(directory);
    r->directory = directory;
    r->sequence = 0;
    char *path = text_format("%s/run.jsonl", directory);
    r->file = fopen(path, "wb");
    free(path);
    if (!r->file)
        return false;
    begin(r, "run");
    fprintf(r->file, R"j(,"version":%d,"suite":)j", record_version);
    json_string(r->file, suite, 256);
    fprintf(r->file, R"j(,"level":)j");
    json_string(r->file, level, 16);
    fprintf(r->file, R"j(,"seed":%llu,"argv":[)j",
            static_cast<unsigned long long>(seed));
    for (int i = 0; i < saved_argc; i++) {
        if (i)
            fputc(',', r->file);
        json_string(r->file, saved_argv[i], 4096);
    }
    fprintf(r->file, R"j(],"env":[)j");
    bool first_variable = true;
    for (const char *name : managed_environment) {
        const char *value = getenv(name);
        if (!first_variable)
            fputc(',', r->file);
        first_variable = false;
        if (value)
            json_string(r->file, text_format("%s=%s", name, value), 4096);
        else
            json_string(r->file, text_format("!%s", name), 4096);
    }
    fprintf(r->file, "]");
    char *cwd = realpath(".", nullptr);
    fprintf(r->file, R"j(,"program":")j");
    fputs(requested_program, r->file);
    fprintf(r->file, R"j(","compiler":")j");
    fputs(requested_compiler, r->file);
    fprintf(r->file, R"j(",)j");
    fprintf(r->file, R"j("cwd":)j");
    json_string(r->file, cwd, 4096);
    char *tool = realpath("/proc/self/exe", nullptr);
    char *digest = file_digest(tool);
    fprintf(r->file,
            R"j(,"tool_xxh3":"%s"})j"
            "\n",
            digest);
    free(cwd);
    free(tool);
    free(digest);
    host_record(r);
    return true;
}

void run_record_incident(RunRecord *r, const char *cause, const char *evidence)
{
    if (!r->file)
        return;
    r->pending_incident = ++r->incidents;
    begin(r, "incident");
    fprintf(r->file, R"j(,"n":%d,"cause":)j", r->pending_incident);
    json_string(r->file, cause, 200);
    if (evidence)
        fprintf(r->file, ",%s", evidence);
    fprintf(r->file, "}\n");
}

void run_record_start(RunRecord *r, const char *id, int worker)
{
    if (!r->file)
        return;
    begin(r, "start");
    fprintf(r->file, R"j(,"id":)j");
    json_string(r->file, id, 1024);
    fprintf(r->file,
            R"j(,"worker":%d})j"
            "\n",
            worker);
}

void run_record_case(RunRecord *r, const char *id)
{
    if (!r->file)
        return;
    begin(r, "case");
    fprintf(r->file, R"j(,"id":)j");
    json_string(r->file, id, 1024);
    fprintf(r->file, "}\n");
}

bool run_record_restricted(const char *path)
{
    return path &&
           (strstr(path, "/work/spec/") || !strncmp(path, "work/spec/", 10));
}

void run_record_attach(RunRecord *r, const char *id, const char *name,
                       const void *bytes, size_t length,
                       const char *source_path)
{
    if (!r->file)
        return;
    bool restricted = run_record_restricted(source_path);
    char *safe = text_dup(name);
    for (char *p = safe; *p; p++)
        if (!isalnum(static_cast<unsigned char>(*p)) && *p != '.' && *p != '-')
            *p = '_';
    char *relative = text_format("files/%d-%s", r->sequence, safe);
    char *directory = text_format("%s/files", r->directory);
    port::tree_make(directory);
    char *path = text_format("%s/%s", r->directory, relative);
    FILE *f = nullptr;
    if (!restricted)
        f = fopen(path, "wb");
    if (f) {
        bool wrote = fwrite(bytes, 1, length, f) == length;
        if (fclose(f) != 0 || !wrote) {
            remove(
                path); /* a short write leaves nothing that claims the full digest */
            f = nullptr;
        }
    }
    std::array<uint8_t, 32> digest = {};
    common::digest_sha256(bytes, length, digest.data());
    std::array<char, 65> hex = {};
    for (int i = 0; i < 32; i++)
        snprintf(hex.data() + 2 * i, 3, "%02x", digest[static_cast<size_t>(i)]);
    begin(r, "attach");
    fprintf(r->file, R"j(,"id":)j");
    json_string(r->file, id, 1024);
    fprintf(r->file, R"j(,"name":)j");
    json_string(r->file, name, 64);
    fprintf(r->file, R"j(,"path":)j");
    json_string(r->file, relative, 512);
    const char *omitted = "";
    if (!f && restricted)
        omitted = R"j(,"omitted":"restricted input: bytes withheld")j";
    else if (!f)
        omitted = R"j(,"omitted":"cannot write the file")j";
    fprintf(r->file,
            R"j(,"bytes":%zu,"sha256":"%s"%s})j"
            "\n",
            length, hex.data(), omitted);
    free(safe);
    free(relative);
    free(directory);
    free(path);
}

namespace
{

ProgressMode progress_mode = ProgressMode::Quiet;
FILE *progress_file = nullptr;
int progress_column = 0;
std::atomic<bool> progress_suspended{false};

char progress_symbol(const char *outcome)
{
    struct Row {
        const char *outcome;
        char symbol;
    };
    static constexpr std::array<Row, 10> rows = {
        {{.outcome = "PASS", .symbol = '.'},
         {.outcome = "SKIP", .symbol = 's'},
         {.outcome = "UNSUPPORTED", .symbol = 'u'},
         {.outcome = "XFAIL", .symbol = 'x'},
         {.outcome = "XPASS", .symbol = 'X'},
         {.outcome = "FAIL", .symbol = 'F'},
         {.outcome = "ERROR", .symbol = 'E'},
         {.outcome = "CRASH", .symbol = 'C'},
         {.outcome = "TIMEOUT", .symbol = 'T'},
         {.outcome = "NOT-RUN", .symbol = '-'}}};
    for (const Row &row : rows)
        if (!strcmp(row.outcome, outcome))
            return row.symbol;
    return '?';
}

/* progress goes to stderr, flushed with each character, so that it shows live (stdout keeps the summary and the failure
   blocks, and is flushed first so that the two stay in order on a terminal) */
void progress_report(const char *id, const char *outcome, double milliseconds,
                     const char *detail)
{
    if (progress_mode == ProgressMode::Quiet || progress_suspended.load())
        return;
    if (progress_file && progress_mode == ProgressMode::Dots) {
        fputc(progress_symbol(outcome), progress_file);
        fflush(progress_file);
        return;
    }
    fflush(stdout);
    if (progress_mode == ProgressMode::Dots) {
        char symbol = progress_symbol(outcome);
        fputc(symbol, stderr);
        progress_column++;
        /* a failure's block follows at once: it starts on a line of its own */
        if (progress_column >= terminal_width() || strchr("FECTX", symbol)) {
            fputc('\n', stderr);
            progress_column = 0;
        }
        fflush(stderr);
        return;
    }
    fprintf(stderr, "%-11s %s", outcome, id);
    if (milliseconds > 0)
        fprintf(stderr, "  %.1f ms", milliseconds);
    if (detail && *detail)
        fprintf(stderr, "  (%s)", detail);
    fputc('\n', stderr);
    fflush(stderr);
}

} // namespace

int terminal_width()
{
    int width = 80;
#ifndef _WIN32
    winsize size = {};
    if ((ioctl(2, TIOCGWINSZ, &size) == 0 ||
         ioctl(1, TIOCGWINSZ, &size) == 0) &&
        size.ws_col >= 20)
        width = size.ws_col;
#endif
    return width;
}

void progress_file_set(const char *path)
{
    progress_file = fopen(path, "w");
}

bool progress_configure(const char *mode, bool verbose)
{
    progress_mode = ProgressMode::Quiet;
    if (mode && !strcmp(mode, "dots"))
        progress_mode = ProgressMode::Dots;
    else if (mode && strcmp(mode, "none"))
        return false; /* live: not built */
    if (verbose)
        progress_mode = ProgressMode::
            Verbose; /* -v: one line per case, over the dots of the default */
    return true;
}

void progress_finish()
{
    if (progress_mode == ProgressMode::Dots && progress_column > 0) {
        fputc('\n', stderr);
        fflush(stderr);
    }
    progress_column = 0;
}

void progress_suspend()
{
    progress_suspended.store(true);
}

void run_record_result(RunRecord *r, const char *id, const char *outcome,
                       const char *stage, double milliseconds,
                       const char *detail)
{
    progress_report(id, outcome, milliseconds, detail);
    if (!r->file)
        return;
    begin(r, "result");
    fprintf(r->file, R"j(,"id":)j");
    json_string(r->file, id, 1024);
    fprintf(r->file, R"j(,"outcome":"%s","elapsed_ns":%lld)j", outcome,
            static_cast<long long>(milliseconds * 1e6));
    if (r->program) {
        fprintf(r->file, R"j(,"program":"%s")j", r->program);
        r->program = nullptr;
    }
    if (r->pending_incident) {
        fprintf(r->file, R"j(,"incident":%d)j", r->pending_incident);
        r->pending_incident = 0;
    }
    if (stage) {
        fprintf(r->file, R"j(,"stage":)j");
        json_string(r->file, stage, 32);
    }
    if (detail && *detail) {
        fprintf(r->file, R"j(,"detail":)j");
        json_string(r->file, detail, 500);
    }
    fprintf(r->file, "}\n");
}

bool run_record_end(RunRecord *r, bool complete)
{
    if (!r->file)
        return true;
    begin(r, "end");
    if (complete)
        fprintf(r->file, R"j(,"complete":true})j"
                         "\n");
    else
        fprintf(r->file, R"j(,"complete":false})j"
                         "\n");
    bool flushed = ferror(r->file) == 0;
    if (fclose(r->file) != 0)
        flushed = false;
    r->file = nullptr;
    if (!flushed)
        fprintf(stderr,
                "vtest: the run archive %s could not be written completely\n",
                r->directory);
    return flushed;
}

/* the strings of the JSON array that follows KEY in the line; a string without its closing quote ends the array */
static void read_strings(const char *line, const char *key,
                         common::vector<char *> *out)
{
    const char *a = strstr(line, key);
    if (!a)
        return;
    a += strlen(key);
    while (*a == '"') {
        const char *q = a + 1;
        while (*q && *q != '"') {
            if (*q == '\\' && q[1])
                q++;
            q++;
        }
        if (*q != '"')
            return;
        char *raw = text_format("%.*s", static_cast<int>(q - a - 1), a + 1);
        out->push_back(unescape(raw));
        a = q + 1;
        if (*a == ',')
            a++;
    }
}

bool run_record_read(const char *directory, RunSummary *s)
{
    char *path = text_format("%s/run.jsonl", directory);
    size_t length = 0;
    char *text = file_text(path, &length);
    free(path);
    if (!text)
        return false;
    int expected = 0, line_number = 0;
    bool ended = false, ended_complete = false;
    common::vector<char *> ids;
    common::vector<bool> judged;
    size_t offset = 0;
    while (offset < length && !s->problem) {
        const char *line = text + offset;
        const char *eol =
            static_cast<const char *>(memchr(line, '\n', length - offset));
        line_number++;
        if (!eol || eol == line || eol[-1] != '}') {
            s->problem = text_format("line %d (offset %zu): truncated record",
                                     line_number, offset);
            break;
        }
        char *copy = text_format("%.*s", static_cast<int>(eol - line), line);
        offset += static_cast<size_t>(eol - line) + 1;
        int seq = -1;
        char *kind = field_string(copy, "kind");
        if (!field_int(copy, "seq", &seq) || !kind || seq != expected) {
            s->problem = text_format(
                "line %d: sequence %d where %d was due (a record is missing "
                "or the line is damaged)",
                line_number, seq, expected);
        } else if (ended) {
            s->problem =
                text_format("line %d: a record after the end", line_number);
        } else if (expected == 0 && strcmp(kind, "run")) {
            s->problem = text_dup("line 1: the first record is not `run`");
        } else if (!strcmp(kind, "run")) {
            s->suite = unescape(field_string(copy, "suite"));
            s->level = unescape(field_string(copy, "level"));
            s->cwd = unescape(field_string(copy, "cwd"));
            s->tool_digest = field_string(copy, "tool_xxh3");
            read_strings(copy, R"j("argv":[)j", &s->command);
            read_strings(copy, R"j("env":[)j", &s->environment);
            int version = 0;
            if (!field_int(copy, "version", &version) ||
                version != record_version)
                s->problem = text_format("line %d: unknown format version %d",
                                         line_number, version);
        } else if (!strcmp(kind, "case")) {
            ids.push_back(field_string(copy, "id"));
            judged.push_back(false);
            s->cases++;
        } else if (!strcmp(kind, "result")) {
            char *id = field_string(copy, "id");
            char *outcome = field_string(copy, "outcome");
            int at = -1;
            for (int i = 0; id && i < std::ssize(ids); i++)
                if (ids[i] && !strcmp(ids[i], id))
                    at = i;
            if (at < 0)
                s->problem = text_format(
                    "line %d: a result for an unknown case", line_number);
            else if (judged[at])
                s->problem = text_format("line %d: a second result for %s",
                                         line_number, id);
            else if (!outcome || !known_outcome(outcome))
                s->problem = text_format(
                    "line %d: a result without a known outcome", line_number);
            else {
                judged[at] = true;
                s->results++;
                s->pass += !strcmp(outcome, "PASS");
                s->xfail += !strcmp(outcome, "XFAIL");
                s->xpass += !strcmp(outcome, "XPASS");
                s->not_run += !strcmp(outcome, "NOT-RUN");
                RunResult &rr = s->results_list.emplace_back();
                rr.id = unescape(id);
                rr.outcome = outcome;
                rr.stage = unescape(field_string(copy, "stage"));
                rr.detail = unescape(field_string(copy, "detail"));
                field_int(copy, "incident", &rr.incident);
                if (rr.incident < 0 || rr.incident > s->incidents)
                    s->problem = text_format("line %d: a result names incident "
                                             "%d, which was not recorded",
                                             line_number, rr.incident);
                long long ns = 0;
                if (field_long(copy, "elapsed_ns", &ns))
                    rr.milliseconds = static_cast<double>(ns) / 1e6;
                if (!strcmp(outcome, "FAIL") || !strcmp(outcome, "ERROR") ||
                    !strcmp(outcome, "CRASH") || !strcmp(outcome, "TIMEOUT") ||
                    !strcmp(outcome, "XPASS")) {
                    char *stage = field_string(copy, "stage");
                    char *detail = field_string(copy, "detail");
                    s->failures.push_back(text_format("%s [%s] %s", id,
                                                      text_or_empty(stage),
                                                      text_or_empty(detail)));
                }
                s->fail +=
                    !strcmp(outcome, "FAIL") || !strcmp(outcome, "ERROR") ||
                    !strcmp(outcome, "CRASH") || !strcmp(outcome, "TIMEOUT");
            }
        } else if (!strcmp(kind, "start")) {
            s->starts++;
        } else if (!strcmp(kind, "incident")) {
            s->incidents++;
        } else if (!strcmp(kind, "attach")) {
            char *attached = unescape(field_string(copy, "path"));
            int bytes = -1;
            field_int(copy, "bytes", &bytes);
            if (!attached || attached[0] == '/' || strstr(attached, "..")) {
                s->problem = text_format("line %d: an attachment path that "
                                         "leaves the archive",
                                         line_number);
            } else if (!strstr(copy, R"j("omitted")j")) {
                char *file = text_format("%s/%s", directory, attached);
                size_t got = 0;
                char *data = file_text(file, &got);
                if (!data || static_cast<int>(got) != bytes)
                    s->problem = text_format(
                        "line %d: attachment %s is missing or its size "
                        "differs",
                        line_number, attached);
                free(data);
                free(file);
            }
            s->attachments++;
        } else if (!strcmp(kind, "end")) {
            ended = true;
            const char *flag = strstr(copy, R"j("complete":)j");
            if (flag)
                flag += 11;
            if (flag && !strncmp(flag, "true", 4) &&
                (flag[4] == '}' || flag[4] == ','))
                ended_complete = true;
            else if (!flag || strncmp(flag, "false", 5) ||
                     (flag[5] != '}' && flag[5] != ','))
                s->problem =
                    text_format("line %d: a malformed end record", line_number);
        }
        expected++;
    }
    if (!s->problem && !ended)
        s->problem = text_format("no end record after line %d", line_number);
    if (!s->problem && s->results != s->cases)
        s->problem =
            text_format("%d cases selected, %d results", s->cases, s->results);
    s->complete = !s->problem && ended_complete;
    free(text);
    return true;
}

namespace
{

void xml_text(FILE *f, const char *s)
{
    for (; s && *s; s++) {
        auto ch = static_cast<unsigned char>(*s);
        if (ch == '<')
            fputs("&lt;", f);
        else if (ch == '>')
            fputs("&gt;", f);
        else if (ch == '&')
            fputs("&amp;", f);
        else if (ch == '"')
            fputs("&quot;", f);
        else if (ch >= 32 || ch == '\n' || ch == '\t')
            fputc(ch, f);
        /* (other control bytes are not XML 1.0 characters: dropped) */
    }
}

} // namespace

/* GitHub's workflow-command encoding: `%`, CR and LF in the data; also `:` and `,` in a property; the first 200 bytes */
static char *workflow_encode(const char *text, bool property)
{
    std::array<char, 1024> out = {};
    size_t n = 0;
    for (size_t i = 0; text[i] && i < 200 && n + 4 < out.size(); i++) {
        char c = text[i];
        if (c == '%' || c == '\r' || c == '\n' ||
            (property && (c == ':' || c == ',')))
            n += static_cast<size_t>(snprintf(out.data() + n, 4, "%%%02X",
                                              static_cast<unsigned>(c)));
        else
            out[n++] = c;
    }
    return text_dup(out.data());
}
static char *workflow_property(const char *text)
{
    return workflow_encode(text, true);
}
static char *workflow_data(const char *text)
{
    return workflow_encode(text, false);
}

int run_record_report(int argc, char **argv)
{
    const char *directory = nullptr, *junit = nullptr, *summary = nullptr;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--junit-xml") && i + 1 < argc)
            junit = argv[++i];
        else if (!strcmp(argv[i], "--summary") && i + 1 < argc)
            summary = argv[++i];
        else
            directory = argv[i];
    }
    if (!directory || (!junit && !summary)) {
        fprintf(
            stderr,
            "usage: vtest --report DIR [--junit-xml FILE] [--summary FILE]\n");
        return 2;
    }
    RunSummary s;
    if (!run_record_read(directory, &s)) {
        fprintf(stderr, "vtest report: cannot read %s/run.jsonl\n", directory);
        return 2;
    }
    if (summary) {
        /* a GitHub job summary and one annotation line per failure, from the same records */
        FILE *m = fopen(summary, "wb");
        if (!m) {
            fprintf(stderr, "vtest report: cannot write %s\n", summary);
            return 2;
        }
        fprintf(m, "### %s%s: %d cases, %d passed, %d failed, %d not run\n\n",
                text_or_empty(s.suite), text_or_empty(s.level), s.cases, s.pass,
                s.fail, s.not_run);
        if (!s.complete)
            fprintf(m, "**The run is incomplete:** %s\n\n",
                    text_or_empty(s.problem));
        int listed = 0;
        for (int i = 0; i < std::ssize(s.results_list) && listed < 1000; i++) {
            const RunResult &r = s.results_list[i];
            if (!strcmp(r.outcome, "PASS") || !strcmp(r.outcome, "XFAIL") ||
                !strcmp(r.outcome, "SKIP") || !strcmp(r.outcome, "UNSUPPORTED"))
                continue;
            listed++; /* (the limit counts the rows emitted, not the passes before them) */
            fprintf(m, "- `%s` %s [%s]\n", r.id, r.outcome,
                    text_or_empty(r.stage));
            printf("::error title=%s %s::%s\n", workflow_property(r.outcome),
                   workflow_property(r.id),
                   workflow_data(text_or_empty(r.detail)));
        }
        fprintf(m,
                "\nArchive: `%s` (`vtest --show %s`, `vtest --rerun %s --case "
                "ID`)\n",
                directory, directory, directory);
        fclose(m);
        if (!junit)
            return 0;
    }
    FILE *f = fopen(junit, "wb");
    if (!f) {
        fprintf(stderr, "vtest report: cannot write %s\n", junit);
        return 2;
    }
    int failures = 0, errors = 0, skipped = 0;
    for (int i = 0; i < std::ssize(s.results_list); i++) {
        const char *o = s.results_list[i].outcome;
        failures += !strcmp(o, "FAIL") || !strcmp(o, "XPASS");
        errors +=
            !strcmp(o, "ERROR") || !strcmp(o, "CRASH") || !strcmp(o, "TIMEOUT");
        skipped += !strcmp(o, "XFAIL") || !strcmp(o, "SKIP") ||
                   !strcmp(o, "UNSUPPORTED") || !strcmp(o, "NOT-RUN");
    }
    bool incomplete = !s.complete;
    fprintf(f, R"j(<?xml version="1.0" encoding="UTF-8"?>)j"
               "\n"
               R"j(<testsuite name=")j");
    xml_text(f, text_or_empty(s.suite));
    fputs(text_or_empty(s.level), f);
    fprintf(f,
            R"j(" tests="%d" failures="%d" errors="%d" skipped="%d">)j"
            "\n",
            static_cast<int>(s.results_list.size()) + incomplete, failures,
            errors + incomplete, skipped);
    for (int i = 0; i < std::ssize(s.results_list); i++) {
        const RunResult &r = s.results_list[i];
        fprintf(f, R"j(<testcase name=")j");
        xml_text(f, r.id);
        fprintf(f, R"j(" time="%.3f")j", r.milliseconds / 1000);
        const char *tag = nullptr;
        if (!strcmp(r.outcome, "FAIL") || !strcmp(r.outcome, "XPASS"))
            tag = "failure";
        else if (!strcmp(r.outcome, "ERROR") || !strcmp(r.outcome, "CRASH") ||
                 !strcmp(r.outcome, "TIMEOUT"))
            tag = "error";
        else if (strcmp(r.outcome, "PASS"))
            tag = "skipped";
        if (!tag) {
            fprintf(f, "/>\n");
            continue;
        }
        fprintf(f, R"j(><%s message="%s)j", tag, r.outcome);
        if (r.stage) {
            fputs(" [", f);
            xml_text(f, r.stage);
            fputs("]", f);
        }
        fputs(" ", f);
        xml_text(f, r.detail);
        fprintf(f, R"j("/></testcase>)j"
                   "\n");
    }
    if (incomplete) {
        fprintf(f,
                R"j(<testcase name="run-complete"><error message="the run is )j"
                "incomplete: ");
        xml_text(f, text_or_empty(s.problem));
        if (!s.problem)
            xml_text(f, "no successful end record");
        fprintf(f, R"j("/></testcase>)j"
                   "\n");
    }
    fprintf(f, "</testsuite>\n");
    fclose(f);
    return 0;
}

namespace
{

/* the word in single quotes for a shell */
char *shell_quote(const char *w)
{
    common::vector<char> out;
    out.push_back('\'');
    for (; *w; w++) {
        if (*w == '\'') {
            for (const char *e = "'\\''"; *e; e++)
                out.push_back(*e);
        } else
            out.push_back(*w);
    }
    out.push_back('\'');
    out.push_back(0);
    return text_dup(out.data());
}

const RunResult *result_of(const RunSummary &s, const char *id)
{
    for (int i = 0; i < std::ssize(s.results_list); i++)
        if (!strcmp(s.results_list[i].id, id))
            return &s.results_list[i];
    return nullptr;
}

} // namespace

char *run_record_tool_digest()
{
    char *path = realpath("/proc/self/exe", nullptr);
    if (!path)
        return text_dup("unknown");
    return file_digest(path);
}

int run_record_rerun(int argc, char **argv)
{
    const char *directory = nullptr, *id = nullptr, *new_root = nullptr;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--case") && i + 1 < argc)
            id = argv[++i];
        else if (!strcmp(argv[i], "--root") && i + 1 < argc)
            new_root = argv[++i];
        else
            directory = argv[i];
    }
    if (!directory || !id) {
        fprintf(stderr, "usage: vtest --rerun DIR --case ID\n");
        return 2;
    }
    RunSummary s;
    if (!run_record_read(directory, &s) || s.command.empty()) {
        fprintf(stderr, "vtest rerun: no usable archive in %s\n", directory);
        return 2;
    }
    const RunResult *before = result_of(s, id);
    if (!before) {
        fprintf(stderr, "vtest rerun: %s is not in the archive\n", id);
        return 2;
    }
    /* --root: the checkout moved; the recorded working directory is the logical root, and the command's paths below it follow */
    if (new_root && s.cwd) {
        size_t n = strlen(s.cwd);
        for (int i = 0; i < std::ssize(s.command); i++)
            if (!strncmp(s.command[i], s.cwd, n))
                s.command[i] = text_format("%s%s", new_root, s.command[i] + n);
        s.cwd = text_dup(new_root);
    }
    /* an exact rerun needs the same tool: refuse another build (inspection with `show` stays possible) */
    /* the program that runs is this one, never a path the archive names: it must be the vtest that made the archive */
    char *self_path = realpath("/proc/self/exe", nullptr);
    if (!self_path || !s.tool_digest) {
        printf("rerun: the archive has no tool identity to check (inspect it "
               "with --show)\n");
        return 2;
    }
    {
        char *digest = file_digest(self_path);
        if (strcmp(digest, s.tool_digest)) {
            printf("rerun: %s is not the vtest that made the archive (%s, "
                   "recorded %s)\n",
                   self_path, digest, s.tool_digest);
            return 2;
        }
    }
    if (std::ssize(s.command) < 2 || strcmp(s.command[1], "suite")) {
        /* (a recorded command is `vtest suite NAME ...`: the part the rerun reaches) */
        printf("rerun: the recorded command is not a suite run\n");
        return 2;
    }
    /* the recorded command, without its --record and case filters, narrowed to the case */
    char *absolute = realpath(directory, nullptr);
    if (!absolute) {
        fprintf(stderr, "vtest rerun: cannot resolve %s\n", directory);
        return 2;
    }
    /* (the child starts in the recorded directory: its paths are absolute, and each attempt has a directory of its own, so
       an earlier rerun's archive is never this one's) */
    char *scratch =
        text_format("%s/rerun-%ld", absolute, static_cast<long>(getpid()));
    if (!port::tree_remove(scratch)) {
        fprintf(stderr, "vtest rerun: cannot clear %s\n", scratch);
        return 2;
    }
    /* (the recorded vector is the parts' own, `suite NAME ...`: reached by --internal) */
    char *line = text_format("%s --internal", shell_quote(self_path));
    char *environment = text_dup("");
    for (const char *entry : s.environment) {
        if (entry[0] == '!')
            environment =
                text_format("%s -u %s", environment, shell_quote(entry + 1));
        else
            environment = text_format("%s %s", environment, shell_quote(entry));
    }
    if (!s.environment.empty())
        line = text_format("env%s %s", environment, line);
    for (int i = 1; i < std::ssize(s.command); i++) {
        const char *w = s.command[i];
        if (!strcmp(w, "--record") || !strcmp(w, "-k") ||
            !strcmp(w, "--node") || !strcmp(w, "-d") || !strcmp(w, "--junit") ||
            !strcmp(w, "--progress-file") || !strcmp(w, "--replay")) {
            i++; /* (the original run's output stays as it was) */
            continue;
        }
        if (!strcmp(w, "--bless") || !strcmp(w, "--failed") ||
            !strcmp(w, "--lf"))
            continue; /* (a diagnostic rerun does not rewrite expectations) */
        line = text_format("%s %s", line, shell_quote(w));
    }
    /* the case by its exact id: -k matches substrings (case-1 would run case-10) */
    char *selection = text_format("%s.selection", scratch);
    FILE *sel = fopen(selection, "w");
    if (!sel) {
        printf("rerun: cannot write %s\n", selection);
        return 2;
    }
    fprintf(sel, "%s\n", id);
    fclose(sel);
    line = text_format("%s --replay %s --record %s -d %s >/dev/null 2>&1", line,
                       shell_quote(selection), shell_quote(scratch),
                       shell_quote(text_format("%s/work", scratch)));
    if (s.cwd)
        line = text_format("cd %s && %s", shell_quote(s.cwd), line);
    printf("rerun: %s\n", line);
    fflush(stdout);
    (void)system(line);
    RunSummary now;
    if (!run_record_read(scratch, &now)) {
        printf("rerun: no archive from the rerun\n");
        return 2;
    }
    const RunResult *after = result_of(now, id);
    if (!after || !now.complete) {
        printf("rerun: inconclusive (no result for the case)\n");
        return 2;
    }
    printf("rerun: %s before, %s now\n", before->outcome, after->outcome);
    if (!strcmp(after->outcome, "PASS"))
        return 0;
    if (!strcmp(after->outcome, before->outcome) &&
        !strcmp(text_or_empty(after->stage), text_or_empty(before->stage)))
        return 1;
    return 2;
}

int run_record_prune(int argc, char **argv)
{
    const char *parent = nullptr;
    int keep = 20;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--keep") && i + 1 < argc) {
            char *end = nullptr;
            long value = strtol(argv[++i], &end, 10);
            if (!*argv[i] || *end || value < 0 || value > 1000000) {
                fprintf(stderr,
                        "vtest --prune: --keep needs a count, not '%s'\n",
                        argv[i]);
                return 2;
            }
            keep = static_cast<int>(value);
        } else
            parent = argv[i];
    }
    if (!parent) {
        fprintf(stderr, "usage: vtest --prune PARENT --keep N\n");
        return 2;
    }
    static constexpr std::array<const char *, 1> suffixes = {".jsonl"};
    common::vector<char *> files;
    files_below(parent, suffixes.data(), 1, &files);
    struct Run {
        char *directory = nullptr;
        double modified = 0;
    };
    common::vector<Run> runs;
    for (int i = 0; i < std::ssize(files); i++) {
        size_t n = strlen(files[i]);
        if (n < 10 || strcmp(files[i] + n - 10, "/run.jsonl") ||
            strchr(files[i], '/') != files[i] + n - 10)
            continue;
        char *path = text_format("%s/%s", parent, files[i]);
        struct stat st = {};
        if (stat(path, &st))
            continue;
        Run &r = runs.emplace_back();
        r.directory = text_format("%.*s/%.*s", static_cast<int>(strlen(parent)),
                                  parent, static_cast<int>(n - 10), files[i]);
        r.modified = static_cast<double>(st.st_mtime);
    }
    std::sort(runs.begin(), runs.end(), [](const Run &a, const Run &b) {
        return a.modified > b.modified;
    });
    int kept = 0, removed = 0;
    for (int i = 0; i < std::ssize(runs); i++) {
        RunSummary s;
        /* only an archive that read whole and ended is removable: a truncated or malformed record may be a writer between
           flushes, a run still going */
        bool active =
            !run_record_read(runs[i].directory, &s) || s.problem || !s.complete;
        char *pin = text_format("%s/pinned", runs[i].directory);
        bool pinned = access(pin, 0) == 0;
        if (kept < keep || active || pinned) {
            kept++;
            continue;
        }
        if (port::tree_remove(runs[i].directory)) {
            printf("removed %s\n", runs[i].directory);
            removed++;
        }
    }
    printf("prune: %d runs, %d removed\n", static_cast<int>(runs.size()),
           removed);
    return 0;
}

/* the frames of incident N, one per line, each with its function and source line when addr2line is installed (a frame is
   MODULE+0xOFFSET; without the tool, or for a module that is gone, the raw frame is printed) */
static void show_incident(const char *directory, int number)
{
    size_t length = 0;
    char *text = file_text(text_format("%s/run.jsonl", directory), &length);
    if (!text)
        return;
    char *needle = text_format(R"j("kind":"incident","n":%d,)j", number);
    char *line = strstr(text, needle);
    if (!line)
        return;
    char *end = strchr(line, '\n');
    if (end)
        *end = 0;
    char *cause = strstr(line, R"j("cause":")j");
    if (cause)
        printf("incident %d: %s\n", number,
               text_or_empty(unescape(field_string(line, "cause"))));
    for (const char *key : {"address", "pc", "sp", "flags", "regs", "x87"}) {
        char *value = field_string(line, key);
        if (value)
            printf("  %-8s%s\n", key, value);
    }
    char *stack = field_string(line, "stack");
    if (stack && *stack) {
        printf("  stack at sp:\n");
        size_t stack_length = strlen(stack);
        for (size_t i = 0; i < stack_length; i += 32) {
            printf("    +%04zx ", i / 2);
            for (size_t k = i; k < i + 32 && k < stack_length; k++)
                putchar(stack[k]);
            putchar('\n');
        }
    }
    char *frames = strstr(line, R"j("frames":[)j");
    if (!frames)
        return;
    for (char *p = strchr(frames, '['); p && (p = strchr(p, '"')) != nullptr;) {
        char *close = strchr(p + 1, '"');
        if (!close)
            break;
        *close = 0;
        char *frame = p + 1;
        p = close + 1;
        char *plus = strrchr(frame, '+');
        if (!plus) {
            printf("  %s\n", frame);
            continue;
        }
        char *module = text_dup(frame);
        module[plus - frame] = 0;
        /* archive text is data: only a plain path and a hexadecimal offset reach the shell */
        bool plain = module[0] && plus[1] == '0' && plus[2] == 'x' && plus[3];
        for (const char *t = module; *t; t++)
            if (!isalnum(static_cast<unsigned char>(*t)) &&
                !strchr("/._-+", *t))
                plain = false;
        for (const char *t = plus + 3; *t; t++)
            if (!isxdigit(static_cast<unsigned char>(*t)))
                plain = false;
        if (!plain) {
            printf("  %s\n", frame);
            continue;
        }
        FILE *pipe = popen(text_format("addr2line -f -C -e '%s' %s 2>/dev/null",
                                       module, plus + 1),
                           "r");
        std::array<char, 512> name = {}, place = {};
        bool got = pipe &&
                   fgets(name.data(), static_cast<int>(name.size()), pipe) &&
                   fgets(place.data(), static_cast<int>(place.size()), pipe);
        if (pipe)
            pclose(pipe);
        for (char *t : {name.data(), place.data()}) {
            char *nl = strchr(t, '\n');
            if (nl)
                *nl = 0;
        }
        if (got && name[0] != '?')
            printf("  %s  %s (%s)\n", frame, name.data(), place.data());
        else
            printf("  %s\n", frame);
    }
}

int run_record_show(int argc, char **argv)
{
    const char *directory = nullptr;
    bool failed_only = false;
    bool host_requested =
        false; /* --host: the machine record, to diff against another archive's */
    const char *one = nullptr;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--failed"))
            failed_only = true;
        else if (!strcmp(argv[i], "--host"))
            host_requested = true;
        else if (!strcmp(argv[i], "--case") && i + 1 < argc)
            one = argv[++i];
        else
            directory = argv[i];
    }
    if (!directory) {
        fprintf(stderr, "usage: vtest --show DIR [--failed]\n");
        return 2;
    }
    RunSummary s;
    if (!run_record_read(directory, &s)) {
        /* a session's archive: one directory per suite below it */
        static constexpr std::array<const char *, 1> suffixes = {".jsonl"};
        common::vector<char *> files;
        files_below(directory, suffixes.data(), 1, &files);
        int status = 0, found = 0;
        for (int i = 0; i < std::ssize(files); i++) {
            size_t n = strlen(files[i]);
            if (n < 10 || strcmp(files[i] + n - 10, "/run.jsonl") ||
                strchr(files[i], '/') != files[i] + n - 10)
                continue;
            found++;
            common::vector<char *> sub_arguments;
            char *child = text_format("%s/%.*s", directory,
                                      static_cast<int>(n - 10), files[i]);
            sub_arguments.push_back(child);
            if (failed_only)
                sub_arguments.push_back(const_cast<char *>("--failed"));
            if (host_requested)
                sub_arguments.push_back(const_cast<char *>("--host"));
            status = std::max(
                status, run_record_show(static_cast<int>(sub_arguments.size()),
                                        sub_arguments.data()));
        }
        if (found)
            return status;
        fprintf(stderr, "vtest show: cannot read %s/run.jsonl\n", directory);
        return 2;
    }
    if (one) {
        const RunResult *r = result_of(s, one);
        if (!r) {
            fprintf(stderr, "vtest show: %s is not in the archive\n", one);
            return 2;
        }
        printf("%s: %s [%s] %.3f ms\n%s\nrerun: vtest --rerun %s --case %s\n",
               r->id, r->outcome, text_or_empty(r->stage), r->milliseconds,
               text_or_empty(r->detail), directory, one);
        if (r->incident > 0)
            show_incident(directory, r->incident);
        return 0;
    }
    for (int i = 0; i < std::ssize(s.failures); i++)
        printf(
            "FAIL %s\n",
            s.failures
                [i]); /* (every non-green outcome: the line names it by the case's own text) */
    if (host_requested) {
        size_t length = 0;
        char *text = file_text(text_format("%s/run.jsonl", directory), &length);
        char *host = nullptr;
        if (text)
            host = strstr(text, R"j("kind":"host")j");
        if (host) {
            char *end = strchr(host, '\n');
            if (end)
                *end = 0;
            for (const char *key :
                 {"cpu_model", "cpu_microcode", "kernel", "x87"})
                printf("host %-13s %s\n", key,
                       text_or_empty(field_string(host, key)));
            const char *virtualized = "no";
            if (strstr(host, R"j("virtualized":true)j"))
                virtualized = "yes";
            printf("host %-13s %s\n", "virtualized", virtualized);
            printf("host %-13s %s\n", "cpu_flags",
                   text_or_empty(field_string(host, "cpu_flags")));
        }
        return 0;
    }
    if (failed_only)
        return s.problem != nullptr || s.fail != 0 || s.xpass != 0;
    printf("%s: %d cases, %d passed, %d failed, %d xfail, %d xpass, %d not "
           "run\n",
           directory, s.cases, s.pass, s.fail, s.xfail, s.xpass, s.not_run);
    if (s.problem)
        printf("INCOMPLETE: %s\n", s.problem);
    else if (!s.complete)
        printf("INCOMPLETE: the run did not finish its teardown\n");
    if (!s.complete)
        return 2;
    if (s.fail || s.xpass || s.not_run)
        return 1;
    return 0;
}

} // namespace vtest_suite
