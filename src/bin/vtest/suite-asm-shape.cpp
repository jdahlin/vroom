/*
 * The asm-shape suite: src/test/asm-shape, C or C++ in, assembly checked.  A file's header comment says why the
 * code should have that shape, then (each on a line ` * KEY: ...`):
 *   TARGET: triple         what v++ -S compiles for
 *   LEVEL: -O1 -O3         (default -O2) each is compiled and checked      FLAGS: more options (-g: the .loc lines are in the text)
 *   WITH: f: RE            an instruction of f whose mnemonic matches RE (a size suffix b w l q allowed)
 *   WITHOUT: f: RE         none does
 *   NO-OPERAND: f: RE      no instruction's operands contain RE
 *   TEXT / NO-TEXT: f: RE  f's instructions, one "\tmnemonic\toperands" line each, do / do not match RE
 *   COUNT: f: RE: N        exactly N of those lines match RE (N..M: at least N, at most M)
 *   MATCH / NO-MATCH: f: RE   RE matches / does not match f's whole assembly text
 *   (f in quotes when the assembly has it so: "?f@@YAXXZ")
 *   ORDER: f g h           those functions are defined in that order (others between them allowed)
 * Another word in capitals and a colon there is an error.  Compiled in process (vxx::words_run); expressions are regex.h's.
 */
#include "check.h"
#include "collector.h"
#include "regex.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

namespace vtest_suite
{

namespace
{

struct Instruction {
    char *mnemonic = nullptr;
    char *operands = nullptr;
};

struct AsmFunction {
    char *name = nullptr;
    common::vector<Instruction> instructions;
    char *text = nullptr; /* every line after the label */
    size_t text_length = 0;
};

struct ShapeContext {
    char *root = nullptr;
    char *directory = nullptr;
};

bool word_start(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           (c >= '0' && c <= '9');
}

/* the length of the name `text` starts with, 0 for none; Microsoft's C++ names
   are in quotes, which belong to it */
size_t name_length_at(const char *text)
{
    size_t n = 0;
    if (text[0] == '"') {
        n = 1;
        while (text[n] && text[n] != '"' && text[n] != '\n')
            n++;
        if (text[n] != '"')
            return 0;
        return n + 1;
    }
    while (word_start(text[n]))
        n++;
    return n;
}

/* `name:` at the start of a line: the length of name, else 0 (and for a
   block's label, which is LBB1_2 on Apple's targets, .LBB1_2 elsewhere) */
size_t label_length(const char *line)
{
    if (!strncmp(line, "LBB", 3))
        return 0;
    size_t n = name_length_at(line);
    if (n && line[n] == ':')
        return n;
    return 0;
}

void functions_read(char *assembly, common::vector<AsmFunction> *out)
{
    AsmFunction *current = nullptr;
    for (char *line = assembly; *line;) {
        char *end = strchr(line, '\n');
        size_t length = strlen(line);
        if (end)
            length = static_cast<size_t>(end - line);
        size_t label = label_length(line);
        if (label) {
            AsmFunction &f = out->emplace_back();
            f.name = static_cast<char *>(malloc(label + 1));
            memcpy(f.name, line, label);
            f.name[label] = 0;
            f.text = line + length;
            if (end)
                f.text = end + 1;
            current = &f;
        } else if (current) {
            if (line[0] == '\t' && line[1] >= 'a' && line[1] <= 'z') {
                size_t m = 1;
                while (word_start(line[1 + m]) || line[1 + m] == '.')
                    m++;
                /* (\w also takes digits and _; the mnemonic stops at a space or tab) */
                Instruction &in = current->instructions.emplace_back();
                in.mnemonic = static_cast<char *>(malloc(m + 1));
                memcpy(in.mnemonic, line + 1, m);
                in.mnemonic[m] = 0;
                const char *rest = line + 1 + m;
                while (*rest == ' ' || *rest == '\t' || *rest == '\r' ||
                       *rest == '\f' || *rest == '\v')
                    rest++;
                size_t rest_length = length - static_cast<size_t>(rest - line);
                in.operands = static_cast<char *>(malloc(rest_length + 1));
                memcpy(in.operands, rest, rest_length);
                in.operands[rest_length] = 0;
            }
            const char *line_end = line + length;
            if (end)
                line_end = end + 1;
            current->text_length =
                static_cast<size_t>(line_end - current->text);
        }
        if (!end)
            break;
        line = end + 1;
    }
}

/* the first value of ` * KEY: value` lines; every one in order with next */
char *directive_next(const char *text, const char *key, const char **cursor)
{
    char *needle = text_format("\n * %s: ", key);
    const char *at = strstr(*cursor, needle);
    if (!at && *cursor == text &&
        !strncmp(text, needle + 1, strlen(needle) - 1))
        at = text - 1;
    free(needle);
    if (!at)
        return nullptr;
    at += strlen(key) + 6;
    const char *end = strchr(at, '\n');
    size_t n = strlen(at);
    if (end)
        n = static_cast<size_t>(end - at);
    char *value = static_cast<char *>(malloc(n + 1));
    memcpy(value, at, n);
    value[n] = 0;
    while (n && (value[n - 1] == '\r' || value[n - 1] == ' '))
        value[--n] = 0;
    *cursor = at + n;
    return value;
}

char *directive_one(const char *text, const char *key)
{
    const char *cursor = text;
    return directive_next(text, key, &cursor);
}

AsmFunction *function_named(common::vector<AsmFunction> &fns, const char *name)
{
    AsmFunction *found = nullptr;
    for (int i = 0; i < std::ssize(fns); i++)
        if (!strcmp(fns[i].name, name))
            found = &fns[i];
    return found;
}

Regex *compile_or_note(const char *pattern, common::vector<char *> *problems)
{
    const char *why = nullptr;
    Regex *r = regex_compile(pattern, &why);
    if (!r)
        problems->push_back(text_format("pattern %s: %s", pattern, why));
    return r;
}

void note(common::vector<char *> *problems, const char *file, const char *kind,
          const char *name, const char *pattern, const char *got)
{
    problems->push_back(
        text_format("%s: %s: %s: got %.300s", kind, name, pattern, got));
    (void)file;
}

Host suite_host;
FixtureRef<ShapeContext> workspace;

const char *workspace_up(FixtureFrame &, ShapeContext &c)
{
    c.root = text_dup(suite_host.source_root);
    c.directory = text_format("%s/src/test/asm-shape", suite_host.source_root);
    return nullptr;
}

constexpr std::array<const char *, 7> CHECK_KINDS = {
    "MATCH", "NO-MATCH", "WITH", "WITHOUT", "NO-OPERAND", "TEXT", "NO-TEXT"};
constexpr std::array<const char *, 5> OTHER_KINDS = {"TARGET", "LEVEL", "FLAGS",
                                                     "ORDER", "COUNT"};

/* a line ` * WORD: ` with a word that no directive has: it would check nothing */
void unknown_directives(const char *text, common::vector<char *> *problems)
{
    for (const char *line = text; line; line = strchr(line, '\n')) {
        line += *line == '\n';
        if (strncmp(line, " * ", 3) != 0)
            continue;
        const char *word = line + 3;
        const size_t length = strspn(word, "ABCDEFGHIJKLMNOPQRSTUVWXYZ-");
        if (length < 2 || word[length] != ':')
            continue;
        const std::string_view name(word, length);
        bool known = false;
        for (const char *kind : CHECK_KINDS)
            known |= name == kind;
        for (const char *kind : OTHER_KINDS)
            known |= name == kind;
        if (!known)
            problems->push_back(text_format("%.*s: no such directive",
                                            static_cast<int>(length), word));
    }
}

/* `COUNT: name: pattern: N` or `N..M`: so many of the function's instructions match */
void count_check(char *line, common::vector<AsmFunction> &fns,
                 common::vector<char *> *problems)
{
    const size_t name_length = name_length_at(line);
    char *limits = nullptr;
    for (char *at = line; (at = strstr(at, ": ")); at += 2)
        limits = at;
    char *end = nullptr;
    long least = 0;
    long most = 0;
    if (limits) {
        least = most = strtol(limits + 2, &end, 10);
        if (end != limits + 2 && !strncmp(end, "..", 2))
            most = strtol(end + 2, &end, 10);
    }
    if (!name_length || strncmp(line + name_length, ": ", 2) != 0 ||
        limits <= line + name_length || end == limits + 2 || *end) {
        problems->push_back(text_format(
            "COUNT: %s: not `function: pattern: N`, so nothing is checked",
            line));
        return;
    }
    line[name_length] = 0;
    *limits = 0;
    const char *pattern = line + name_length + 2;
    AsmFunction *f = function_named(fns, line);
    Regex *r = compile_or_note(pattern, problems);
    if (!r)
        return;
    long found = 0;
    if (f)
        for (const Instruction &instruction : f->instructions) {
            char *listed = text_format("\t%s\t%s", instruction.mnemonic,
                                       instruction.operands);
            found += regex_search(r, listed, strlen(listed));
            free(listed);
        }
    if (!f || f->instructions.empty() || found < least || found > most)
        problems->push_back(text_format("COUNT: %s: %s: %ld, not %s", line,
                                        pattern, found, limits + 2));
}

/* one pass over the lines `* KIND: name: pattern` of the given kinds */
void line_checks(const char *text, const char *const *kinds, int kind_count,
                 common::vector<AsmFunction> &fns,
                 common::vector<char *> *problems)
{
    for (const char *line = text; *line;) {
        const char *end = strchr(line, '\n');
        size_t length = strlen(line);
        if (end)
            length = static_cast<size_t>(end - line);
        if (length > 4 && !strncmp(line, " * ", 3)) {
            for (int k = 0; k < kind_count; k++) {
                size_t kl = strlen(kinds[k]);
                if (length > 3 + kl + 2 && !strncmp(line + 3, kinds[k], kl) &&
                    line[3 + kl] == ':' && line[4 + kl] == ' ') {
                    char *rest = static_cast<char *>(malloc(length + 1));
                    memcpy(rest, line + 5 + kl, length - 5 - kl);
                    rest[length - 5 - kl] = 0;
                    char *colon = strstr(rest, ": ");
                    size_t name_length = name_length_at(rest);
                    if (!colon || colon != rest + name_length || !name_length)
                        problems->push_back(text_format(
                            "%s: %s: not `function: pattern`, so nothing is "
                            "checked",
                            kinds[k], rest));
                    else {
                        *colon = 0;
                        char *pattern = colon + 2;
                        const char *kind = kinds[k];
                        AsmFunction *f = function_named(fns, rest);
                        Regex *r = compile_or_note(pattern, problems);
                        if (r) {
                            bool search_kind = !strcmp(kind, "MATCH") ||
                                               !strcmp(kind, "NO-MATCH");
                            if (search_kind) {
                                bool hit = false;
                                if (f)
                                    hit = regex_search(r, f->text,
                                                       f->text_length);
                                if (!f || hit != !strcmp(kind, "MATCH"))
                                    note(problems, "", kind, rest, pattern,
                                         "the function's text");
                            } else {
                                bool hit = false;
                                bool listing_kind = !strcmp(kind, "TEXT") ||
                                                    !strcmp(kind, "NO-TEXT");
                                if (f && listing_kind) {
                                    char *listing = text_dup("");
                                    for (int i = 0;
                                         i < std::ssize(f->instructions); i++) {
                                        char *more = text_format(
                                            "%s\t%s\t%s\n", listing,
                                            f->instructions[i].mnemonic,
                                            f->instructions[i].operands);
                                        free(listing);
                                        listing = more;
                                    }
                                    hit = regex_search(r, listing,
                                                       strlen(listing));
                                    free(listing);
                                } else if (f && !strcmp(kind, "NO-OPERAND")) {
                                    for (int i = 0;
                                         i < std::ssize(f->instructions); i++)
                                        if (regex_search(
                                                r, f->instructions[i].operands,
                                                strlen(f->instructions[i]
                                                           .operands)))
                                            hit = true;
                                } else if (f) {
                                    char *anchored =
                                        text_format("(?:%s)[bwlq]?$", pattern);
                                    Regex *whole =
                                        compile_or_note(anchored, problems);
                                    for (int i = 0;
                                         whole &&
                                         i < std::ssize(f->instructions);
                                         i++)
                                        if (regex_match(
                                                whole,
                                                f->instructions[i].mnemonic,
                                                strlen(f->instructions[i]
                                                           .mnemonic)))
                                            hit = true;
                                }
                                bool want = !strcmp(kind, "WITH") ||
                                            !strcmp(kind, "TEXT");
                                if (!f || f->instructions.empty() ||
                                    hit != want)
                                    note(problems, "", kind, rest, pattern,
                                         "its instructions");
                            }
                        }
                    }
                }
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
}

/* the checks of the file `text` at one level */
char *judge_level(const ShapeContext *s, char *path, const char *text,
                  const char *level)
{
    char *target = directive_one(text, "TARGET");
    if (!target)
        return text_dup("no TARGET line");
    char *flags = directive_one(text, "FLAGS");
    common::vector<char *> args;
    args.push_back(text_format("--target=%s", target));
    args.push_back(text_dup(level));
    if (flags) {
        char *rest = flags;
        for (char *w = nullptr; (w = strsep(&rest, " \t"));)
            if (*w)
                args.push_back(w);
    }
    args.push_back(text_dup("-S"));
    args.push_back(path);
    args.push_back(text_dup("-o"));
    args.push_back(text_dup("-"));
    char *diagnostics = nullptr, *assembly = nullptr;
    int status =
        compile_capture(s->root, args.data(), static_cast<int>(args.size()),
                        &diagnostics, &assembly);
    if (status)
        return text_format("does not compile:\n%s", diagnostics);
    common::vector<AsmFunction> fns;
    functions_read(assembly, &fns);
    common::vector<char *> problems;
    /* ORDER lines */
    const char *cursor = text;
    while (char *names = directive_next(text, "ORDER", &cursor)) {
        common::vector<char *> want;
        char *rest = names;
        for (char *w = nullptr; (w = strsep(&rest, " \t"));)
            if (*w)
                want.push_back(w);
        int last = -1;
        bool ok = true;
        for (int i = 0; i < std::ssize(want); i++) {
            int at = -1;
            for (int k = 0; k < std::ssize(fns); k++)
                if (!strcmp(fns[k].name, want[i]) && at < 0)
                    at = k;
            if (at < 0 || at < last)
                ok = false;
            last = at;
        }
        if (!ok)
            problems.push_back(text_format("ORDER: %s", names));
    }
    unknown_directives(text, &problems);
    line_checks(text, CHECK_KINDS.data(), static_cast<int>(CHECK_KINDS.size()),
                fns, &problems);
    cursor = text;
    while (char *line = directive_next(text, "COUNT", &cursor))
        count_check(line, fns, &problems);
    if (problems.empty())
        return nullptr;
    char *joined = text_dup("");
    for (int i = 0; i < std::ssize(problems); i++) {
        char *more = text_format("%s%s: %s\n", joined, level, problems[i]);
        free(joined);
        joined = more;
    }
    return joined;
}

char *judge_file(void *, const Instance &instance)
{
    const ShapeContext *s = &instance.get(workspace);
    char *path = text_format("%s/%s", s->directory, instance.test);
    size_t length = 0;
    const char *text = file_text(path, &length);
    if (!text)
        return text_format("cannot read %s", path);
    char *levels = directive_one(text, "LEVEL");
    if (!levels)
        return judge_level(s, path, text, "-O2");
    char *rest = levels;
    for (char *level = nullptr; (level = strsep(&rest, " \t"));)
        if (*level)
            if (char *failed = judge_level(s, path, text, level))
                return failed;
    return nullptr;
}

int run_asm(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<ShapeContext, workspace_up>(
        "workspace", FixtureSuite);
    char *directory = text_format("%s/src/test/asm-shape", h.source_root);
    const std::array<const char *, 2> suffixes = {".c", ".cpp"};
    common::vector<char *> files;
    files_below(directory, suffixes.data(), 2, &files);
    for (char *file : files) {
        size_t length = 0;
        char *text = file_text(text_format("%s/%s", directory, file), &length);
        /* (the intrinsics headers are clang's, not ours) */
        if (!h.intrinsics_include && text && strstr(text, "mmintrin.h>"))
            collector.drop(
                text_format("%s: needs mmintrin.h>, not on this host", file));
        /* (a v++ built on Windows is given no directory of ours) */
        else if (!strcmp(h.os, "windows") && text &&
                 strstr(text, "<arm_neon.h>"))
            collector.drop(
                text_format("%s: needs arm_neon.h, not on this host", file));
        else
            collector.test(file).uses({workspace});
    }
    return collector_run("asm-shape", collector, judge_file, nullptr, o, false);
}

Suite asm_suite = {
    .name = "asm-shape",
    .covers = "src/arch/a64 src/arch/x64 src/codegen src/test/asm-shape",
    .about = "C in, assembly checked (src/test/asm-shape)",
    .run = run_asm};
SuiteRegistration asm_registration(&asm_suite);

} // namespace

} // namespace vtest_suite
