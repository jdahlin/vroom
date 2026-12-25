/*
 * vtest --check cxx-record-writers: sema2's owned records are written by their owner alone
 * (doc/STYLE-sema.md), and DeclarationRules, which most rules construct, holds the context
 * alone and is defined in rules/declaration/ (doc/PLAN-sema2-declarations.md, D7).  Which directory of sema2 may include which is vtest --check layering's.
 */
#include <array>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 3> suffixes = {".cpp", ".h", ".inc"};
constexpr const char *sema2_root = "src/frontend/cplusplus/sema2/";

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

int run_record_writers(Context &c)
{
    int files = 0;
    int written = 0;
    int fields = -1;
    int methods = 0;
    size_t root = strlen(sema2_root);
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        if (!source_suffix(f.path) || strncmp(f.path, sema2_root, root))
            continue;
        files++;
        if (!strcmp(f.path + root, shared_header))
            fields = shared_fields(c, f);
        if (strncmp(f.path + root, shared_directory, strlen(shared_directory)))
            methods += methods_elsewhere(c, f);
        for (const Sema2Writer &rule : sema2_writers) {
            if (!strncmp(f.path + root, rule.owner, strlen(rule.owner)))
                continue;
            const char *at = strstr(f.text, rule.writes);
            if (!at)
                continue;
            int line = 1;
            for (const char *p = f.text; p < at; p++)
                line += static_cast<int>(*p == '\n');
            c.print("%s:%d: writes `%s` outside %s: %s (doc/STYLE-sema.md)",
                    f.path, line, rule.writes, rule.owner, rule.why);
            written++;
        }
    }
    if (fields < 0) {
        c.print("cxx-record-writers: no class %s in %s%s: the check would "
                "pass on an empty scan",
                shared_class, sema2_root, shared_header);
        return 1;
    }
    c.print("cxx-record-writers: %d files of sema2, %d record(s) written past "
            "their owner, %d field(s) and %d method(s) of DeclarationRules "
            "out of place",
            files, written, fields, methods);
    return verdict(written || fields || methods);
}

Check record_writers = {
    .name = "cxx-record-writers",
    .about = "sema2's owned records are written by their owner alone; "
             "DeclarationRules holds the context alone",
    .run = run_record_writers};
CheckRegistration record_writers_registration(&record_writers);

} // namespace

} // namespace vtest_check
