/*
 * vtest --check cxx-layering: the C++ front end's parse and sema halves stay apart.
 *
 * Semantic analysis is in src/frontend/cplusplus/sema/; parser/ and the phases before it
 * (lexer/, preprocessor/, intro/) may not include its headers (frontend/cplusplus/sema.h,
 * frontend/cplusplus/sema/ headers).  A parser file that needs an answer only analysis has asks
 * through a VPRIV function declared in cplusplus-internal.h.  The unit layer (emit/) and the
 * ABI's data (abi/) never include the old C-AST lowering (lower/): they are what remains when
 * it is deleted.  The rewritten analysis (sema2/) uses nothing of the
 * old one: it includes none of its headers either (doc/PLAN-sema2.md).  Inside sema2, its
 * directories are layers (doc/PLAN-sema2.md, "Layers"): syntax/ and model/ at the bottom, then
 * storage/, context/, and rules/ and lower/ apart from each other; sema2.cpp at the top is the
 * only file that names both.  DeclarationRules, which most rules construct, holds the context
 * alone and is defined in rules/declaration/ (doc/PLAN-sema2-declarations.md, D7).
 */
#include <array>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 4> parser_directories = {
    "parser", "intro", "lexer", "preprocessor"};
constexpr std::array<const char *, 2> keep_apart = {"emit", "abi"};
constexpr std::array<const char *, 3> suffixes = {".cpp", ".h", ".inc"};
constexpr const char *frontend = "src/frontend/cplusplus/";
constexpr const char *sema2_root = "src/frontend/cplusplus/sema2/";

/* sema2's layers: no file of `from` includes a file of `to` */
struct Sema2Layering {
    const char *from;
    const char *to;
    const char *why;
};
constexpr std::array<Sema2Layering, 18> sema2_layering = {{
    {.from = "syntax", .to = "model", .why = "the grammar views know no model"},
    {.from = "syntax",
     .to = "storage",
     .why = "the grammar views know no model"},
    {.from = "syntax",
     .to = "context",
     .why = "the grammar views know no model"},
    {.from = "syntax", .to = "rules", .why = "the grammar views know no model"},
    {.from = "syntax", .to = "lower", .why = "the grammar views know no model"},
    {.from = "model",
     .to = "storage",
     .why = "a handle's header names no record"},
    {.from = "model",
     .to = "context",
     .why = "the model is below what builds it"},
    {.from = "model",
     .to = "rules",
     .why = "the model is below what builds it"},
    {.from = "model",
     .to = "lower",
     .why = "the model is below what consumes it"},
    {.from = "storage",
     .to = "context",
     .why = "storage is below what builds in it"},
    {.from = "storage",
     .to = "rules",
     .why = "storage is below what builds in it"},
    {.from = "storage",
     .to = "lower",
     .why = "storage is below what consumes it"},
    {.from = "context",
     .to = "rules",
     .why = "a rule asks the context, not the reverse"},
    {.from = "context", .to = "lower", .why = "the context does not lower"},
    {.from = "rules",
     .to = "storage",
     .why = "a rule sees the context and the model, never storage"},
    {.from = "rules",
     .to = "lower",
     .why =
         "rules and lowering know nothing of each other: sema2.cpp joins them"},
    {.from = "lower",
     .to = "rules",
     .why =
         "rules and lowering know nothing of each other: sema2.cpp joins them"},
    {.from = "lower",
     .to = "syntax",
     .why = "lowering reads the model, not the syntax"},
}};

/* sema2's records with one writer (doc/STYLE-sema.md, "Give each decision an
   owner"): the text that writes the field appears in the owner alone (a
   file, or every file under a directory ending in '/') */
struct Sema2Writer {
    const char *writes;
    const char *owner;
    const char *why;
};
constexpr std::array<Sema2Writer, 19> sema2_writers = {{
    {.writes = "cc::RawRelocation",
     .owner = "lower/back-end.",
     .why = "lowering stores addresses in ObjectData; the C unit's record is "
            "the back end's"},
    {.writes = "mutable_record(context)",
     .owner = "context/",
     .why = "an entity's record is changed by its mutations, in context/"},
    {.writes = "get_record(",
     .owner = "context/",
     .why = "the context's record accessors are its own and its entities'"},
    {.writes = "get_declaration(",
     .owner = "context/",
     .why = "the context's record accessors are its own and its entities'"},
    {.writes = ".instantiation = ",
     .owner = "context/specializations.cpp",
     .why = "a specialization's state changes through Specializations"},
    {.writes = ".explicitly = ",
     .owner = "context/specializations.cpp",
     .why = "explicit specialization and instantiation are Specializations'"},
    {.writes = ".specialization_keys",
     .owner = "storage/specialization-keys.cpp",
     .why = "the specialization index is SpecializationKeys'"},
    {.writes = "record.concept_ = ",
     .owner = "context/template.cpp",
     .why = "a template's records change through Template's mutations"},
    {.writes = "record.instantiation_pattern = ",
     .owner = "context/class.cpp",
     .why = "a class's records change through Class's mutations"},
    {.writes = "record.data_size = ",
     .owner = "context/class.cpp",
     .why = "a class's layout is recorded through Class::record_layout"},
    {.writes = "record.pod_for_layout = ",
     .owner = "context/class.cpp",
     .why = "a class's layout is recorded through Class::record_layout"},
    {.writes = "record.holds_empty = ",
     .owner = "context/class.cpp",
     .why = "a class's layout is recorded through Class::record_layout"},
    {.writes = ".flexible_array = ",
     .owner = "context/class.cpp",
     .why = "a class's records change through Class's mutations"},
    {.writes = "record.bit_shift = ",
     .owner = "context/class.cpp",
     .why = "a member's place is recorded through DataMember::place_bit_field"},
    {.writes = ".vtable_slot = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
    {.writes = ".defaulted = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
    {.writes = ".deleted = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
    {.writes = ".static_member = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
    {.writes = ".constructor = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
}};

/* the text after the opening quote or angle bracket of an `#include` that starts a line
   (leading space allowed), to the end of the line */
struct Include {
    const char *path = nullptr;
    const char *line_end = nullptr;
    char open = 0;
};

bool include_of(const char *line, const char *end, Include *out)
{
    const char *p = skip_space(line, end);
    if (p >= end || *p != '#')
        return false;
    p = skip_space(p + 1, end);
    if (end - p < 7 || memcmp(p, "include", 7))
        return false;
    p = skip_space(p + 7, end);
    if (p >= end || (*p != '"' && *p != '<'))
        return false;
    out->open = *p;
    out->path = p + 1;
    out->line_end = end;
    return true;
}

/* the path as far as one of the closing characters, or -1 when the line has none */
ptrdiff_t path_length(const Include &i, const char *closers)
{
    for (const char *p = i.path; p < i.line_end; p++)
        if (strchr(closers, *p))
            return static_cast<ptrdiff_t>(p - i.path);
    return -1;
}

bool includes_sema(const Include &i)
{
    ptrdiff_t found = path_length(i, "\"");
    if (i.open != '"' || found < 0)
        return false;
    auto length = static_cast<size_t>(found);
    static constexpr const char *own = "frontend/cplusplus/sema";
    size_t own_length = strlen(own);
    if (length >= own_length && !memcmp(i.path, own, own_length)) {
        const char *rest = i.path + own_length;
        size_t rest_length = length - own_length;
        if (word_is(rest, rest_length, ".h"))
            return true;
        if (rest_length >= 1 && rest[0] == '/')
            return true;
    }
    size_t k = 0;
    while (k < length && (i.path[k] == '.' || i.path[k] == '/'))
        k++;
    return length - k >= 5 && !memcmp(i.path + k, "sema/", 5);
}

/* a path component start where `lower/...` or exactly `lower.h` begins */
bool includes_lowering(const Include &i)
{
    ptrdiff_t found = path_length(i, "\">");
    if (found < 0)
        return false;
    auto length = static_cast<size_t>(found);
    for (size_t k = 0; k < length; k++) {
        if (k != 0 && i.path[k - 1] != '/')
            continue;
        size_t rest = length - k;
        if (rest >= 6 && !memcmp(i.path + k, "lower/", 6))
            return true;
        if (word_is(i.path + k, rest, "lower.h"))
            return true;
    }
    return false;
}

/* a sema2 directory's name, NUL terminated */
using Layer = std::array<char, 32>;

/* the sema2 directory a file is in (`rules` of sema2/rules/basic/x.cpp), into `out`; false for a
   file outside sema2 or at its top */
bool sema2_layer_of_file(const char *path, Layer &out)
{
    size_t root = strlen(sema2_root);
    if (strncmp(path, sema2_root, root))
        return false;
    const char *rest = path + root;
    const char *slash = strchr(rest, '/');
    if (!slash || static_cast<size_t>(slash - rest) >= out.size())
        return false;
    memcpy(out.data(), rest, static_cast<size_t>(slash - rest));
    out[static_cast<size_t>(slash - rest)] = 0;
    return true;
}

/* the sema2 directory a quoted include of the file at `path` resolves into, into `out`: a path
   relative to the file's directory, or one from src/include's root (frontend/cplusplus/sema2/...);
   false for one outside sema2's directories */
bool sema2_layer_of_include(const char *path, const Include &inc, Layer &out)
{
    ptrdiff_t found = path_length(inc, "\"");
    if (inc.open != '"' || found < 0)
        return false;
    auto length = static_cast<size_t>(found);
    /* the components of the include's directory, from src/ */
    std::array<char, 512> joined{};
    size_t at = 0;
    static constexpr const char *from_root = "frontend/cplusplus/sema2/";
    size_t root_length = strlen(from_root);
    const char *base = path;
    auto base_length = static_cast<size_t>(strrchr(path, '/') + 1 - path);
    if (length > root_length && !memcmp(inc.path, from_root, root_length)) {
        base = "src/";
        base_length = 4;
    }
    if (base_length + length + 1 > joined.size())
        return false;
    memcpy(joined.data(), base, base_length);
    at = base_length;
    /* each component of the include: `..` drops the last one kept */
    const char *p = inc.path;
    const char *end = inc.path + length;
    while (p < end) {
        const auto *slash = static_cast<const char *>(
            memchr(p, '/', static_cast<size_t>(end - p)));
        const char *stop = end;
        if (slash)
            stop = slash;
        auto n = static_cast<size_t>(stop - p);
        if (n == 2 && p[0] == '.' && p[1] == '.') {
            if (at < 2)
                return false;
            at--;
            while (at > 0 && joined[at - 1] != '/')
                at--;
        } else if (!(n == 1 && p[0] == '.')) {
            memcpy(joined.data() + at, p, n);
            at += n;
            if (stop < end)
                joined[at++] = '/';
        }
        p = stop + 1;
    }
    joined[at] = 0;
    return sema2_layer_of_file(joined.data(), out);
}

bool in_directory(const char *path, const char *directory)
{
    size_t n = strlen(frontend);
    if (strncmp(path, frontend, n))
        return false;
    size_t m = strlen(directory);
    return !strncmp(path + n, directory, m) && path[n + m] == '/';
}

/* the include lines of one file, in order */
struct IncludeLines {
    const char *p;
    const char *end;
    int number = 0;
    explicit IncludeLines(const SourceFile &f) : p(f.text), end(f.text + f.size)
    {
    }
    bool next(Include *inc)
    {
        while (p < end) {
            number++;
            const char *newline = static_cast<const char *>(
                memchr(p, '\n', static_cast<size_t>(end - p)));
            const char *stop = end;
            if (newline)
                stop = newline;
            const char *line = p;
            p = stop + 1;
            if (!newline)
                p = end;
            if (include_of(line, stop, inc))
                return true;
        }
        return false;
    }
};

bool source_suffix(const char *path)
{
    bool found = false;
    for (const char *s : suffixes)
        found = found || ends_with(path, s);
    return found;
}

/* the class that most rules construct, its header and the directory its methods are in */
constexpr const char *shared_class = "DeclarationRules";
constexpr const char *shared_header = "rules/declaration/declarations.h";
constexpr const char *shared_directory = "rules/declaration/";
constexpr const char *shared_state = "Context &context;";

int line_of(const SourceFile &f, const char *at)
{
    int line = 1;
    for (const char *p = f.text; p < at; p++)
        line += static_cast<int>(*p == '\n');
    return line;
}

/* past the comment or access-specifier at `p`, or `p` */
const char *skip_no_member(const char *p)
{
    if (p[0] == '/' && p[1] == '*')
        if (const char *close = strstr(p, "*/"))
            return close + 2;
    static constexpr std::array<const char *, 3> access = {
        "public:", "protected:", "private:"};
    for (const char *word : access)
        if (!strncmp(p, word, strlen(word)))
            return p + strlen(word);
    return p;
}

/* a member-declaration of the class: its text, and what it declares */
struct Member {
    const char *begin = nullptr;
    const char *end = nullptr;
    bool function = false;
    bool type = false;
};

/* the member-declaration at `p`, before the class's closing brace */
bool next_member(const char *p, Member *m)
{
    while (is_space(*p) || skip_no_member(p) != p) {
        if (is_space(*p))
            p++;
        else
            p = skip_no_member(p);
    }
    if (!*p || *p == '}')
        return false;
    *m = {.begin = p};
    static constexpr std::array<const char *, 6> types = {
        "struct ", "class ", "enum ", "using ", "friend ", "static constexpr "};
    for (const char *word : types)
        m->type = m->type || !strncmp(p, word, strlen(word));
    /* (of the parentheses and braces it is in; an initializer's declare no
       function) */
    int depth = 0, angles = 0;
    bool initializer = false;
    while (*p) {
        if (const char *past = skip_no_member(p); past != p && *p == '/') {
            p = past;
            continue;
        }
        char ch = *p++;
        if (depth == 0 && angles == 0 && ch == '(' && !initializer)
            m->function = true;
        if (depth == 0 && (ch == '=' || ch == '{'))
            initializer = true;
        if (ch == '(' || ch == '{')
            depth++;
        else if (ch == ')' || ch == '}')
            depth--;
        else if (ch == '<')
            angles++;
        else if (ch == '>')
            angles--;
        if (depth == 0 && (ch == ';' || (ch == '}' && m->function)))
            break;
    }
    m->end = p;
    return true;
}

/* the state DeclarationRules holds beside the context, reported (-1: the class is not found) */
int shared_fields(Context &c, const SourceFile &f)
{
    const char *body = strstr(f.text, "class DeclarationRules\n{");
    if (!body)
        return -1;
    int fields = 0;
    Member m;
    for (const char *p = strchr(body, '{') + 1; next_member(p, &m); p = m.end) {
        if (m.function || m.type ||
            !strncmp(m.begin, shared_state, strlen(shared_state)))
            continue;
        c.print("%s:%d: `%.*s`: %s holds the context alone: an operation's "
                "state is its own or an argument "
                "(doc/PLAN-sema2-declarations.md)",
                f.path, line_of(f, m.begin), static_cast<int>(m.end - m.begin),
                m.begin, shared_class);
        fields++;
    }
    return fields;
}

/* the methods of DeclarationRules defined in `f`, a file of another directory, reported */
int methods_elsewhere(Context &c, const SourceFile &f)
{
    int methods = 0;
    size_t length = strlen(shared_class);
    for (const char *at = strstr(f.text, shared_class); at;
         at = strstr(at + length, shared_class)) {
        const char *p = at + length;
        if (p[0] != ':' || p[1] != ':' || (at > f.text && is_word(at[-1])))
            continue;
        p = word_end(p + 2, f.text + f.size);
        /* (a definition's first line, or its declarator's, is not indented) */
        const char *line = at;
        while (line > f.text && line[-1] != '\n')
            line--;
        if (*p != '(' || is_space(*line))
            continue;
        c.print("%s:%d: defines a method of %s, whose are in %s "
                "(doc/PLAN-sema2-declarations.md)",
                f.path, line_of(f, at), shared_class, shared_directory);
        methods++;
    }
    return methods;
}

int run_layering(Context &c)
{
    int parser_files = 0, sema_includes = 0, apart_files = 0, lowered = 0;
    for (const char *top : keep_apart) {
        bool exists = false;
        for (int i = 0; i < c.tree.n && !exists; i++)
            exists = in_directory(c.tree[i].path, top);
        if (!exists) {
            c.print("cxx-layering: %s%s is not a directory: the check would "
                    "pass on an empty scan",
                    frontend, top);
            return 1;
        }
    }
    for (const char *top : parser_directories) {
        for (int i = 0; i < c.tree.n; i++) {
            const SourceFile &f = c.tree[i];
            if (!source_suffix(f.path) || !in_directory(f.path, top))
                continue;
            parser_files++;
            Include inc;
            IncludeLines lines(f);
            while (lines.next(&inc)) {
                if (!includes_sema(inc))
                    continue;
                c.print("%s:%d: a parser file includes semantic analysis "
                        "(move the code to sema/, or ask through "
                        "cplusplus-internal.h)",
                        f.path, lines.number);
                sema_includes++;
            }
        }
    }
    for (const char *top : keep_apart) {
        for (int i = 0; i < c.tree.n; i++) {
            const SourceFile &f = c.tree[i];
            if (!source_suffix(f.path) || !in_directory(f.path, top))
                continue;
            apart_files++;
            Include inc;
            IncludeLines lines(f);
            while (lines.next(&inc)) {
                if (!includes_lowering(inc))
                    continue;
                c.print("%s:%d: includes the C-AST lowering (lower/), which is "
                        "deleted at U6",
                        f.path, lines.number);
                lowered++;
            }
        }
    }
    int sema2_files = 0, sema2_includes = 0;
    for (int i = 0; i < c.tree.n; i++) {
        const SourceFile &f = c.tree[i];
        if (!source_suffix(f.path) || !in_directory(f.path, "sema2"))
            continue;
        sema2_files++;
        Include inc;
        IncludeLines lines(f);
        while (lines.next(&inc)) {
            if (!includes_sema(inc))
                continue;
            c.print("%s:%d: sema2 includes the old analysis (it uses none of "
                    "it: doc/PLAN-sema2.md)",
                    f.path, lines.number);
            sema2_includes++;
        }
    }
    int across = 0;
    for (int i = 0; i < c.tree.n; i++) {
        const SourceFile &f = c.tree[i];
        Layer layer{};
        if (!source_suffix(f.path) || !sema2_layer_of_file(f.path, layer))
            continue;
        Include inc;
        IncludeLines lines(f);
        while (lines.next(&inc)) {
            Layer target{};
            if (!sema2_layer_of_include(f.path, inc, target))
                continue;
            for (const Sema2Layering &rule : sema2_layering)
                if (!strcmp(layer.data(), rule.from) &&
                    !strcmp(target.data(), rule.to)) {
                    c.print("%s:%d: sema2's %s/ includes %s/: %s "
                            "(doc/PLAN-sema2.md, \"Layers\")",
                            f.path, lines.number, layer.data(), target.data(),
                            rule.why);
                    across++;
                }
        }
    }
    int written = 0;
    size_t root = strlen(sema2_root);
    for (int i = 0; i < c.tree.n; i++) {
        const SourceFile &f = c.tree[i];
        if (!source_suffix(f.path) || strncmp(f.path, sema2_root, root))
            continue;
        for (const Sema2Writer &rule : sema2_writers) {
            if (!strncmp(f.path + root, rule.owner, strlen(rule.owner)))
                continue;
            const char *at = strstr(f.text, rule.writes);
            if (!at)
                continue;
            c.print("%s:%d: writes `%s` outside %s: %s (doc/STYLE-sema.md)",
                    f.path, line_of(f, at), rule.writes, rule.owner, rule.why);
            written++;
        }
    }
    int fields = -1, methods = 0;
    for (int i = 0; i < c.tree.n; i++) {
        const SourceFile &f = c.tree[i];
        if (!source_suffix(f.path) || strncmp(f.path, sema2_root, root))
            continue;
        if (!strcmp(f.path + root, shared_header))
            fields = shared_fields(c, f);
        if (strncmp(f.path + root, shared_directory, strlen(shared_directory)))
            methods += methods_elsewhere(c, f);
    }
    if (fields < 0) {
        c.print("cxx-layering: no class %s in %s%s: the check would pass on "
                "an empty scan",
                shared_class, sema2_root, shared_header);
        return 1;
    }
    c.print(
        "cxx-layering: %d parser files, %d include(s) of sema; %d emit/abi "
        "files, %d include(s) of lower/; %d sema2 files, %d include(s) of "
        "sema, %d across its layers, %d record(s) written past their owner, "
        "%d field(s) and %d method(s) of DeclarationRules out of place",
        parser_files, sema_includes, apart_files, lowered, sema2_files,
        sema2_includes, across, written, fields, methods);
    if (sema_includes || lowered || sema2_includes || across || written ||
        fields || methods)
        return 1;
    return 0;
}

Check layering = {
    .name = "cxx-layering",
    .about =
        "no parser or sema2 file includes sema; emit/ and abi/ do not include "
        "lower/; sema2's directories include only those below them; sema2's "
        "owned records are written by their owner alone; DeclarationRules "
        "holds the context alone",
    .run = run_layering};
CheckRegistration layering_registration(&layering);

} // namespace

} // namespace vtest_check
