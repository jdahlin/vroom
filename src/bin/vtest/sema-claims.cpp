// The cxx-sema suite's claim checks (sema-claims.h).
//
// v++ claims a type for each declared name (declaration-claims) and each expression (type-claims) in a small
// grammar that names no class or enumeration (type-claims.h): fundamental types and
//   ::vcc_claim::pointer_to<T>, lvalue_reference_to<T>, rvalue_reference_to<T>, const_<T>, volatile_<T>,
//   restrict_<T>, array_of<T, (N)>, array_of_unknown_bound<T>, function<R(P, ...) QUALIFIERS>.
// Clang's side is its canonical type, which clang_getCanonicalType resolved (typedefs, aliases, scopes) when the
// snapshot was taken.  The comparison is on text, made equal by one normalisation, and sound because the claim
// grammar has no names that can be spelled two ways:
//   1. the claim is parsed and printed the way clang prints a canonical type (declarators inside out, `*const`,
//      `int (*)(int)`, `int (&)[3]`, `const int[3]` for a const array);
//   2. a fundamental type's name is clang's (decltype(nullptr) is std::nullptr_t);
//   3. both sides lose every space that is not between two identifier characters.
// Nothing is a prefix, a suffix or a last component of a name: a claim that is not the same type after these
// steps is a failure, and a mismatch the steps cannot reconcile goes in clang-failures.txt as it is.
// The value category is the claim's outermost reference (decltype((E)): T& lvalue, T&& xvalue, T prvalue), and
// the constant a claim says is compared as a number (a decimal; a float by its value).
#include "sema-claims.h"
#include "port/fd.h"
#include "check.h"
#include <array>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

constexpr int cv_const = 1, cv_volatile = 2, cv_restrict = 4;

struct TypeNode {
    enum class Kind { Basic, Pointer, Lvalue, Rvalue, Array, Function };
    Kind kind = Kind::Basic;
    const char *name = nullptr; /* Basic */
    int child = -1;             /* the operand, the element, the return type */
    long long bound = -1;       /* Array: -1 for an unknown bound */
    common::vector<int> params;
    bool variadic = false;
    const char *qualifiers = ""; /* Function: " const", " &", " noexcept"... */
    int cv = 0;
};

struct ParsedType {
    common::vector<TypeNode> nodes;
    int root = -1;
    const char *p = nullptr;
    bool ok = true;
};

const char *const claim_scope = "::vcc_claim::";

void skip_spaces(ParsedType *t)
{
    while (*t->p == ' ')
        t->p++;
}

bool accept(ParsedType *t, const char *text)
{
    size_t n = strlen(text);
    skip_spaces(t);
    if (strncmp(t->p, text, n))
        return false;
    t->p += n;
    return true;
}

int node_add(ParsedType *t, TypeNode::Kind kind)
{
    TypeNode &n = t->nodes.emplace_back();
    n.kind = kind;
    return static_cast<int>(t->nodes.size()) - 1;
}

int parse_type(ParsedType *t);

/* const, volatile, restrict on an array are on its elements */
void cv_apply(ParsedType *t, int i, int cv)
{
    while (t->nodes[i].kind == TypeNode::Kind::Array)
        i = t->nodes[i].child;
    t->nodes[i].cv |= cv;
}

int parse_wrapper(ParsedType *t, TypeNode::Kind kind)
{
    int operand = parse_type(t);
    if (!accept(t, ">")) {
        t->ok = false;
        return -1;
    }
    int i = node_add(t, kind);
    t->nodes[i].child = operand;
    return i;
}

int parse_function(ParsedType *t)
{
    int result = parse_type(t);
    if (!accept(t, "(")) {
        t->ok = false;
        return -1;
    }
    int i = node_add(t, TypeNode::Kind::Function);
    t->nodes[i].child = result;
    skip_spaces(t);
    while (t->ok && *t->p != ')') {
        if (accept(t, "...")) {
            t->nodes[i].variadic = true;
            break;
        }
        int parameter = parse_type(t);
        t->nodes[i].params.push_back(parameter);
        if (!accept(t, ","))
            break;
    }
    if (!accept(t, ")")) {
        t->ok = false;
        return -1;
    }
    const char *begin = t->p;
    while (*t->p && *t->p != '>')
        t->p++;
    t->nodes[i].qualifiers =
        text_format("%.*s", static_cast<int>(t->p - begin), begin);
    if (!accept(t, ">")) {
        t->ok = false;
        return -1;
    }
    return i;
}

int parse_type(ParsedType *t)
{
    if (!t->ok)
        return -1;
    skip_spaces(t);
    if (!strncmp(t->p, claim_scope, strlen(claim_scope))) {
        t->p += strlen(claim_scope);
        const char *begin = t->p;
        while (*t->p && *t->p != '<')
            t->p++;
        char *name = text_format("%.*s", static_cast<int>(t->p - begin), begin);
        if (*t->p != '<') {
            t->ok = false;
            return -1;
        }
        t->p++;
        if (!strcmp(name, "pointer_to"))
            return parse_wrapper(t, TypeNode::Kind::Pointer);
        if (!strcmp(name, "lvalue_reference_to"))
            return parse_wrapper(t, TypeNode::Kind::Lvalue);
        if (!strcmp(name, "rvalue_reference_to"))
            return parse_wrapper(t, TypeNode::Kind::Rvalue);
        if (!strcmp(name, "function"))
            return parse_function(t);
        if (!strcmp(name, "array_of_unknown_bound")) {
            int i = parse_wrapper(t, TypeNode::Kind::Array);
            return i;
        }
        if (!strcmp(name, "array_of")) {
            int element = parse_type(t);
            if (!accept(t, ",") || !accept(t, "(")) {
                t->ok = false;
                return -1;
            }
            long long bound = strtoll(t->p, const_cast<char **>(&t->p), 10);
            if (!accept(t, ")") || !accept(t, ">")) {
                t->ok = false;
                return -1;
            }
            int i = node_add(t, TypeNode::Kind::Array);
            t->nodes[i].child = element;
            t->nodes[i].bound = bound;
            return i;
        }
        int cv = 0;
        if (!strcmp(name, "const_"))
            cv = cv_const;
        else if (!strcmp(name, "volatile_"))
            cv = cv_volatile;
        else if (!strcmp(name, "restrict_"))
            cv = cv_restrict;
        else {
            t->ok = false;
            return -1;
        }
        int operand = parse_type(t);
        if (!accept(t, ">") || operand < 0) {
            t->ok = false;
            return -1;
        }
        cv_apply(t, operand, cv);
        return operand;
    }
    const char *begin = t->p;
    if (!strncmp(t->p, "decltype(nullptr)", 17))
        t->p += 17;
    else
        while (*t->p && *t->p != ',' && *t->p != '>' && *t->p != '(' &&
               *t->p != ')')
            t->p++;
    auto n = static_cast<size_t>(t->p - begin);
    while (n > 0 && begin[n - 1] == ' ')
        n--;
    if (!n) {
        t->ok = false;
        return -1;
    }
    int i = node_add(t, TypeNode::Kind::Basic);
    t->nodes[i].name = text_format("%.*s", static_cast<int>(n), begin);
    return i;
}

/* an array of unknown bound parses as Array with bound -1: wrapper form has the element as child already */

const char *clang_name(const char *name)
{
    if (!strcmp(name, "decltype(nullptr)"))
        return "std::nullptr_t";
    /* aarch64 Linux's va_list is AAPCS64's struct std::__va_list */
    if (!strcmp(name, "__builtin_va_list"))
        return "std::__va_list";
    return name;
}

char *render(const ParsedType &t, int i, const char *inner);

/* a declarator that starts with * or & needs parentheses before a [] or () */
char *paren(const char *inner)
{
    if (*inner == '*' || *inner == '&')
        return text_format("(%s)", inner);
    return text_dup(inner);
}

char *cv_words(int cv, const char *separator_before,
               const char *separator_after)
{
    char *out = text_dup("");
    if (cv & cv_const)
        out =
            text_format("%s%sconst%s", out, separator_before, separator_after);
    if (cv & cv_volatile)
        out = text_format("%s%svolatile%s", out, separator_before,
                          separator_after);
    if (cv & cv_restrict)
        out = text_format("%s%s__restrict%s", out, separator_before,
                          separator_after);
    return out;
}

char *render(const ParsedType &t, int i, const char *inner)
{
    const TypeNode &n = t.nodes[i];
    switch (n.kind) {
    case TypeNode::Kind::Basic: {
        char *prefix = cv_words(n.cv, "", " ");
        if (*inner)
            return text_format("%s%s %s", prefix, clang_name(n.name), inner);
        return text_format("%s%s", prefix, clang_name(n.name));
    }
    case TypeNode::Kind::Pointer:
        return render(t, n.child,
                      text_format("*%s%s", cv_words(n.cv, " ", ""), inner));
    case TypeNode::Kind::Lvalue:
        return render(t, n.child, text_format("&%s", inner));
    case TypeNode::Kind::Rvalue:
        return render(t, n.child, text_format("&&%s", inner));
    case TypeNode::Kind::Array: {
        char *bound = text_dup("");
        if (n.bound >= 0)
            bound = text_format("%lld", n.bound);
        return render(t, n.child, text_format("%s[%s]", paren(inner), bound));
    }
    case TypeNode::Kind::Function: {
        char *params = text_dup("");
        for (int k = 0; k < std::ssize(n.params); k++) {
            char *one = render(t, n.params[k], "");
            if (k)
                params = text_format("%s, %s", params, one);
            else
                params = one;
        }
        if (n.variadic) {
            if (!n.params.empty())
                params = text_format("%s, ...", params);
            else
                params = text_dup("...");
        }
        return render(
            t, n.child,
            text_format("%s(%s)%s", paren(inner), params, n.qualifiers));
    }
    }
    return text_dup("");
}

bool ident_char(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') || c == '_';
}

/* the text without the spaces that are not between two identifier characters */
char *squash(const char *text)
{
    size_t n = strlen(text);
    auto *out = static_cast<char *>(malloc(n + 1));
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (text[i] == ' ') {
            if (k && i + 1 < n && ident_char(out[k - 1]) &&
                ident_char(text[i + 1]) && out[k - 1] != ' ')
                out[k++] = ' ';
            continue;
        }
        out[k++] = text[i];
    }
    out[k] = 0;
    return out;
}

/* one of the claim kinds: the claim parsed whole, else null */
bool parse_claim(const char *claim, ParsedType *t)
{
    t->p = claim;
    t->root = parse_type(t);
    skip_spaces(t);
    return t->ok && t->root >= 0 && !*t->p;
}

/* ---- the records */

struct Record {
    char kind = 0;       /* 'D' or 'E' */
    char *key = nullptr; /* ROW:COL or BEGIN-END */
    std::array<char *, 4>
        f{}; /* the fields after the key: D type; E category type value */
    size_t fields = 0;
};

struct Block {
    char *rel = nullptr;
    char *opts = nullptr;
    int first = 0, count = 0;
    bool failed = false; /* !libclang or !json */
};

common::vector<Record> records;
common::vector<Block> blocks;

int compare_names(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

bool file_read(const char *path)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    if (!text)
        return false;
    for (char *line = text; line && *line;) {
        char *eol = strchr(line, '\n');
        char *next = nullptr;
        if (eol) {
            *eol = 0;
            next = eol + 1;
        }
        if (*line != '#' && *line) {
            if (line[0] == '@' && line[1] == '\t') {
                Block &b = blocks.emplace_back();
                b.rel = line + 2;
                char *tab = strchr(b.rel, '\t');
                if (!tab)
                    return false;
                *tab = 0;
                b.opts = tab + 1;
                b.first = static_cast<int>(records.size());
            } else if (blocks.empty()) {
                return false;
            } else if (line[0] == '!') {
                blocks.back().failed = true;
            } else {
                Record &r = records.emplace_back();
                r.kind = line[0];
                char *rest = strchr(line, '\t');
                if (!rest)
                    return false;
                r.key = rest + 1;
                *rest = 0;
                for (char *field = r.key; field;) {
                    char *tab = strchr(field, '\t');
                    if (tab)
                        *tab = 0;
                    if (field != r.key) {
                        if (r.fields < 4)
                            r.f[r.fields++] = field;
                    }
                    if (!tab)
                        break;
                    field = tab + 1;
                }
                blocks.back().count++;
            }
        }
        line = next;
    }
    return true;
}

const Block *block_find(const char *rel, const char *opts)
{
    for (int i = 0; i < std::ssize(blocks); i++)
        if (!strcmp(blocks[i].rel, rel) && !strcmp(blocks[i].opts, opts))
            return &blocks[i];
    return nullptr;
}

const Record *record_find(const Block &b, char kind, const char *key)
{
    for (int i = b.first; i < b.first + b.count; i++)
        if (records[i].kind == kind && !strcmp(records[i].key, key))
            return &records[i];
    return nullptr;
}

std::array<char *, 8> fields_split(char *line, size_t *count)
{
    std::array<char *, 8> f = {};
    size_t k = 0;
    for (char *rest = line; rest && k < f.size();) {
        f[k++] = rest;
        char *tab = strchr(rest, '\t');
        rest = nullptr;
        if (tab) {
            *tab = 0;
            rest = tab + 1;
        }
    }
    *count = k;
    return f;
}

/* "L:C" or "L:C-L:C": the lines it covers */
void lines_of(const char *place, int *first, int *last)
{
    *first = atoi(place);
    *last = *first;
    const char *dash = strchr(place, '-');
    if (dash)
        *last = atoi(dash + 1);
}

bool has_line(const common::vector<int> &lines, int first, int last)
{
    for (int i = 0; i < std::ssize(lines); i++)
        if (lines[i] >= first && lines[i] <= last)
            return true;
    return false;
}

/* a type clang has no canonical spelling of, or one that depends on a template parameter: decltype((E)) of
   such an expression is no type (a bound member function, an overload set, a builtin) or no type yet */
bool depends(const char *type)
{
    return *type == '<' || strstr(type, "type-parameter") ||
           strstr(type, "<dependent type>") || strstr(type, "auto") ||
           strstr(type, "decltype(") || strstr(type, "(lambda") ||
           strstr(type, "(unnamed") || strstr(type, "(anonymous");
}

void failure_push(common::vector<ClaimFailure> *out, const char *kind,
                  char *text)
{
    ClaimFailure &f = out->emplace_back();
    f.kind = kind;
    f.text = text;
}

/* the claim's value as a decimal (an integer) or as a float, from v++'s literal */
struct Value {
    bool is_float = false;
    char *decimal = nullptr;
    double number = 0;
};

Value value_of_claim(const char *v)
{
    Value r;
    if (strchr(v, 'p') && strstr(v, "0x")) {
        r.is_float = true;
        r.number = strtod(v, nullptr);
        return r;
    }
    /* 123ULL, (-123LL), (-9223372036854775807LL - 1) */
    if (strstr(v, "LL - 1)")) {
        r.decimal = text_dup("-9223372036854775808");
        return r;
    }
    const char *sign = "";
    if (strchr(v, '-'))
        sign = "-";
    const char *digits = v;
    while (*digits && (*digits < '0' || *digits > '9'))
        digits++;
    size_t n = 0;
    while (digits[n] >= '0' && digits[n] <= '9')
        n++;
    r.decimal = text_format("%s%.*s", sign, static_cast<int>(n), digits);
    return r;
}

} // namespace

bool claims_load(const char *dir)
{
    port::DirList entries(dir);
    if (!entries)
        return false;
    common::vector<char *> names;
    while (const char *name = entries.next())
        if (!strncmp(name, "clang-types-", 12))
            names.push_back(text_dup(name));
    qsort(names.data(), names.size(), sizeof(char *), compare_names);
    for (int i = 0; i < std::ssize(names); i++)
        if (!file_read(text_format("%s/%s", dir, names[i])))
            return false;
    return !blocks.empty();
}

static void declarations_check(const Block &b, const char *name,
                               const char *declarations,
                               const common::vector<int> &error_lines,
                               common::vector<ClaimFailure> *out,
                               ClaimCounts *counts)
{
    for (const char *line = declarations; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        char *copy = text_format("%.*s", static_cast<int>(n), line);
        line = next;
        size_t k = 0;
        std::array<char *, 8> f = fields_split(copy, &k);
        if (k != 7)
            continue;
        const char *file = f[0];
        if (!strncmp(file, "./", 2))
            file += 2;
        if (strcmp(file, name))
            continue;
        int first = 0, last = 0;
        lines_of(f[1], &first, &last);
        if (has_line(error_lines, first, last)) {
            counts->unchecked++;
            continue;
        }
        const Record *r = record_find(b, 'D', f[6]);
        if (!r) {
            counts->unrecorded++;
            failure_push(out, "unrecorded",
                         text_format("declaration at %s: no clang record "
                                     "(vtest --snapshot cxx-sema)",
                                     f[6]));
            continue;
        }
        if (r->fields < 1 || !strcmp(r->f[0], "-") || depends(r->f[0])) {
            counts->unchecked++;
            continue;
        }
        ParsedType t;
        if (!parse_claim(f[5], &t)) {
            counts->refuted++;
            failure_push(out, "claims",
                         text_format("the declaration at %s: `%s` has a claim "
                                     "this reader cannot parse: %s",
                                     f[6], f[4], f[5]));
            continue;
        }
        bool unknown_bound = false;
        size_t kind_length = strlen(f[3]);
        if (kind_length > 2 && !strcmp(f[3] + kind_length - 2, "[]"))
            unknown_bound = true;
        char *ours = render(t, t.root, "");
        const char *theirs = r->f[0];
        if (unknown_bound) {
            /* the bound an initializer or an earlier declaration gave is no part of what the declarator says: the
               first extent of the printed type is the outermost array's */
            const char *open = strchr(theirs, '[');
            const char *close = nullptr;
            if (open)
                close = strchr(open, ']');
            if (!open || !close) {
                counts->refuted++;
                failure_push(out, "claims",
                             text_format("the declaration at %s: `%s` is no "
                                         "`%s`, clang `%s`",
                                         f[6], f[4], ours, theirs));
                continue;
            }
            theirs = text_format("%.*s[]%s", static_cast<int>(open - theirs),
                                 theirs, close + 1);
        }
        char *a = squash(ours), *c = squash(theirs);
        if (!strcmp(a, c)) {
            counts->verified++;
        } else {
            counts->refuted++;
            failure_push(out, "claims",
                         text_format("the declaration at %s: `%s` is no `%s`, "
                                     "clang `%s`",
                                     f[6], f[4], ours, theirs));
        }
        free(a);
        free(c);
    }
}

static void expressions_check(const Block &b, const char *name,
                              const char *types,
                              const common::vector<int> &error_lines,
                              common::vector<ClaimFailure> *out,
                              ClaimCounts *counts)
{
    for (const char *line = types; line && *line;) {
        const char *eol = strchr(line, '\n');
        size_t n = strlen(line);
        const char *next = nullptr;
        if (eol) {
            n = static_cast<size_t>(eol - line);
            next = eol + 1;
        }
        char *copy = text_format("%.*s", static_cast<int>(n), line);
        line = next;
        size_t k = 0;
        std::array<char *, 8> f = fields_split(copy, &k);
        if (k != 5 && k != 6)
            continue;
        const char *file = f[0];
        if (!strncmp(file, "./", 2))
            file += 2;
        if (strcmp(file, name))
            continue;
        int first = 0, last = 0;
        lines_of(f[2], &first, &last);
        if (has_line(error_lines, first, last)) {
            counts->unchecked++;
            continue;
        }
        const Record *r = record_find(b, 'E', f[2]);
        if (!r) {
            counts->unrecorded++;
            failure_push(out, "unrecorded",
                         text_format("expression at %s: no clang record "
                                     "(vtest --snapshot cxx-sema)",
                                     f[2]));
            continue;
        }
        if (r->fields < 2 || !strcmp(r->f[0], "-") || depends(r->f[1])) {
            counts->unchecked++;
            continue;
        }
        const char *place = f[2];
        ParsedType t;
        if (!parse_claim(f[4], &t)) {
            counts->refuted++;
            failure_push(out, "types",
                         text_format("%s: `%s` has a claim this reader cannot "
                                     "parse: %s",
                                     place, f[3], f[4]));
            continue;
        }
        /* decltype((E)) is T& for an lvalue and T&& for an xvalue */
        const char *category = "prvalue";
        int type_root = t.root;
        if (t.nodes[t.root].kind == TypeNode::Kind::Lvalue) {
            category = "lvalue";
            type_root = t.nodes[t.root].child;
        } else if (t.nodes[t.root].kind == TypeNode::Kind::Rvalue) {
            category = "xvalue";
            type_root = t.nodes[t.root].child;
        }
        char *ours = render(t, type_root, "");
        char *a = squash(ours), *c = squash(r->f[1]);
        bool same = !strcmp(a, c);
        free(a);
        free(c);
        /* an expression -ast-dump=json has no node for (an array bound, a template argument) has no recorded
           category: its type is compared alone */
        /* C++98 has no xvalues: clang calls a member of a prvalue a prvalue there */
        bool no_xvalues = b.opts && strstr(b.opts, "++98") &&
                          !strcmp(category, "xvalue") &&
                          !strcmp(r->f[0], "prvalue");
        if (same && !no_xvalues && strcmp(r->f[0], "?") &&
            strcmp(category, r->f[0]))
            same = false;
        if (same) {
            counts->verified++;
        } else {
            counts->refuted++;
            failure_push(out, "types",
                         text_format("%s: `%s` is no %s `%s`, clang %s `%s`",
                                     place, f[3], category, ours, r->f[0],
                                     r->f[1]));
        }
        if (k != 6)
            continue;
        Value claimed = value_of_claim(f[5]);
        const char *evaluated = "?";
        if (r->fields >= 3)
            evaluated = r->f[2];
        /* libclang's evaluator gives no value for some expressions clang's own static_assert folds (a template
           instantiated by a constexpr call, a type trait): no value is no contradiction */
        if (!strcmp(evaluated, "?") || !*evaluated) {
            counts->unchecked++;
            continue;
        }
        bool equal = false;
        if (*evaluated == 'f' && claimed.is_float)
            equal = strtod(evaluated + 1, nullptr) == claimed.number;
        else if (*evaluated != 'f' && !claimed.is_float)
            equal = !strcmp(evaluated, claimed.decimal);
        if (equal) {
            counts->verified++;
        } else {
            counts->refuted++;
            failure_push(out, "types",
                         text_format("%s: `%s` is not the constant %s, clang "
                                     "%s",
                                     place, f[3], f[5], evaluated));
        }
    }
}

void claims_check(const char *rel, const char *opts, const char *name,
                  const char *declarations, const char *types,
                  const common::vector<int> &error_lines,
                  common::vector<ClaimFailure> *out, ClaimCounts *counts)
{
    const Block *b = block_find(rel, opts);
    if (!b) {
        /* claims about the test file itself (the others are a header's) and no record of the run */
        Block none;
        int before = static_cast<int>(out->size());
        ClaimCounts seen;
        declarations_check(none, name, declarations, error_lines, out, &seen);
        expressions_check(none, name, types, error_lines, out, &seen);
        out->resize(static_cast<size_t>(before));
        if (seen.unrecorded) {
            counts->unrecorded++;
            failure_push(out, "unrecorded",
                         text_format("v++ claims %d things here and the "
                                     "snapshot has no record of the run "
                                     "(vtest --snapshot cxx-sema)",
                                     seen.unrecorded));
        }
        return;
    }
    if (b->failed) {
        counts->unchecked++;
        return;
    }
    declarations_check(*b, name, declarations, error_lines, out, counts);
    expressions_check(*b, name, types, error_lines, out, counts);
}

} // namespace vtest_suite

namespace vtest_suite
{

/* what llvm-nm --defined-only --just-symbol-name lists: the names of the symbols an ELF64 object defines (a
   section symbol and a file symbol are none), one per line, malloc'ed; null when it cannot be read */
char *object_defined_names(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    if (!file || length < sizeof(Elf64_Ehdr) || memcmp(file, ELFMAG, SELFMAG))
        return nullptr;
    Elf64_Ehdr header;
    memcpy(&header, file, sizeof header);
    if (header.e_shoff +
            static_cast<size_t>(header.e_shnum) * sizeof(Elf64_Shdr) >
        length)
        return nullptr;
    char *names = text_dup("");
    for (int i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr table;
        memcpy(&table,
               file + header.e_shoff + static_cast<size_t>(i) * sizeof table,
               sizeof table);
        if (table.sh_type != SHT_SYMTAB || table.sh_link >= header.e_shnum)
            continue;
        Elf64_Shdr strings;
        memcpy(&strings,
               file + header.e_shoff +
                   static_cast<size_t>(table.sh_link) * sizeof strings,
               sizeof strings);
        if (table.sh_offset + table.sh_size > length ||
            strings.sh_offset + strings.sh_size > length)
            return nullptr;
        for (size_t k = sizeof(Elf64_Sym);
             k + sizeof(Elf64_Sym) <= table.sh_size; k += sizeof(Elf64_Sym)) {
            Elf64_Sym sym;
            memcpy(&sym, file + table.sh_offset + k, sizeof sym);
            int type = ELF64_ST_TYPE(sym.st_info);
            if (sym.st_shndx == SHN_UNDEF || type == STT_SECTION ||
                type == STT_FILE || sym.st_name >= strings.sh_size)
                continue;
            const char *name = file + strings.sh_offset + sym.st_name;
            if (*name)
                names = text_format("%s%s\n", names, name);
        }
    }
    free(file);
    return names;
}

} // namespace vtest_suite
