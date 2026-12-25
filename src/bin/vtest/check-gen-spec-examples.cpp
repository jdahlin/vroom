/*
 * vtest --gen spec-examples [--draft n4861] [--spec DIR]: the C++ standard's examples as
 * conformance tests (doc/PLAN-spec-examples.md): the part of src/tools/gen-spec-examples.py that
 * CI runs, `--render`, without clang.
 *
 * Reads the Markdown that src/scripts/cxx-spec.py generated (work/spec/cxx-spec) and
 * src/test/cxx/spec/DRAFT/manifest.tsv (per test: the rule that made it self-contained, written
 * once by gen-spec-examples.py with clang's answers), and writes, outside the tree (the
 * standard's text may not be redistributed), one test per example with code in
 * work/spec/conformance-examples/DRAFT/CLAUSE/STABLE.NAME.K.cpp (K the example's position in its
 * subclause).  Choosing the wrapping (`gen-spec-examples.py`, `--check`) needs clang++-23 and
 * stays that script's.  Never edit the output by hand.
 */
#include <algorithm>
#include <array>
#include <stdio.h>
#include <host/posix.h>
#include "port/fd.h"
#include "common/digest.h"
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 7> support_headers = {
    "compare", "coroutine", "cstddef", "initializer_list",
    "new",     "typeinfo",  "utility"};
constexpr std::array<const char *, 39> library_headers = {
    "algorithm", "any",         "array",       "atomic",
    "bitset",    "chrono",      "compare",     "complex",
    "concepts",  "cstddef",     "cstdint",     "deque",
    "exception", "execution",   "functional",  "initializer_list",
    "iostream",  "iterator",    "limits",      "list",
    "map",       "memory",      "mutex",       "numeric",
    "optional",  "ranges",      "set",         "span",
    "sstream",   "string",      "string_view", "thread",
    "tuple",     "type_traits", "typeinfo",    "unordered_map",
    "utility",   "variant",     "vector"};

char *dup_n(const char *s, size_t n)
{
    char *r = static_cast<char *>(malloc(n + 1));
    memcpy(r, s, n);
    r[n] = 0;
    return r;
}

char *concat(const char *a, const char *b)
{
    return vtest_suite::text_format("%s%s", a, b);
}

int count_lines(const char *s)
{
    int n = 0;
    for (; *s; s++)
        if (*s == '\n')
            n++;
    return n;
}

bool string_less(char *a, char *b)
{
    return strcmp(a, b) < 0;
}

/* ---- the standard's verdict on one line ---- */

bool word_after(const char *p, size_t n)
{
    return !is_word(p[n]);
}

bool is_reject_line(const char *line)
{
    const char *slash = strstr(line, "//");
    if (!slash)
        return false;
    const char *c = slash + 2;
    while (is_space(*c))
        c++;
    char *low = vtest_suite::text_dup(c);
    size_t n = strlen(low);
    while (n && is_space(low[n - 1]))
        low[--n] = 0;
    for (char *p = low; *p; p++)
        if (*p >= 'A' && *p <= 'Z')
            *p = static_cast<char>(*p + 32);
    if ((!strncmp(low, "ok", 2) && word_after(low, 2)) ||
        (!strncmp(low, "well-formed", 11) && word_after(low, 11)))
        return false; /* accept */
    if (strstr(low, "no diagnostic required") || strstr(low, "ifndr"))
        return false;
    for (const char *p = strstr(low, "undefined behavior"); p;
         p = strstr(p + 1, "undefined behavior"))
        if ((p == low || !is_word(p[-1])) && word_after(p, 18))
            return false; /* ub */
    static constexpr std::array<const char *, 2> accepts = {"not an error",
                                                            "not ill-formed"};
    for (const char *what : accepts) {
        size_t wl = strlen(what);
        for (const char *p = strstr(low, what); p; p = strstr(p + 1, what))
            if ((p == low || !is_word(p[-1])) && word_after(p, wl))
                return false;
    }
    if ((!strncmp(low, "error", 5) && word_after(low, 5)) ||
        (!strncmp(low, "ill-formed", 10) && word_after(low, 10)))
        return true;
    static constexpr std::array<const char *, 2> words = {"error",
                                                          "ill-formed"};
    for (const char *what : words) {
        size_t wl = strlen(what);
        for (const char *p = strstr(low, what); p; p = strstr(p + 1, what)) {
            if (p != low && is_word(p[-1]))
                continue;
            const char *q = p + wl;
            while (is_space(*q))
                q++;
            if (*q == ':' || *q == ';' || *q == ',' || *q == '.')
                return true;
        }
    }
    return false;
}

/* `if (c)  // ...`: the body is elided; an empty statement keeps the next line out of it */
char *elide(const char *code)
{
    size_t n = strlen(code);
    char *out = static_cast<char *>(malloc(n * 2 + 2));
    size_t k = 0;
    size_t last_end = 0;
    size_t copied = 0;
    for (size_t p = 0; p < n; p++) {
        if (p && code[p - 1] != '\n')
            continue;
        if (p < last_end)
            continue;
        size_t q = p;
        while (q < n && is_space(code[q]))
            q++;
        size_t kw = 0;
        if (!strncmp(code + q, "if", 2))
            kw = 2;
        else if (!strncmp(code + q, "while", 5))
            kw = 5;
        else if (!strncmp(code + q, "for", 3))
            kw = 3;
        if (!kw)
            continue;
        /* the keyword must be the first thing on its line for this p (or an earlier blank run) */
        size_t line_start = q;
        while (line_start > 0 && code[line_start - 1] != '\n')
            line_start--;
        if (line_start < p)
            continue;
        size_t o = q + kw;
        while (is_space(code[o]))
            o++;
        if (code[o] != '(')
            continue;
        size_t eol = o;
        while (code[eol] && code[eol] != '\n')
            eol++;
        /* the last ')' of the line after which "// ..." follows */
        size_t found = 0;
        size_t tail_end = 0;
        for (size_t r = eol; r > o; r--) {
            if (code[r - 1] != ')')
                continue;
            size_t t = r;
            while (is_space(code[t]))
                t++;
            if (strncmp(code + t, "//", 2))
                continue;
            t += 2;
            while (is_space(code[t]))
                t++;
            if (strncmp(code + t, "...", 3))
                continue;
            found = r;
            tail_end = t + 3;
            break;
        }
        if (!found)
            continue;
        memcpy(out + k, code + copied, found - copied);
        k += found - copied;
        out[k++] = ';';
        copied = found;
        last_end = tail_end;
    }
    memcpy(out + k, code + copied, n - copied);
    k += n - copied;
    out[k] = 0;
    return out;
}

/* ''.join('\n' if verdict(l) == 'reject' else l + '\n' for l in code.splitlines()) */
char *blank_errors(const char *code)
{
    size_t n = strlen(code);
    char *out = static_cast<char *>(malloc(n + 2));
    size_t k = 0;
    size_t i = 0;
    while (i < n) {
        size_t e = i;
        while (e < n && code[e] != '\n' && code[e] != '\r' && code[e] != '\v' &&
               code[e] != '\f')
            e++;
        char *line = dup_n(code + i, e - i);
        if (is_reject_line(line)) {
            out[k++] = '\n';
        } else {
            memcpy(out + k, line, e - i);
            k += e - i;
            out[k++] = '\n';
        }
        if (e < n && code[e] == '\r' && code[e + 1] == '\n')
            e++;
        i = e + 1;
    }
    out[k] = 0;
    return out;
}

char *code_hash(const char *code)
{
    std::array<uint8_t, 32> digest = {};
    common::digest_sha256(code, strlen(code), digest.data());
    char *hex = static_cast<char *>(malloc(17));
    static constexpr const char *digits = "0123456789abcdef";
    for (size_t i = 0; i < 8; i++) {
        hex[i * 2] = digits[digest[i] >> 4];
        hex[i * 2 + 1] = digits[digest[i] & 15];
    }
    hex[16] = 0;
    return hex;
}

/* a line of code (after leading white space) starts with template, namespace or #; WIDE: also
   export, module, import and extern "C" */
bool code_has_line(const char *code, bool wide)
{
    for (const char *p = code; *p;) {
        const char *q = p;
        while (*q && is_space(*q))
            q++;
        bool found = !strncmp(q, "template", 8) ||
                     !strncmp(q, "namespace", 9) || *q == '#';
        if (wide) {
            found = found || !strncmp(q, "export", 6) ||
                    !strncmp(q, "module", 6) || !strncmp(q, "import", 6);
            if (!strncmp(q, "extern", 6) && is_space(q[6])) {
                const char *r = q + 6;
                while (is_space(*r))
                    r++;
                found = found || *r == '"';
            }
        }
        if (found)
            return true;
        const char *nl = strchr(q, '\n');
        if (!nl)
            break;
        p = nl + 1;
    }
    return false;
}

struct Candidate {
    char *name = nullptr;
    char *prefix = nullptr;
    char *suffix = nullptr;
};

/* the hand-written completion of an example: stale (hash differs), none, or its prefix and suffix */
int completion(Context &c, const char *stable, int k, const char *code,
               char **prefix, char **suffix)
{
    char *path = vtest_suite::text_format(
        "%s/src/test/cxx/spec/completions/%s.%d.cpp", c.root, stable, k);
    if (access(path, 0) != 0)
        return 0;
    size_t length = 0;
    char *text = vtest_suite::file_text(path, &length);
    if (!text)
        return 0;
    /* ^// code-hash: (\w+) */
    char *want = code_hash(code);
    bool matched = false;
    for (const char *p = text; *p; p++) {
        if ((p == text || p[-1] == '\n') && !strncmp(p, "// code-hash: ", 14)) {
            const char *w = p + 14;
            const char *e = w;
            while (is_word(*e))
                e++;
            if (e > w) {
                matched = static_cast<size_t>(e - w) == strlen(want) &&
                          !strncmp(w, want, strlen(want));
                break;
            }
        }
    }
    if (!matched)
        return 2;
    const char *pre = nullptr;
    const char *suf = nullptr;
    for (const char *p = text; *p; p++) {
        if (p != text && p[-1] != '\n')
            continue;
        if (!pre && !strncmp(p, "// prefix\n", 10))
            pre = p + 10;
        if (!suf && !strncmp(p, "// suffix\n", 10))
            suf = p + 10;
    }
    *prefix = vtest_suite::text_dup("");
    *suffix = vtest_suite::text_dup("");
    if (pre) {
        const char *end = pre + strlen(pre);
        for (const char *p = pre; *p; p++) {
            if (p[-1] == '\n' && !strncmp(p, "// suffix", 9)) {
                end = p;
                break;
            }
        }
        *prefix = dup_n(pre, static_cast<size_t>(end - pre));
    }
    if (suf)
        *suffix = vtest_suite::text_dup(suf);
    return 1;
}

void add_candidate(common::vector<Candidate> *o, const char *name,
                   const char *pre, const char *suf)
{
    Candidate &cand = o->emplace_back();
    cand.name = vtest_suite::text_dup(name);
    cand.prefix = vtest_suite::text_dup(pre);
    cand.suffix = vtest_suite::text_dup(suf);
}

common::vector<Candidate> candidates(Context &c, const char *clause,
                                     const char *stable, int k,
                                     const char *code,
                                     const common::vector<char *> &earlier)
{
    common::vector<Candidate> out;
    char *comp_pre = nullptr;
    char *comp_suf = nullptr;
    if (completion(c, stable, k, code, &comp_pre, &comp_suf) == 1) {
        Candidate &cand = out.emplace_back();
        cand.name = vtest_suite::text_dup("completion");
        cand.prefix = comp_pre;
        cand.suffix = comp_suf;
    }
    char *prior = vtest_suite::text_dup("");
    common::vector<char *> list = earlier;
    for (int i = 0; i < std::ssize(list); i++)
        prior = concat(prior, blank_errors(list[i]));
    bool has_prior = *prior != 0;
    add_candidate(&out, "plain", "", "");
    if (has_prior)
        add_candidate(&out, "earlier", prior, "");
    if (!code_has_line(code, true)) {
        add_candidate(&out, "body", "void spec_example_body() {\n", "}\n");
        if (has_prior)
            add_candidate(&out, "earlier+body",
                          concat(prior, "void spec_example_body() {\n"), "}\n");
    }
    if (strcmp(clause, "lib")) {
        char *sup = vtest_suite::text_dup("");
        for (const char *h : support_headers)
            sup = concat(sup, vtest_suite::text_format("#include <%s>\n", h));
        add_candidate(&out, "support", sup, "");
        if (has_prior)
            add_candidate(&out, "support+earlier", concat(sup, prior), "");
    } else {
        char *inc = vtest_suite::text_dup("");
        for (const char *h : library_headers)
            inc = concat(inc, vtest_suite::text_format("#include <%s>\n", h));
        inc = concat(inc, "using namespace std;\n");
        add_candidate(&out, "library", inc, "");
        if (!code_has_line(code, false))
            add_candidate(&out, "library+body",
                          concat(inc, "void spec_example_body() {\n"), "}\n");
    }
    return out;
}

/* ---- the standard's examples ---- */

struct Example {
    char *clause = nullptr;
    char *stable = nullptr;
    int k = 0;
    char *label = nullptr;
    char *para = nullptr;
    char *code = nullptr;
    common::vector<char *> earlier;
};

void collect_dirs(const char *dir, common::vector<char *> *out)
{
    out->push_back(vtest_suite::text_dup(dir));
    port::DirList entries(dir);
    if (!entries)
        return;
    common::vector<char *> names;
    while (const char *name = entries.next()) {
        if (!strcmp(name, ".") || !strcmp(name, ".."))
            continue;
        names.push_back(vtest_suite::text_dup(name));
    }
    for (int i = 0; i < std::ssize(names); i++) {
        char *path = vtest_suite::text_format("%s/%s", dir, names[i]);
        struct stat st = {};
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
            collect_dirs(path, out);
    }
}

common::vector<char *> files_of(const char *dir)
{
    common::vector<char *> names;
    port::DirList entries(dir);
    if (!entries)
        return names;
    while (const char *name = entries.next()) {
        char *path = vtest_suite::text_format("%s/%s", dir, name);
        struct stat st = {};
        if (stat(path, &st) == 0 && !S_ISDIR(st.st_mode))
            names.push_back(vtest_suite::text_dup(name));
    }
    std::sort(names.begin(), names.end(), string_less);
    return names;
}

void all_examples(const char *spec, common::vector<Example> *out)
{
    common::vector<char *> dirs;
    collect_dirs(spec, &dirs);
    std::sort(dirs.begin(), dirs.end(), string_less);
    size_t spec_length = strlen(spec);
    common::vector<char *> stables;
    common::vector<common::vector<char *>> priors;
    for (int di = 0; di < std::ssize(dirs); di++) {
        common::vector<char *> names = files_of(dirs[di]);
        for (int fi = 0; fi < std::ssize(names); fi++) {
            const char *f = names[fi];
            if (!ends_with(f, ".md") || !strcmp(f, "README.md") ||
                !strcmp(f, "grammar-index.md"))
                continue;
            char *path = vtest_suite::text_format("%s/%s", dirs[di], f);
            const char *rel = path + spec_length + 1;
            const char *slash = strchr(rel, '/');
            char *clause = nullptr;
            if (slash)
                clause = dup_n(rel, static_cast<size_t>(slash - rel));
            else
                clause = vtest_suite::text_dup(rel);
            size_t length = 0;
            char *text = vtest_suite::file_text(path, &length);
            if (!text)
                continue;
            char *stable = dup_n(f, strlen(f) - 3);
            int k = 0;
            size_t scan = 0;
            char *last_para = vtest_suite::text_dup("0");
            for (size_t i = 0; i < length;) {
                if (strncmp(text + i, "[*Example", 9)) {
                    i++;
                    continue;
                }
                const char *q = text + i + 9;
                char *number = vtest_suite::text_dup("");
                bool ok = true;
                if (*q == ' ') {
                    const char *d = q + 1;
                    if (*d >= '0' && *d <= '9') {
                        while (*d >= '0' && *d <= '9')
                            d++;
                        number = dup_n(q, static_cast<size_t>(d - q));
                        q = d;
                    } else {
                        ok = false;
                    }
                }
                if (!ok || q[0] != '*' || q[1] != ':') {
                    i++;
                    continue;
                }
                const char *body = q + 2;
                const char *end = strstr(body, "\xe2\x80\x94 *end example*]");
                if (!end) {
                    i++;
                    continue;
                }
                size_t start = i;
                i = static_cast<size_t>(end - text) + 18;
                /* the code blocks of the example */
                common::vector<char *> blocks;
                for (const char *p = body; p < end;) {
                    const char *open = strstr(p, "```cpp\n");
                    if (!open || open >= end)
                        break;
                    const char *code = open + 7;
                    const char *close = strstr(code, "```");
                    if (!close)
                        break;
                    blocks.push_back(
                        dup_n(code, static_cast<size_t>(close - code)));
                    p = close + 3;
                }
                if (blocks.empty())
                    continue;
                k++;
                /* the last paragraph number before the example */
                for (size_t s = scan; s < start; s++) {
                    if ((s == 0 || text[s - 1] == '\n') && text[s] == '*' &&
                        text[s + 1] == '*' && text[s + 2] >= '0' &&
                        text[s + 2] <= '9') {
                        size_t d = s + 2;
                        while (text[d] >= '0' && text[d] <= '9')
                            d++;
                        if (text[d] == '*' && text[d + 1] == '*' &&
                            d + 2 <= start)
                            last_para = dup_n(text + s + 2, d - s - 2);
                    }
                }
                scan = start;
                char *joined = vtest_suite::text_dup("");
                for (int b = 0; b < std::ssize(blocks); b++) {
                    size_t bl = strlen(blocks[b]);
                    while (bl && blocks[b][bl - 1] == '\n')
                        bl--;
                    joined = concat(
                        joined, vtest_suite::text_format(
                                    "%.*s\n", static_cast<int>(bl), blocks[b]));
                }
                Example &e = out->emplace_back();
                e.clause = clause;
                e.stable = stable;
                e.k = k;
                e.label = vtest_suite::text_format("Example%s", number);
                e.para = last_para;
                e.code = elide(joined);
                int slot = -1;
                for (int s = 0; s < std::ssize(stables); s++)
                    if (!strcmp(stables[s], stable))
                        slot = s;
                if (slot < 0) {
                    stables.push_back(stable);
                    priors.emplace_back();
                    slot = static_cast<int>(stables.size()) - 1;
                }
                /* (its own: priors[slot] moves when it grows) */
                for (char *before : priors[slot])
                    e.earlier.push_back(before);
                priors[slot].push_back(e.code);
            }
        }
    }
}

struct Row {
    char *file = nullptr;
    char *rule = nullptr;
    int first_line = 0;
    bool used = false;
};

int run_spec_examples(Context &c)
{
    const char *draft = "n4861";
    char *spec_override = nullptr;
    for (int i = 0; i < std::ssize(c.files); i++) {
        if (!strcmp(c.files[i], "--draft") && i + 1 < std::ssize(c.files))
            draft = c.files[++i];
        else if (!strcmp(c.files[i], "--spec") && i + 1 < std::ssize(c.files))
            spec_override = c.files[++i];
    }
    if (c.check) {
        c.print("gen-spec-examples: --check chooses wrappings with clang: run "
                "src/tools/gen-spec-examples.py --check");
        return 1;
    }
    const char *env = getenv("VCC_SPEC");
    char *spec_dir = nullptr;
    if (env && *env)
        spec_dir = vtest_suite::text_dup(env);
    else
        spec_dir = vtest_suite::text_format("%s/work/spec", c.root);
    char *spec = nullptr;
    if (spec_override)
        spec = spec_override;
    else if (!strcmp(draft, "n4861"))
        spec = vtest_suite::text_format("%s/cxx-spec", spec_dir);
    else
        spec = vtest_suite::text_format("%s/cxx-spec-%s", spec_dir, draft);
    struct stat st = {};
    if (stat(spec, &st) != 0 || !S_ISDIR(st.st_mode)) {
        c.print("no %s: src/scripts/fetch-testsuites.sh spec", spec);
        return 1;
    }
    const char *std = "c++20";
    if (!strcmp(draft, "n4950"))
        std = "c++23";
    else if (!strcmp(draft, "n4659"))
        std = "c++17";
    else if (!strcmp(draft, "n4140"))
        std = "c++14";
    char *manifest = vtest_suite::text_format(
        "%s/src/test/cxx/spec/%s/manifest.tsv", c.root, draft);
    char *out_dir =
        vtest_suite::text_format("%s/conformance-examples/%s", spec_dir, draft);
    size_t length = 0;
    char *text = vtest_suite::file_text(manifest, &length);
    if (!text) {
        c.print("cannot read %s", manifest);
        return 1;
    }
    common::vector<Row> rows;
    for (const char *p = text; *p;) {
        const char *e = strchr(p, '\n');
        size_t n = strlen(p);
        if (e)
            n = static_cast<size_t>(e - p);
        if (*p != '#' && n) {
            char *line = dup_n(p, n);
            common::vector<char *> fields;
            for (char *rest = line, *f = nullptr; (f = strsep(&rest, "\t"));)
                fields.push_back(f);
            if (std::ssize(fields) >= 5) {
                Row &r = rows.emplace_back();
                r.file = fields[0];
                r.rule = fields[3];
                r.first_line = atoi(fields[4]);
            }
        }
        if (!e)
            break;
        p = e + 1;
    }
    common::vector<Example> examples;
    all_examples(spec, &examples);
    int made = 0;
    for (int i = 0; i < std::ssize(examples); i++) {
        Example &e = examples[i];
        char *rel =
            vtest_suite::text_format("%s/%s.%d.cpp", e.clause, e.stable, e.k);
        Row *row = nullptr;
        for (int r = 0; r < std::ssize(rows); r++)
            if (!rows[r].used && !strcmp(rows[r].file, rel))
                row = &rows[r];
        if (!row)
            continue;
        row->used = true;
        common::vector<Candidate> list =
            candidates(c, e.clause, e.stable, e.k, e.code, e.earlier);
        Candidate *chosen = nullptr;
        for (int k = 0; k < std::ssize(list) && !chosen; k++)
            if (!strcmp(list[k].name, row->rule))
                chosen = &list[k];
        if (!chosen) {
            c.print("%s: rule %s no longer applies: rerun "
                    "src/tools/gen-spec-examples.py",
                    rel, row->rule);
            return 1;
        }
        char *head = vtest_suite::text_format(
            "// [%s]/%s %s, %s: generated by src/tools/gen-spec-examples.py, "
            "do not edit\n// spec-rule: %s\n// "
            "spec-std: %s\n",
            e.stable, e.para, e.label, draft, row->rule, std);
        if (count_lines(head) + count_lines(chosen->prefix) + 1 !=
            row->first_line) {
            c.print(
                "%s: the example moved: rerun src/tools/gen-spec-examples.py",
                rel);
            return 1;
        }
        char *target = vtest_suite::text_format("%s/%s", out_dir, rel);
        char *dir = vtest_suite::text_dup(target);
        *strrchr(dir, '/') = 0;
        for (char *p = dir + 1; *p; p++) {
            if (*p == '/') {
                *p = 0;
                mkdir(dir, 0777);
                *p = '/';
            }
        }
        mkdir(dir, 0777);
        FILE *f = fopen(target, "w");
        if (!f)
            return 2;
        fputs(head, f);
        fputs(chosen->prefix, f);
        fputs(e.code, f);
        fputs(chosen->suffix, f);
        fclose(f);
        made++;
    }
    int left = 0;
    const char *first_left = nullptr;
    for (int r = 0; r < std::ssize(rows); r++) {
        if (!rows[r].used) {
            left++;
            if (!first_left)
                first_left = rows[r].file;
        }
    }
    if (left) {
        c.print("%d manifest rows have no example in %s (e.g. %s): rerun "
                "src/tools/gen-spec-examples.py",
                left, spec, first_left);
        return 1;
    }
    c.print("gen-spec-examples: %d files -> %s", made, out_dir);
    return 0;
}

Check gen_spec_examples = {.name = "gen-spec-examples",
                           .about = "work/spec/conformance-examples: the "
                                    "standard's examples, from the manifest",
                           .run = run_spec_examples,
                           .in_all = false};
CheckRegistration gen_spec_examples_registration(&gen_spec_examples);

} // namespace

} // namespace vtest_check
