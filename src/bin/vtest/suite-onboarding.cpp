/*
 * The onboarding suite: 25 beginner C repair stories against exact messages and semantic
 * contracts (src/test/onboarding, the old src/scripts/vcc-onboarding.py).  Per case and Linux target:
 * the broken program's default and narrated diagnostics are the checked-in text; the JSON records
 * meet the case's contract (a diagnostic of the severity at the line whose message, label and help
 * match the pattern), each carries a stable id, and the three exit statuses agree; the repaired and
 * the valid program are silent.  A documented known gap must still miss its contract, any other
 * case must meet it.  The link story compiles the three programs and links them with vlink and
 * the host C runtime.  The JSON-rebuilds-the-text and SARIF checks are vcc-mutate.py's.
 */
#include "collect.h"
#include "regex.h"
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Json {
    char type = 0; /* o object, a array, s string, n number, l literal */
    char *text = nullptr;
    Array<char *> keys;
    Array<Json *> values;
};

void json_space(const char **p)
{
    while (**p == ' ' || **p == '\t' || **p == '\r' || **p == '\n')
        (*p)++;
}

char *json_string(const char **p)
{
    (*p)++;
    char *text = static_cast<char *>(malloc(strlen(*p) + 1));
    size_t n = 0;
    while (**p && **p != '"') {
        if (**p == '\\' && (*p)[1]) {
            (*p)++;
            char c = **p;
            if (c == 'n')
                c = '\n';
            else if (c == 't')
                c = '\t';
            else if (c == 'u') {
                (*p) += 4; /* (a code point: the contracts are ASCII) */
                c = '?';
            }
            text[n++] = c;
        } else {
            text[n++] = **p;
        }
        (*p)++;
    }
    if (**p)
        (*p)++;
    text[n] = 0;
    return text;
}

Json *json_parse(const char **p)
{
    json_space(p);
    Json *j = static_cast<Json *>(calloc(1, sizeof(Json)));
    if (**p == '{' || **p == '[') {
        j->type = 'o';
        char close = '}';
        if (**p == '[') {
            j->type = 'a';
            close = ']';
        }
        (*p)++;
        for (;;) {
            json_space(p);
            if (!**p || **p == close) {
                if (**p)
                    (*p)++;
                break;
            }
            if (**p == ',') {
                (*p)++;
                continue;
            }
            if (j->type == 'o') {
                json_space(p);
                j->keys.add() = json_string(p);
                json_space(p);
                if (**p == ':')
                    (*p)++;
            }
            j->values.add() = json_parse(p);
        }
    } else if (**p == '"') {
        j->type = 's';
        j->text = json_string(p);
    } else {
        const char *start = *p;
        j->type = 'n';
        while (**p && **p != ',' && **p != '}' && **p != ']' && **p != ' ')
            (*p)++;
        j->text = strndup(start, static_cast<size_t>(*p - start));
        if (!strcmp(j->text, "null") || !strcmp(j->text, "true") ||
            !strcmp(j->text, "false"))
            j->type = 'l';
    }
    return j;
}

Json *json_member(const Json *j, const char *key)
{
    if (!j || j->type != 'o')
        return nullptr;
    for (int i = 0; i < j->keys.n; i++)
        if (!strcmp(j->keys.v[i], key))
            return j->values.v[i];
    return nullptr;
}

/* a string member, or "" */
const char *json_text(const Json *j, const char *key)
{
    Json *m = json_member(j, key);
    if (m && m->type == 's')
        return m->text;
    return "";
}

void flatten(Json *record, Array<Json *> *out)
{
    out->add() = record;
    Json *children = json_member(record, "children");
    if (children && children->type == 'a')
        for (int i = 0; i < children->values.n; i++)
            flatten(children->values.v[i], out);
}

const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    if (slash)
        return slash + 1;
    return path;
}

char *lowered(const char *text)
{
    char *copy = text_dup(text);
    for (char *p = copy; *p; p++)
        if (*p >= 'A' && *p <= 'Z')
            *p = static_cast<char>(*p + 32);
    return copy;
}

int status_read(const char *base, int probe)
{
    size_t n = 0;
    char *text = file_text(text_format("%s.p%d.status", base, probe), &n);
    if (!text)
        return -1;
    return atoi(text);
}

/* argument: "DIRECTORY\x1fGAP", GAP "1" when the target has a documented known gap */
bool onboarding_verify(const char *base, const char *argument, char **detail)
{
    char *copy = text_dup(argument);
    char *rest = copy;
    const char *directory = strsep(&rest, "\x1f");
    const bool gap = rest && *rest == '1';
    char *problems = text_dup("");
    size_t n = 0;
    char *records_text = file_text(text_format("%s.p2.err", base), &n);
    Array<Json *> records;
    for (char *line = records_text; records_text && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        const char *p = line;
        json_space(&p);
        if (*p == '{')
            flatten(json_parse(&p), &records);
        if (!end)
            break;
        line = end + 1;
    }
    int text_status = status_read(base, 0);
    if (text_status != status_read(base, 1))
        problems =
            text_format("%snarrated/text exit status differs; ", problems);
    if (text_status != status_read(base, 2))
        problems = text_format("%stext/JSON exit status differs; ", problems);
    for (int i = 0; i < records.n; i++) {
        const char *id = json_text(records.v[i], "id");
        if (!*id || !strcmp(id, "vcc_unknown"))
            problems =
                text_format("%sdiagnostic lacks a stable ID; ", problems);
        const char *level = json_text(records.v[i], "level");
        if ((!strcmp(level, "error") || !strcmp(level, "fatal error")) &&
            text_status == 0)
            problems = text_format(
                "%serror diagnostic accompanied by successful exit; ",
                problems);
    }
    int missing = 0;
    char *case_text = file_text(text_format("%s/case.txt", directory), &n);
    for (char *line = case_text; case_text && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        int number = 0;
        std::array<char, 32> severity = {};
        int consumed = 0;
        if (!strncmp(line, "expect ", 7) &&
            sscanf(line + 7, "%d %31s %n", &number, severity.data(),
                   &consumed) >= 2) {
            const char *reason = nullptr;
            Regex *re = regex_compile(line + 7 + consumed, &reason);
            bool found = false;
            for (int i = 0; re && i < records.n && !found; i++) {
                Json *location = json_member(records.v[i], "location");
                Json *line_number = json_member(location, "line");
                if (strcmp(json_text(records.v[i], "level"), severity.data()) ||
                    !line_number || atoi(line_number->text) != number ||
                    strcmp(base_name(json_text(location, "file")), "broken.c"))
                    continue;
                char *explanation = lowered(text_format(
                    "%s\n%s\n%s", json_text(records.v[i], "message"),
                    json_text(records.v[i], "label"),
                    json_text(records.v[i], "help")));
                found = regex_search(re, explanation, strlen(explanation));
            }
            if (!found)
                missing++;
        }
        if (!end)
            break;
        line = end + 1;
    }
    if (missing && !gap)
        problems =
            text_format("%s%d of the case's expected diagnostics are missing; ",
                        problems, missing);
    if (!missing && gap)
        problems = text_format(
            "%sthe known gap is closed: remove it from case.txt; ", problems);
    *detail = problems;
    return !*problems;
}

bool has_line(const char *text, const char *prefix, const char *target)
{
    for (const char *line = text; line && *line;) {
        if (!strncmp(line, prefix, strlen(prefix)) &&
            !strncmp(line + strlen(prefix), target, strlen(target)))
            return true;
        line = strchr(line, '\n');
        if (line)
            line++;
    }
    return false;
}

bool file_present(const char *path)
{
    return file_exists(path);
}

void collect_onboarding(const Host &h, const Options &o, Collected *out)
{
    char *root = text_format("%s/src/test/onboarding", h.source_root);
    char **names = nullptr;
    int n = directory_names(root, "", &names);
    char *include = text_format("%s/src/test/rt/include", h.source_root);
    for (int i = 0; i < n; i++) {
        char *directory = text_format("%s/%s", root, names[i]);
        size_t length = 0;
        char *meta = file_text(text_format("%s/case.txt", directory), &length);
        if (!meta)
            continue;
        const bool link_story = has_line(meta, "phase ", "link");
        for (const char *target : {"x86_64-linux-gnu", "aarch64-linux-gnu"}) {
            const bool aarch64 = !strcmp(target, "aarch64-linux-gnu");
            if (link_story && (aarch64 || !host_has_runtime(h)))
                continue; /* (linked and run for the host's own target only) */
            Case &c = case_add(out, "onboarding",
                               text_format("%s %s", names[i], target),
                               directory, o, true);
            c.cwd = directory;
            for (char *q = c.id; *q; q++)
                if (*q == '.' || *q == ' ')
                    *q = '_';
            Array<char *> base;
            base.add() = text_dup("v++");
            base.add() = text_format("--target=%s", target);
            for (const char *a :
                 {"-std=c17", "-Wall", "-Wextra", "-Wconversion",
                  "-fno-color-diagnostics", "-isystem"})
                base.add() = text_dup(a);
            base.add() = include;
            base.add() = text_dup("-isystem");
            base.add() = text_format("%s/freestanding", h.headers);
            for (char *line = meta; *line;) {
                char *end = strchr(line, '\n');
                if (!end)
                    break;
                if (!strncmp(line, "flag ", 5))
                    base.add() =
                        strndup(line + 5, static_cast<size_t>(end - line - 5));
                line = end + 1;
            }
            if (link_story) {
                for (const char *variant : {"broken", "fixed", "valid"}) {
                    Array<char *> compile;
                    for (int k = 0; k < base.n; k++)
                        compile.add() = base[k];
                    compile.add() = text_dup("-c");
                    compile.add() = text_format("%s.c", variant);
                    compile.add() = text_dup("-o");
                    compile.add() = text_format("%s.o", variant);
                    probe_add(&c, compile.v, compile.n, nullptr);
                    Array<char *> link;
                    for (const char *a :
                         {"vlink", "-no-pie", "--eh-frame-hdr",
                          "--dynamic-linker", "/lib64/ld-linux-x86-64.so.2"})
                        link.add() = text_dup(a);
                    for (const char *a : {h.crt1, h.crti, h.crtbegin})
                        link.add() = text_dup(a);
                    link.add() = text_format("%s.o", variant);
                    for (const char *a : {h.libgcc, h.libgcc_s, h.libm, h.libc,
                                          h.libc_nonshared, h.crtend, h.crtn})
                        link.add() = text_dup(a);
                    link.add() = text_dup("-o");
                    link.add() = text_format("%s.exe", variant);
                    Probe &l = probe_add(&c, link.v, link.n, nullptr);
                    l.link = true;
                    if (!strcmp(variant, "broken")) {
                        size_t m = 0;
                        char *want = file_text(
                            text_format("%s/link-error.txt", directory), &m);
                        char *newline = strchr(want, '\n');
                        if (newline)
                            *newline = 0;
                        l.checks = check_refused;
                        l.error_contains = want;
                    } else {
                        l.checks = check_silent;
                    }
                }
                continue;
            }
            std::array<const char *, 3> styles = {
                "", "-fdiagnostics-style=narrated",
                "-fdiagnostics-format=json"};
            std::array<const char *, 3> names_of = {"stderr", "narrated", ""};
            for (size_t style = 0; style < 3; style++) {
                Array<char *> argv;
                for (int k = 0; k < base.n; k++)
                    argv.add() = base[k];
                argv.add() = text_dup("-fsyntax-only");
                if (*styles[style])
                    argv.add() = text_dup(styles[style]);
                argv.add() = text_dup("broken.c");
                char *expect = nullptr;
                if (*names_of[style]) {
                    expect = text_format("%s/%s.%s.expect", directory,
                                         names_of[style], target);
                    if (!file_present(expect))
                        expect = text_format("%s/%s.expect", directory,
                                             names_of[style]);
                }
                probe_add(&c, argv.v, argv.n, expect);
            }
            c.probes.v[2].verify = onboarding_verify;
            c.probes.v[2].verify_reads_streams = true;
            const char *gap = "0";
            if (has_line(meta, "known-gap ", target))
                gap = "1";
            c.probes.v[2].render_argument =
                text_format("%s\x1f%s", directory, gap);
            for (const char *variant : {"fixed", "valid"}) {
                Array<char *> argv;
                for (int k = 0; k < base.n; k++)
                    argv.add() = base[k];
                argv.add() = text_dup("-fsyntax-only");
                argv.add() = text_format("%s.c", variant);
                Probe &p = probe_add(&c, argv.v, argv.n, nullptr);
                p.checks = check_silent;
            }
            (void)aarch64;
        }
    }
}

Suite onboarding_suite = {.name = "onboarding",
                          .covers = "src/test/onboarding src/test/rt/include",
                          .about =
                              "25 beginner C repair stories: exact messages, "
                              "semantic contracts (src/test/onboarding)",
                          .collect = collect_onboarding,
                          .snapshot = true};
SuiteRegistration onboarding_registration(&onboarding_suite);

} // namespace

} // namespace vtest_suite
