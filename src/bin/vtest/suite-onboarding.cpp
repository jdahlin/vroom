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
#include "collector.h"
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
    common::vector<char *> keys;
    common::vector<Json *> values;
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
                j->keys.push_back(json_string(p));
                json_space(p);
                if (**p == ':')
                    (*p)++;
            }
            j->values.push_back(json_parse(p));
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
    for (int i = 0; i < std::ssize(j->keys); i++)
        if (!strcmp(j->keys[i], key))
            return j->values[i];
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

void flatten(Json *record, common::vector<Json *> *out)
{
    out->push_back(record);
    Json *children = json_member(record, "children");
    if (children && children->type == 'a')
        for (int i = 0; i < std::ssize(children->values); i++)
            flatten(children->values[i], out);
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
    common::vector<Json *> records;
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
    for (int i = 0; i < std::ssize(records); i++) {
        const char *id = json_text(records[i], "id");
        if (!*id || !strcmp(id, "vcc_unknown"))
            problems =
                text_format("%sdiagnostic lacks a stable ID; ", problems);
        const char *level = json_text(records[i], "level");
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
            for (int i = 0; re && i < std::ssize(records) && !found; i++) {
                Json *location = json_member(records[i], "location");
                Json *line_number = json_member(location, "line");
                if (strcmp(json_text(records[i], "level"), severity.data()) ||
                    !line_number || atoi(line_number->text) != number ||
                    strcmp(base_name(json_text(location, "file")), "broken.c"))
                    continue;
                char *explanation = lowered(
                    text_format("%s\n%s\n%s", json_text(records[i], "message"),
                                json_text(records[i], "label"),
                                json_text(records[i], "help")));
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
    Collector collector;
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
            Test &test = collector.test(text_format("%s %s", names[i], target))
                             .source(directory)
                             .directory(directory);
            common::vector<char *> base;
            base.push_back(text_dup("v++"));
            base.push_back(text_format("--target=%s", target));
            for (const char *a :
                 {"-std=c17", "-Wall", "-Wextra", "-Wconversion",
                  "-fno-color-diagnostics", "-isystem"})
                base.push_back(text_dup(a));
            base.push_back(include);
            base.push_back(text_dup("-isystem"));
            base.push_back(text_format("%s/freestanding", h.headers));
            for (char *line = meta; *line;) {
                char *end = strchr(line, '\n');
                if (!end)
                    break;
                if (!strncmp(line, "flag ", 5))
                    base.push_back(
                        strndup(line + 5, static_cast<size_t>(end - line - 5)));
                line = end + 1;
            }
            if (link_story) {
                for (const char *variant : {"broken", "fixed", "valid"}) {
                    test.probe({.argv = {}, .expectation = ""});
                    for (char *f : base)
                        test.probe_argument(f);
                    test.probe_argument("-c");
                    test.probe_argument(text_format("%s.c", variant));
                    test.probe_argument("-o");
                    test.probe_argument(text_format("%s.o", variant));
                    unsigned checks = check_silent;
                    const char *want_text = nullptr;
                    if (!strcmp(variant, "broken")) {
                        size_t m = 0;
                        char *want = file_text(
                            text_format("%s/link-error.txt", directory), &m);
                        char *newline = strchr(want, '\n');
                        if (newline)
                            *newline = 0;
                        checks = check_refused;
                        want_text = want;
                    }
                    test.probe(
                        {.argv = {"vlink", "-no-pie", "--eh-frame-hdr",
                                  "--dynamic-linker",
                                  "/lib64/ld-linux-x86-64.so.2", h.crt1, h.crti,
                                  h.crtbegin, text_format("%s.o", variant),
                                  h.libgcc, h.libgcc_s, h.libm, h.libc,
                                  h.libc_nonshared, h.crtend, h.crtn, "-o",
                                  text_format("%s.exe", variant)},
                         .expectation = "",
                         .checks = checks,
                         .link = true,
                         .error_contains = want_text});
                }
                continue;
            }
            std::array<const char *, 3> styles = {
                "", "-fdiagnostics-style=narrated",
                "-fdiagnostics-format=json"};
            std::array<const char *, 3> names_of = {"stderr", "narrated", ""};
            const char *gap = "0";
            if (has_line(meta, "known-gap ", target))
                gap = "1";
            for (size_t style = 0; style < 3; style++) {
                const char *expect = "";
                if (*names_of[style]) {
                    expect = text_format("%s/%s.%s.expect", directory,
                                         names_of[style], target);
                    if (!file_present(expect))
                        expect = text_format("%s/%s.expect", directory,
                                             names_of[style]);
                }
                if (style == 2)
                    test.probe({.argv = {},
                                .expectation = expect,
                                .render_argument =
                                    text_format("%s\x1f%s", directory, gap),
                                .verify = onboarding_verify,
                                .verify_reads_streams = true});
                else
                    test.probe({.argv = {}, .expectation = expect});
                for (char *f : base)
                    test.probe_argument(f);
                test.probe_argument("-fsyntax-only");
                if (*styles[style])
                    test.probe_argument(styles[style]);
                test.probe_argument("broken.c");
            }
            for (const char *variant : {"fixed", "valid"}) {
                test.probe(
                    {.argv = {}, .expectation = "", .checks = check_silent});
                for (char *f : base)
                    test.probe_argument(f);
                test.probe_argument("-fsyntax-only");
                test.probe_argument(text_format("%s.c", variant));
            }
            (void)aarch64;
        }
    }
    collector_cases("onboarding", collector, h, o, out);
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
