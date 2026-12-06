/*
 * analysis.cpp: the developer outputs of semantic analysis (dump.h):
 * analysis, unsupported, declaration-claims, type-claims, lookup-claims,
 * check-tree, tree, symbols, layout-claims and stats, which
 * bench/cxx-sema.py checks with clang; and the selftest of the tables
 * analysis builds on.
 */
#include <algorithm>
#include <math.h>
#include <string.h>

#include "../cplusplus-internal.h"
#include "dump.h"

namespace cplusplus
{

#include "type-claims.h"
#include "tree-check.h"

static bool analysis_check(common::Buffer *out, bool condition,
                           const char *what)
{
    if (!condition)
        common::buffer_format_append(out, "selftest: FAILED: %s\n", what);
    return condition;
}

/* the type and entity tables have no rule that uses them before step S1:
   what they promise is checked here */
bool dump_analysis_selftest(common::Buffer *out)
{
    bool ok = true;
    {
        types t;
        type_index i = t.fundamental(fundamental_type::int_);
        type_index c = t.fundamental(fundamental_type::char_);
        ok &=
            analysis_check(out, i && c && i != c, "distinct fundamental types");
        ok &= analysis_check(out, t.fundamental(fundamental_type::int_) == i,
                             "a type made again is the same type");
        qualified_type plain = qualified_type::make(i, cv_none);
        qualified_type constant = qualified_type::make(i, cv_const);
        ok &= analysis_check(
            out,
            plain.unqualified() == constant.unqualified() &&
                !(plain == constant) && constant.cv() == cv_const,
            "[basic.type.qualifier]/1: cv-qualified versions are "
            "distinct types of one record");
        type_index p = t.pointer_to(plain), pc = t.pointer_to(constant);
        ok &= analysis_check(out, p != pc && t.pointer_to(plain) == p,
                             "int* and const int* differ");
        ok &= analysis_check(
            out, t.lvalue_reference_to(plain) != t.rvalue_reference_to(plain),
            "[dcl.ref]/1: the two kinds of reference");
        ok &= analysis_check(out,
                             t.array_of(plain, 3) != t.array_of(plain, 4) &&
                                 t.array_of(plain, 3) == t.array_of(plain, 3) &&
                                 t.array_of_unknown_bound_of(plain) !=
                                     t.array_of(plain, 0),
                             "[dcl.array]/1: arrays by bound");
        qualified_type two[] = {plain, qualified_type::make(c, cv_none)};
        type_index f = t.function(plain, {two, 2}, false);
        ok &= analysis_check(
            out,
            t.function(plain, {two, 2}, false) == f &&
                t.function(plain, {two, 1}, false) != f &&
                t.function(plain, {two, 2}, true) != f &&
                t.function(constant, {two, 2}, false) != f,
            "[dcl.fct]/1: functions by parameters and return type");
        ok &= analysis_check(
            out, t[f].parameter_count == 2 && t.parameters(f)[1] == two[1],
            "a function type's parameters");
        ok &= analysis_check(
            out,
            t.of_entity(type::Kind::class_type, entity_index{1}) !=
                    t.of_entity(type::Kind::class_type, entity_index{2}) &&
                t.of_entity(type::Kind::class_type, entity_index{1}) !=
                    t.of_entity(type::Kind::enumeration, entity_index{1}),
            "one type per class and enumeration");
        ok &= analysis_check(out,
                             t.pointer_to_member(entity_index{1}, plain) !=
                                 t.pointer_to_member(entity_index{2}, plain),
                             "[dcl.mptr]/1: pointers to members by class");
        /* enough types for the table to grow several times */
        size_t before = t.size();
        qualified_type chain = plain;
        for (int k = 0; k < 1000; k++)
            chain = qualified_type::make(t.pointer_to(chain), cv_none);
        ok &= analysis_check(out, t.size() == before + 999,
                             "p was the first of the chain");
        qualified_type again = plain;
        for (int k = 0; k < 1000; k++)
            again = qualified_type::make(t.pointer_to(again), cv_none);
        ok &= analysis_check(out, again == chain && t.size() == before + 999,
                             "types are found again after the table grew");
    }
    {
        entities e;
        entity_index n = e.make(entity::Kind::namespace_entity, 7, 0);
        entity_index x = e.make(entity::Kind::variable, 8, n);
        ok &=
            analysis_check(out, n && x && e[x].enclosing == n && e[x].name == 8,
                           "an entity and its enclosing entity");
        e.add_declaration(x, SyntaxRef(node_index(11)));
        e.add_declaration(n, SyntaxRef(node_index(5)));
        e.add_declaration(x, SyntaxRef(node_index(12)));
        uint32_t first = e[x].first_declaration;
        ok &= analysis_check(
            out,
            e.declaration(first).node == node_index(11) &&
                e.declaration(e.declaration(first).next).node ==
                    node_index(12) &&
                e[x].last_declaration == e.declaration(first).next &&
                !e.declaration(e[x].last_declaration).next &&
                e.declaration(e[n].first_declaration).node == node_index(5),
            "[basic.link]/1: an entity's declarations in order");
    }
    {
        /* the claims' encoding: what bench/cxx-sema.py has clang check */
        types t;
        qualified_type i = qualified_type::make(
            t.fundamental(fundamental_type::int_), cv_none);
        qualified_type c = qualified_type::make(
            t.fundamental(fundamental_type::char_), cv_none);
        qualified_type ci = qualified_type::make(i.unqualified(), cv_const);
        qualified_type pci =
            qualified_type::make(t.pointer_to(ci), cv_const | cv_volatile);
        qualified_type a3 = qualified_type::make(t.array_of(pci, 3), cv_none);
        qualified_type parameters[] = {c, i};
        qualified_type f = qualified_type::make(
            t.function(qualified_type::make(t.pointer_to(a3), cv_none),
                       {parameters, 2}, true),
            cv_none);
        qualified_type g =
            qualified_type::make(t.function(i, {}, true), cv_none);
        qualified_type s = qualified_type::make(
            t.of_entity(type::Kind::class_type, entity_index{1}), cv_none);
        owned_buffer encoded;
        auto claim = [&](qualified_type type, value_category category,
                         const char *expected) {
            encoded.clear();
            bool written =
                write_expression_claim(t, type, category, encoded.get());
            if (!expected)
                return analysis_check(
                    out, !written && !encoded.size(),
                    "a type without an encoding writes nothing");
            return analysis_check(
                out,
                written && encoded.size() == strlen(expected) &&
                    !memcmp(encoded.data(), expected, encoded.size()),
                expected);
        };
        ok &= claim(i, value_category::prvalue, "int");
        ok &= claim(i, value_category::lvalue,
                    "::vcc_claim::lvalue_reference_to<int>");
        ok &= claim(ci, value_category::xvalue,
                    "::vcc_claim::rvalue_reference_to<::vcc_claim::const_<"
                    "int>>");
        ok &= claim(f, value_category::lvalue,
                    "::vcc_claim::lvalue_reference_to<::vcc_claim::function<"
                    "::vcc_claim::pointer_to<::vcc_claim::array_of<::vcc_"
                    "claim::const_<::vcc_claim::volatile_<::vcc_claim::"
                    "pointer_to<::vcc_claim::const_<int>>>>, (3)>>(char, int, "
                    "...)>>");
        ok &= claim(g, value_category::prvalue,
                    "::vcc_claim::function<int(...)>");
        ok &= claim(qualified_type::make(t.pointer_to(s), cv_none),
                    value_category::prvalue, nullptr);
    }
    return ok;
}

/*
 * declaration-claims: per declared name
 *
 *     FILE <tab> LINE-LINE <tab> LINE:COLUMN <tab> KIND <tab> NAME <tab> CLAIM
 *
 * as declarator-claims writes it (declarator-claims.h), so that
 * bench/cxx-parse.py's check runs on it: LINE-LINE the declaration's lines
 * (a function-definition's up to its body), LINE:COLUMN just after the
 * declaration, KIND type, function or object ([] appended for an array of
 * unknown bound).  A declaration with a token a macro made is left out: its
 * tokens are not at one place in the file.
 */
static void dump_declaration_claims(const semantic_analysis &analysis,
                                    const syntax_tree &tree,
                                    token_stream &tokens, common::Buffer *out)
{
    owned_buffer claim;
    for (const declared_name &d : analysis.declared_names) {
        if (!d.claimable)
            continue;
        /* [ext:gnu_attributes] noreturn is part of the function's type for
           clang (void () __attribute__((noreturn))), which the types here
           do not say */
        if (d.entity && (analysis.entity_table[d.entity].gnu_flags &
                         (GnuFlag::noreturn | GnuFlag::nothrow)))
            continue;
        const syntax_node &node = tree[d.declaration];
        bool from_macro = false;
        for (token_index t = node.first_token; t < node.end_token; t++)
            if (tokens.expansion(t))
                from_macro = true;
        claim.clear();
        if (from_macro ||
            !write_type_claim(analysis.type_table, d.type, claim.get()))
            continue;
        token_index last = node.end_token - 1;
        auto body = d.declaration.function_definition().function_body();
        if (body && !body.function_try_block())
            last = tree[body.index()].first_token - 1;
        source_position end = tokens.position(node.end_token - 1);
        uint32_t extent = tokens[node.end_token - 1].extent;
        common::buffer_format_append(out, "%s\t%u-%u\t%u:%u\t", end.file_name,
                                     tokens.position(node.first_token).line,
                                     tokens.position(last).line, end.line,
                                     end.column + extent);
        const type &record = analysis.type_table[d.type.unqualified()];
        if (d.kind == entity::Kind::typedef_name)
            common::buffer_string_append(out, "type");
        else if (d.kind == entity::Kind::function)
            common::buffer_string_append(out, "function");
        else
            common::buffer_string_append(out, "object");
        if (record.kind == type::Kind::array && !record.bound_known)
            common::buffer_string_append(out, "[]");
        common::buffer_string_append(out, "\t");
        tokens.spelling(d.id, out);
        common::buffer_string_append(out, "\t");
        common::buffer_append(out, claim.data(), claim.size());
        common::buffer_string_append(out, "\n");
    }
}

/*
 * The value of a constant prvalue as a C++ literal clang compares it with:
 * an integer as unsigned long long or long long, a float or double as a
 * hexadecimal floating literal; false when there is none (a long double, an
 * infinity or a NaN, a pointer).
 */
static bool dump_value_claim(const semantic_analysis &analysis,
                             const implementation_defined_behavior &b,
                             const expression_meaning &m, common::Buffer *out)
{
    const type &record = analysis.type_table[m.type.unqualified()];
    if (m.category != value_category::prvalue ||
        m.evaluation != constness::constant ||
        record.kind != type::Kind::fundamental)
        return false;
    fundamental_type t = record.fundamental;
    if (fundamental_type_is_integral(t)) {
        __int128 v = integer_value(b, t, m.value);
        if (v < 0 && v == -(static_cast<__int128>(1) << 63))
            common::buffer_string_append(out, "(-9223372036854775807LL - 1)");
        else if (v < 0)
            common::buffer_format_append(out, "(-%lluLL)",
                                         static_cast<unsigned long long>(-v));
        else
            common::buffer_format_append(out, "%lluULL",
                                         static_cast<unsigned long long>(v));
        return true;
    }
    if (t != fundamental_type::float_ && t != fundamental_type::double_)
        return false;
    double d = floating_value(m.value);
    if (!isfinite(d))
        return false;
    common::buffer_format_append(out, "%a", d);
    return true;
}

/*
 * type-claims: a line per expression analysis gave a type, in a
 * declaration that is well-formed or unsupported (type-claims.h); from
 * C++11 on, a fifth field with the value of a constant prvalue, which
 * bench/cxx-sema.py checks as static_assert((E) == VALUE).  An expression
 * with a token a macro made, or one spelled over lines, is left out.
 */
static void dump_type_claims(const semantic_analysis &analysis,
                             const syntax_tree &tree, token_stream &tokens,
                             common::Buffer *out)
{
    const implementation_defined_behavior &b = tokens.files.behavior;
    bool values = b.has(language_feature::list_initialization);
    owned_buffer claim, spelling;
    size_t j = 0;
    for (const analysed_expression &x : analysis.expressions) {
        /* an expression of a declaration that is none of the list (a
           member function's body, analysed when its class is complete) is
           left out, and the expressions after it are still claimed */
        size_t k = j;
        while (k < analysis.declarations.size() &&
               analysis.declarations[k].node != x.declaration)
            k++;
        if (k == analysis.declarations.size())
            continue;
        j = k;
        analysis_result result = analysis.declarations[j].result;
        if (result != analysis_result::well_formed &&
            result != analysis_result::unsupported)
            continue;
        token_index first = x.at.token(), end = x.at.token() + 1;
        if (!x.at.is_token()) {
            first = tree[x.at.index()].first_token;
            end = tree[x.at.index()].end_token;
        }
        bool from_macro = false;
        spelling.clear();
        for (token_index t = first; t < end; t++) {
            if (tokens.expansion(t))
                from_macro = true;
            if (t > first)
                common::buffer_string_append(spelling.get(), " ");
            tokens.spelling(t, spelling.get());
        }
        if (from_macro || memchr(spelling.data(), '\n', spelling.size()) ||
            memchr(spelling.data(), '\t', spelling.size()))
            continue;
        /* a noreturn function's type (write_declaration_claims) */
        if (x.meaning.entity &&
            (analysis.entity_table[x.meaning.entity].gnu_flags &
             (GnuFlag::noreturn | GnuFlag::nothrow)))
            continue;
        claim.clear();
        qualified_type claimed = x.meaning.type;
        value_category category = x.meaning.category;
        if (x.meaning.xvalue_lane) {
            claimed = qualified_type::make(claimed.unqualified(),
                                           x.meaning.xvalue_lane_cv);
            category = value_category::xvalue;
        }
        if (!write_expression_claim(analysis.type_table, claimed, category,
                                    claim.get()))
            continue;
        if (!x.placeable)
            continue;
        /* just after the statement of a block the expression is in, or
           after its declaration */
        token_index after = tree[x.declaration].end_token - 1;
        if (x.place)
            after = x.place;
        if (tokens.expansion(after))
            continue;
        source_position at = tokens.position(after);
        uint32_t extent = tokens[after].extent;
        common::buffer_format_append(out, "%s\t%u:%u\t", at.file_name, at.line,
                                     at.column + extent);
        common::buffer_append(out, spelling.data(), spelling.size());
        common::buffer_string_append(out, "\t");
        common::buffer_append(out, claim.data(), claim.size());
        if (values) {
            claim.clear();
            if (dump_value_claim(analysis, b, x.meaning, claim.get())) {
                common::buffer_string_append(out, "\t");
                common::buffer_append(out, claim.data(), claim.size());
            }
        }
        common::buffer_string_append(out, "\n");
    }
}

/*
 * symbols: a line per function or variable a well-formed declaration
 * declared that has a symbol, once per entity:
 *
 *     SYMBOL <tab> defined|inline|declared <tab> external|internal|none
 *
 * (itanium_symbol_name); bench/cxx-sema.py has clang -O0 compile a file
 * it accepts and checks each defined one against its object's symbols.
 * An entity whose symbol needs rules not written yet is "unsupported", a
 * tab and FILE:LINE:COLUMN of its name.
 */
static void dump_symbols(const semantic_analysis &analysis,
                         token_stream &tokens, common::Buffer *out)
{
    owned_array<entity_index> seen;
    owned_buffer symbol;
    for (const declared_name &d : analysis.declared_names) {
        if (!d.entity)
            continue;
        const entity &e = analysis.entity_table[d.entity];
        if (e.kind != entity::Kind::function &&
            e.kind != entity::Kind::variable)
            continue;
        if (e.kind == entity::Kind::variable && e.automatic)
            continue;
        bool well_formed = false;
        for (const analysed_declaration &a : analysis.declarations)
            if (a.node == d.outermost)
                well_formed = a.result == analysis_result::well_formed;
        bool again = false;
        for (entity_index s : seen)
            if (s == d.entity)
                again = true;
        if (!well_formed || again)
            continue;
        seen.append(d.entity);
        symbol.clear();
        if (!itanium_symbol_name(analysis, tokens.pp, d.entity, symbol.get())) {
            /* (and where the name is declared) */
            common::buffer_string_append(out, "unsupported");
            if (d.id) {
                source_position at = tokens.position(d.id);
                common::buffer_format_append(out, "\t%s:%u:%u", at.file_name,
                                             at.line, at.column);
            }
            common::buffer_string_append(out, "\n");
            continue;
        }
        common::buffer_append(out, symbol.data(), symbol.size());
        const char *linkage = "none";
        if (e.linkage_of_name == entity::Linkage::external)
            linkage = "external";
        else if (e.linkage_of_name == entity::Linkage::internal)
            linkage = "internal";
        const char *defined = "declared";
        if (e.defined)
            defined = "defined";
        /* emitted where it is odr-used ([basic.def.odr]/11) */
        if (e.defined && e.inline_)
            defined = "inline";
        /* [temp.explicit]/10 and /11: emitted, or not here */
        entity_details::InstantiationKind explicit_ =
            analysis.explicitly_instantiated(d.entity);
        if (e.defined &&
            explicit_ == entity_details::InstantiationKind::definition)
            defined = "defined";
        if (explicit_ == entity_details::InstantiationKind::declaration)
            defined = "declared";
        /* [dcl.fct.def.delete]: no code, so no symbol of its own */
        if (e.deleted)
            defined = "declared";
        common::buffer_format_append(out, "\t%s\t%s\n", defined, linkage);
    }
}

/*
 * lookup-claims: a line per name whose lookup analysis resolved
 * (semantic_analysis::name_uses), with the declaration it found:
 *
 *     FILE <tab> LINE:COLUMN <tab> NAME <tab> KIND <tab> FILE:LINE:COLUMN
 *
 * the place of the name, its spelling, the kind of entity found, and the
 * place of the name in that entity's first declaration.  bench/cxx-sema.py
 * compares each with the declaration clang's AST says the name at that
 * place refers to (the first of its redeclarations).  A use or a
 * declaration with a token a macro made is left out, and so is an entity
 * without a declared name (a namespace, a built-in function).
 */
static void dump_lookup_claims(const semantic_analysis &analysis,
                               token_stream &tokens, common::Buffer *out)
{
    /* each entity's first declared name, in the order they were declared */
    owned_array<token_index, entity_index> first;
    first.resize(analysis.entity_table.size());
    for (entity_index e; e.index() < analysis.entity_table.size(); e++)
        first[e] = 0;
    /* only a name of the entity's first declaration: one declaration
       analysis records no declared_name for (a member's, in its class)
       leaves the entity's claims out rather than naming a later one */
    for (const declared_name &d : analysis.declared_names) {
        if (!d.entity || !d.id || first[d.entity])
            continue;
        uint32_t f = analysis.entity_table[d.entity].first_declaration;
        if (f && analysis.entity_table.declaration(f).node != d.declaration)
            continue;
        first[d.entity] = d.id;
    }
    owned_buffer spelling;
    for (const semantic_analysis::name_use &u : analysis.name_uses) {
        if (!u.entity || u.entity.index() >= analysis.entity_table.size() ||
            u.declares)
            continue;
        token_index declared_at = first[u.entity];
        if (!declared_at || tokens.expansion(u.at) ||
            tokens.expansion(declared_at))
            continue;
        const char *kind = "other";
        switch (analysis.entity_table[u.entity].kind) {
        case entity::Kind::variable:
            kind = "variable";
            break;
        case entity::Kind::function:
            kind = "function";
            break;
        case entity::Kind::enumerator:
            kind = "enumerator";
            break;
        case entity::Kind::class_type:
            kind = "class";
            break;
        case entity::Kind::enumeration:
            kind = "enumeration";
            break;
        case entity::Kind::typedef_name:
            kind = "typedef";
            break;
        default:
            break;
        }
        source_position at = tokens.position(u.at);
        source_position declared = tokens.position(declared_at);
        spelling.clear();
        tokens.spelling(u.at, spelling.get());
        common::buffer_format_append(out, "%s\t%u:%u\t", at.file_name, at.line,
                                     at.column);
        common::buffer_append(out, spelling.data(), spelling.size());
        common::buffer_format_append(out, "\t%s\t%s:%u:%u\n", kind,
                                     declared.file_name, declared.line,
                                     declared.column);
    }
}

/*
 * bindings: a line per identifier token of the translation unit, for vref
 * (doc/vref.md) to rename an entity across files:
 *
 *     FILE <tab> OFFSET <tab> SPELLING <tab> ROLE <tab> KIND <tab> KEY
 *
 * FILE is the physical file (not a #line name), OFFSET the byte offset of
 * the token's first character in it.  ROLE is `use` (a name lookup
 * resolved, semantic_analysis::name_uses), `declaration` (a declared name)
 * or `unbound` (neither: KIND and KEY are `-`).  KEY is FILE:OFFSET of the
 * name in the entity's first declaration, a specialization's taken as its
 * template's, so that every translation unit gives one entity one key.  A
 * token a macro made is written at its macro invocation's place with ROLE
 * `expanded`: vref refuses to edit there.  An entity without a declared
 * name (a namespace, a built-in function) has KEY `-`.
 */
static const char *binding_kind(const entity &x, entity::Kind k)
{
    if (k == entity::Kind::class_type && x.union_)
        return "union";
    switch (k) {
    case entity::Kind::variable:
        return "variable";
    case entity::Kind::structured_binding:
        return "binding";
    case entity::Kind::function:
        return "function";
    case entity::Kind::enumerator:
        return "enumerator";
    case entity::Kind::class_type:
        return "class";
    case entity::Kind::enumeration:
        return "enumeration";
    case entity::Kind::typedef_name:
        return "typedef";
    case entity::Kind::template_entity:
        return "template";
    case entity::Kind::namespace_entity:
        return "namespace";
    default:
        return "other";
    }
}

static bool binding_place(token_stream &tokens, source_location at,
                          const char **file, uint32_t *offset)
{
    const source_files::entry *e = tokens.pp.files.find(at);
    if (!e || e->scratch)
        return false;
    *file = e->name.c_str();
    *offset = at - e->base;
    return true;
}

/* the entity whose key a binding to e takes: a specialization's
   template's (recursively: a member template of a class template's
   specialization) */
static entity_index binding_entity(const semantic_analysis &analysis,
                                   entity_index e)
{
    size_t entity_count = analysis.entity_table.size();
    for (int depth = 0; depth < 8; depth++) {
        if (!analysis.entity_table[e].instantiation)
            break;
        entity_index pattern = analysis.specialized_template(e);
        if (!pattern || pattern.index() >= entity_count)
            break;
        e = pattern;
    }
    return e;
}

/* whether a spelling is one of the comma-separated names (none: all are) */
static bool binding_named(const char *names, const char *s, size_t n)
{
    if (!names)
        return true;
    for (const char *p = names;;) {
        const char *comma = strchr(p, ',');
        size_t len = strlen(p);
        if (comma)
            len = static_cast<size_t>(comma - p);
        if (len == n && !memcmp(p, s, n))
            return true;
        if (!comma)
            return false;
        p = comma + 1;
    }
}

/* whether a binding's entity is one a rename of every type reads: a class,
   enumeration, typedef or alias, a class or alias template, or an
   enumerator (-fcxx-dump-names=@types) */
static bool binding_is_type(const semantic_analysis &analysis, entity_index e)
{
    switch (analysis.entity_table[e].kind) {
    case entity::Kind::class_type:
    case entity::Kind::enumeration:
    case entity::Kind::typedef_name:
    case entity::Kind::enumerator:
        return true;
    case entity::Kind::template_entity:
        return analysis.is_type_template(e);
    default:
        return false;
    }
}

/* -1, 0 or 1 as the hash at a is less than, equal to or greater than b's */
static int spelling_hash_order(const void *a, const void *b)
{
    uint32_t x = *static_cast<const uint32_t *>(a);
    uint32_t y = *static_cast<const uint32_t *>(b);
    if (x < y)
        return -1;
    if (x > y)
        return 1;
    return 0;
}

/* the identifier tokens of the tree that declare a name no entity keeps
   or follow . or -> (a member's name): none of them is the name of a type
   ([class.access.ref]: the name after . or -> is looked up in the object's
   class), so a rename of a type of that spelling leaves them */
static void mark_plain_names(const syntax_tree &tree, token_stream &tokens,
                             owned_array<uint8_t> &plain,
                             owned_array<uint32_t> &head)
{
    const syntax_node *nodes = tree.node_data();
    size_t count = tree.size();
    owned_buffer a, b;
    for (size_t k = 1; k < count; k++) {
        const syntax_node &n = nodes[k];
        if (n.kind == syntax_kind::qualified_id && n.child_count >= 2) {
            /* Class::name in a declarator: the name of a member, or, when it
               repeats the last name of the nested-name-specifier, the
               class's own (a constructor or destructor): bound as that
               name is */
            const syntax_child *c =
                tree.children(node_index(static_cast<uint32_t>(k)));
            const syntax_child &last = c[n.child_count - 1];
            if (c[0].is_token())
                continue;
            const syntax_node &spec = nodes[c[0].index()];
            if (spec.kind != syntax_kind::nested_name_specifier ||
                spec.child_count < 2)
                continue;
            const syntax_child *sc = tree.children(node_index(c[0].index()));
            const syntax_child &component = sc[spec.child_count - 2];
            token_index class_token;
            if (component.is_token())
                class_token = token_index(component.index());
            else
                class_token = nodes[component.index()].first_token;
            token_index name_token;
            if (last.is_token())
                name_token = token_index(last.index());
            else
                name_token = nodes[last.index()].end_token - 1;
            if (tokens[name_token].kind != token_kind::identifier ||
                tokens[class_token].kind != token_kind::identifier)
                continue;
            a.clear();
            b.clear();
            tokens.spelling(name_token, a.get());
            tokens.spelling(class_token, b.get());
            if (a.size() == b.size() && !memcmp(a.data(), b.data(), a.size()) &&
                !head[name_token.index()])
                head[name_token.index()] = head[class_token.index()];
            else if (!(a.size() == b.size() &&
                       !memcmp(a.data(), b.data(), a.size())))
                plain[name_token.index()] = 1;
        }
        bool any_child = false, first_only = false, expression_names = false;
        switch (n.kind) {
        case syntax_kind::enumerator_list:
        case syntax_kind::named_namespace_definition:
        case syntax_kind::ptr_declarator:
        case syntax_kind::member_declaration:
        case syntax_kind::simple_declaration:
        case syntax_kind::parameter_declaration:
        case syntax_kind::designator:
            any_child = true;
            break;
        case syntax_kind::primary_expression:
        case syntax_kind::postfix_expression:
        case syntax_kind::unary_expression:
        case syntax_kind::multiplicative_expression:
        case syntax_kind::additive_expression:
        case syntax_kind::shift_expression:
        case syntax_kind::compare_expression:
        case syntax_kind::relational_expression:
        case syntax_kind::equality_expression:
        case syntax_kind::and_expression:
        case syntax_kind::exclusive_or_expression:
        case syntax_kind::inclusive_or_expression:
        case syntax_kind::logical_and_expression:
        case syntax_kind::logical_or_expression:
        case syntax_kind::conditional_expression:
        case syntax_kind::assignment_expression:
        case syntax_kind::expression:
        case syntax_kind::expression_statement:
        case syntax_kind::jump_statement:
        case syntax_kind::condition:
        case syntax_kind::initializer_list:
        case syntax_kind::braced_init_list:
        case syntax_kind::designated_initializer_clause:
        case syntax_kind::new_initializer:
        case syntax_kind::simple_capture:
        case syntax_kind::init_capture:
        case syntax_kind::mem_initializer:
            /* a bare identifier in an expression is a variable or function
               unless it is called, braced or qualified (T(x), T{x}, T::x) or
               opens a template-id (T<int>) */
            expression_names = true;
            break;
        case syntax_kind::enumerator_definition:
        case syntax_kind::member_declarator:
        case syntax_kind::noptr_declarator:
        case syntax_kind::labeled_statement:
        case syntax_kind::init_declarator:
            first_only = true;
            break;
        default:
            break;
        }
        if (!any_child && !first_only && !expression_names)
            continue;
        const syntax_child *c =
            tree.children(node_index(static_cast<uint32_t>(k)));
        for (uint32_t i = 0; i < n.child_count; i++) {
            if (c[i].is_token()) {
                token_index t(c[i].index());
                bool followed = false;
                if (expression_names && t.index() + 1 < plain.size()) {
                    a.clear();
                    tokens.spelling(token_index(t.index() + 1), a.get());
                    followed = (a.size() == 1 &&
                                (a.data()[0] == '(' || a.data()[0] == '{' ||
                                 a.data()[0] == '<')) ||
                               (a.size() == 2 && !memcmp(a.data(), "::", 2));
                }
                if (tokens[t].kind == token_kind::identifier &&
                    t.index() < plain.size() && !followed) {
                    /* 2: a use in an expression, which an enumerator's
                       name can be */
                    plain[t.index()] = 1;
                    if (expression_names)
                        plain[t.index()] = 2;
                }
            }
            if (first_only)
                break;
        }
    }
    owned_buffer previous;
    for (size_t i = 1; i < plain.size(); i++) {
        if (plain[i] || tokens[token_index(static_cast<uint32_t>(i))].kind !=
                            token_kind::identifier)
            continue;
        previous.clear();
        tokens.spelling(token_index(static_cast<uint32_t>(i - 1)),
                        previous.get());
        bool after_member_operator =
            (previous.size() == 1 && previous.data()[0] == '.') ||
            (previous.size() == 2 && !memcmp(previous.data(), "->", 2));
        if (!after_member_operator)
            continue;
        /* (p->Base::f(): Base is a class's name) */
        previous.clear();
        if (i + 1 < plain.size())
            tokens.spelling(token_index(static_cast<uint32_t>(i + 1)),
                            previous.get());
        if (previous.size() == 2 && !memcmp(previous.data(), "::", 2))
            continue;
        plain[i] = 1;
    }
}

static bool binding_is_enumerator(const semantic_analysis &analysis,
                                  entity_index e)
{
    return e && analysis.entity_table[e].kind == entity::Kind::enumerator;
}

static void dump_bindings(const semantic_analysis &analysis,
                          const syntax_tree &tree, token_stream &tokens,
                          common::Buffer *out, const char *names)
{
    /* @types: the tokens bound to a type, and the tokens no entity is bound
       to (or a macro made) that are spelled as one of those, which a rename
       of the types must refuse; the spellings by hash, so a collision only
       writes a line more */
    bool types_only = names && !strcmp(names, "@types");
    bool every_name = !names || types_only;
    size_t entity_count = analysis.entity_table.size();
    size_t token_count = tokens.made();
    /* every binding: a token, the entity, and whether it declares it */
    struct binding {
        token_index at;
        entity_index entity;
        bool declares;
    };
    owned_array<binding> bindings;
    for (const declared_name &d : analysis.declared_names)
        bindings.append(
            binding{.at = d.id, .entity = d.entity, .declares = true});
    for (const semantic_analysis::name_use &u : analysis.name_uses)
        bindings.append(
            binding{.at = u.at, .entity = u.entity, .declares = u.declares});
    for (const semantic_analysis::name_use &u : analysis.instantiation_uses)
        bindings.append(
            binding{.at = u.at, .entity = u.entity, .declares = u.declares});
    /* each entity's first declared name: of its first declaration, or the
       first name a binding says declares it */
    owned_array<token_index, entity_index> first;
    first.resize(entity_count);
    for (entity_index e; e.index() < entity_count; e++)
        first[e] = 0;
    for (const declared_name &d : analysis.declared_names) {
        if (!d.entity || !d.id || d.entity.index() >= entity_count ||
            first[d.entity])
            continue;
        uint32_t f = analysis.entity_table[d.entity].first_declaration;
        if (f && analysis.entity_table.declaration(f).node != d.declaration)
            continue;
        first[d.entity] = d.id;
    }
    for (const binding &b : bindings)
        if (b.declares && b.entity && b.entity.index() < entity_count && b.at &&
            !first[b.entity])
            first[b.entity] = b.at;
    /* the bindings of each token, as a chain (1-based, 0 the end) */
    owned_array<uint32_t> head, next;
    head.resize(token_count);
    next.resize(bindings.size());
    for (size_t i = 0; i < token_count; i++)
        head[i] = 0;
    for (size_t i = bindings.size(); i-- > 0;) {
        next[i] = 0;
        const binding &b = bindings[i];
        if (!b.at || b.at.index() >= token_count || !b.entity ||
            b.entity.index() >= entity_count)
            continue;
        next[i] = head[b.at.index()];
        head[b.at.index()] = static_cast<uint32_t>(i + 1);
    }
    owned_buffer spelling, line, written;
    owned_array<uint8_t> type_token, plain;
    plain.resize(token_count);
    for (size_t i = 0; i < token_count; i++)
        plain[i] = 0;
    for (token_index t : analysis.plain_names)
        if (t.index() < token_count)
            plain[t.index()] = 1;
    if (types_only)
        mark_plain_names(tree, tokens, plain, head);
    owned_array<uint32_t> type_spellings, enumerator_spellings;
    if (types_only) {
        type_token.resize(token_count);
        for (size_t i = 0; i < token_count; i++)
            type_token[i] = 0;
        for (size_t i = 0; i < token_count; i++) {
            for (uint32_t k = head[i]; k && !type_token[i]; k = next[k - 1])
                if (binding_is_type(
                        analysis,
                        binding_entity(analysis, bindings[k - 1].entity))) {
                    type_token[i] = 1;
                    spelling.clear();
                    tokens.spelling(token_index(static_cast<uint32_t>(i)),
                                    spelling.get());
                    type_spellings.append(
                        common::hash_bytes(spelling.data(), spelling.size()));
                    if (binding_is_enumerator(
                            analysis,
                            binding_entity(analysis, bindings[k - 1].entity)))
                        enumerator_spellings.append(
                            type_spellings[type_spellings.size() - 1]);
                }
        }
        qsort(enumerator_spellings.data(), enumerator_spellings.size(),
              sizeof(uint32_t), spelling_hash_order);
        qsort(type_spellings.data(), type_spellings.size(), sizeof(uint32_t),
              spelling_hash_order);
    }
    for (size_t i = 0; i < token_count; i++) {
        token_index at(static_cast<uint32_t>(i));
        const token &t = tokens[at];
        if (t.kind != token_kind::identifier)
            continue;
        const char *file = "";
        uint32_t offset = 0;
        source_location place = t.location;
        /* @types: a token a macro made is written where its characters are
           (the macro's body, or the argument at the invocation) with role
           `macro`, so that a rename edits that spelling when every
           expansion agrees; one made by ## or # (no such place) is written
           at the invocation as `expanded` */
        bool at_spelling = false;
        if (tokens.expansion(at)) {
            at_spelling =
                types_only && binding_place(tokens, place, &file, &offset);
            if (!at_spelling)
                place = tokens.expansion(at);
        }
        if (!at_spelling && !binding_place(tokens, place, &file, &offset))
            continue;
        spelling.clear();
        tokens.spelling(at, spelling.get());
        if (!every_name &&
            !binding_named(names, spelling.data(), spelling.size()))
            continue;
        if (types_only && !type_token[i]) {
            /* (a bound token of another kind is no business of types) */
            uint32_t h = common::hash_bytes(spelling.data(), spelling.size());
            if (head[i] && !tokens.expansion(at))
                continue;
            if (!bsearch(&h, type_spellings.data(), type_spellings.size(),
                         sizeof(uint32_t), spelling_hash_order))
                continue;
        }
        bool may_be_enumerator = false;
        if (!head[i] && types_only && plain[i] == 2) {
            uint32_t h = common::hash_bytes(spelling.data(), spelling.size());
            if (bsearch(&h, enumerator_spellings.data(),
                        enumerator_spellings.size(), sizeof(uint32_t),
                        spelling_hash_order))
                may_be_enumerator = true;
        }
        if (!head[i] && types_only && plain[i] && !may_be_enumerator) {
            /* a name that declares no entity: its own key, so that a rename
               of a type of that spelling is not blocked by it */
            common::buffer_format_append(out, "%s\t%u\t", file, offset);
            common::buffer_append(out, spelling.data(), spelling.size());
            common::buffer_format_append(out, "\tdeclaration\tother\t%s:%u\n",
                                         file, offset);
            continue;
        }
        if (!head[i]) {
            common::buffer_format_append(out, "%s\t%u\t", file, offset);
            common::buffer_append(out, spelling.data(), spelling.size());
            const char *how = "unbound";
            if (tokens.expansion(at)) {
                how = "expanded";
                if (at_spelling)
                    how = "macro";
            }
            common::buffer_format_append(out, "\t%s\t-\t-\n", how);
            continue;
        }
        /* a line per distinct role and key */
        written.clear();
        for (uint32_t k = head[i]; k; k = next[k - 1]) {
            const binding &b = bindings[k - 1];
            entity_index e = binding_entity(analysis, b.entity);
            const char *how = "use";
            if (b.declares)
                how = "declaration";
            if (tokens.expansion(at)) {
                how = "expanded";
                if (at_spelling)
                    how = "macro";
            }
            line.clear();
            common::buffer_format_append(line.get(), "%s\t%u\t", file, offset);
            common::buffer_append(line.get(), spelling.data(), spelling.size());
            common::buffer_format_append(
                line.get(), "\t%s\t%s", how,
                binding_kind(analysis.entity_table[e],
                             analysis.entity_table[e].kind));
            const char *declared_file;
            uint32_t declared_offset;
            token_index declared_at = first[e];
            if (declared_at && !tokens.expansion(declared_at) &&
                binding_place(tokens, tokens[declared_at].location,
                              &declared_file, &declared_offset))
                common::buffer_format_append(line.get(), "\t%s:%u",
                                             declared_file, declared_offset);
            else
                common::buffer_string_append(line.get(), "\t-");
            if (types_only) {
                /* the nearest enclosing entity with a declared name, which
                   tells two declarations of one name in one scope from two
                   in scopes of their own */
                const char *scope_file = "";
                uint32_t scope_offset = 0;
                bool found = false;
                entity_index x = analysis.entity_table[e].enclosing;
                for (int depth = 0; x && depth < 32 && !found; depth++) {
                    token_index named_at = first[x];
                    if (named_at && !tokens.expansion(named_at) &&
                        binding_place(tokens, tokens[named_at].location,
                                      &scope_file, &scope_offset))
                        found = true;
                    else
                        x = analysis.entity_table[x].enclosing;
                }
                if (found)
                    common::buffer_format_append(line.get(), "\t%s:%u",
                                                 scope_file, scope_offset);
                else
                    common::buffer_string_append(line.get(), "\t-");
            }
            common::buffer_string_append(line.get(), "\n");
            /* (the lines of one token are few: a search of those written) */
            bool again = false;
            const char *w = written.data();
            size_t wn = written.size(), ln = line.size();
            for (size_t p = 0; p + ln <= wn && !again;) {
                const char *end =
                    static_cast<const char *>(memchr(w + p, '\n', wn - p));
                size_t len = static_cast<size_t>(end - (w + p)) + 1;
                if (len == ln && !memcmp(w + p, line.data(), ln))
                    again = true;
                p += len;
            }
            if (again)
                continue;
            common::buffer_append(written.get(), line.data(), line.size());
        }
        common::buffer_append(out, written.data(), written.size());
    }
}

/*
 * A class's name as clang -fdump-record-layouts writes it: its enclosing
 * namespaces and classes, an unnamed namespace as (anonymous namespace),
 * an inline namespace left out, an unnamed class as (unnamed at
 * LINE:COLUMN), the place of its class-key (clang has the file there too,
 * which bench/cxx-sema.py takes out).  A class of block scope is its name
 * alone; false for a class nested in one (clang names the function).
 */
static bool layout_class_name(const semantic_analysis &analysis,
                              token_stream &tokens, entity_index c, bool nested,
                              bool base, common::Buffer *out)
{
    const entity &x = analysis.entity_table[c];
    /* a class template's specialization: clang writes its arguments
       (A<int>), not written here */
    if (x.kind == entity::Kind::class_type && x.instantiation)
        return false;
    entity_index scope = x.enclosing;
    if (scope) {
        const entity &s = analysis.entity_table[scope];
        if (s.kind == entity::Kind::block_scope ||
            s.kind == entity::Kind::function) {
            if (nested)
                return false;
        } else if (s.kind == entity::Kind::namespace_entity) {
            if (!layout_class_name(analysis, tokens, scope, true, false, out))
                return false;
        } else if (!layout_class_name(analysis, tokens, scope, true, false,
                                      out)) {
            return false;
        }
    }
    if (x.kind == entity::Kind::namespace_entity) {
        if (x.inline_ && x.name)
            return true;
        if (!x.name) {
            common::buffer_string_append(out, "(anonymous namespace)::");
            return true;
        }
    }
    /* a class a typedef names for linkage purposes: clang writes that
       name for it as a base and as a scope, not as the record's own */
    uint32_t spelled_name = x.name;
    if (!spelled_name && (nested || base) && x.kind == entity::Kind::class_type)
        spelled_name = x.details().linkage_name;
    if (spelled_name) {
        size_t length = 0;
        const char *spelled =
            tokens.pp.identifier_spelling(spelled_name - 1, &length);
        common::buffer_append(out, spelled, length);
    } else if (x.kind == entity::Kind::class_type && x.defined) {
        source_position at = tokens.position(x.details().class_key);
        common::buffer_format_append(out, "(unnamed at %u:%u)", at.line,
                                     at.column);
    } else {
        return false;
    }
    if (nested)
        common::buffer_string_append(out, "::");
    return true;
}

/*
 * layout-claims: per class analysis completed ([abi:class-types],
 * abi/itanium/layout.cpp), a line
 *
 *     record <tab> FILE:LINE:COLUMN <tab> NAME <tab> SIZE <tab> DSIZE <tab> ALIGN
 *
 * (the place of its class-key; sizeof, the data size and the alignment in
 * bytes), then a line per direct base class subobject and per non-static
 * data member or unnamed bit-field, in the layout's order, after a dynamic
 * class's own virtual table pointer:
 *
 *     vptr <tab> 0
 *     base <tab> OFFSET <tab> NAME
 *     field <tab> OFFSET <tab> NAME
 *     bits <tab> BIT-OFFSET <tab> WIDTH <tab> NAME
 *
 * bench/cxx-sema.py compares each record with the one of that name in
 * clang -fdump-record-layouts-complete.  A class whose class-key a macro
 * made, or whose name clang would write another way, is left out.
 */
static void dump_layout_claims(const semantic_analysis &analysis,
                               token_stream &tokens, common::Buffer *out)
{
    owned_buffer name, lines;
    for (entity_index c{1}; c.index() < analysis.entity_table.size(); c++) {
        const entity &x = analysis.entity_table[c];
        if (x.kind != entity::Kind::class_type || !x.defined ||
            !x.details().size || tokens.expansion(x.details().class_key))
            continue;
        name.clear();
        if (!layout_class_name(analysis, tokens, c, false, false, name.get()))
            continue;
        source_position at = tokens.position(x.details().class_key);
        lines.clear();
        common::buffer_format_append(lines.get(), "record\t%s:%u:%u\t",
                                     at.file_name, at.line, at.column);
        common::buffer_append(lines.get(), name.data(), name.size());
        common::buffer_format_append(
            lines.get(), "\t%llu\t%llu\t%u\n",
            static_cast<unsigned long long>(x.object_size()),
            static_cast<unsigned long long>(x.details().data_size),
            x.details().alignment);
        bool nameable = true;
        const dynamic_class *d = analysis.dynamic_of(c);
        if (d && !d->primary_base)
            /* [abi:class-types] I: the virtual table pointer */
            common::buffer_string_append(lines.get(), "vptr\t0\n");
        /* the non-virtual bases by offset, declaration order among equal
           ones (clang's dump sorts them: a primary base declared after
           another base comes first) */
        owned_array<entity_index> bases;
        for (entity_index e : analysis.bases_of(x)) {
            if (analysis.entity_table[e].virtual_base)
                continue;
            size_t at_slot = bases.size();
            bases.append(e);
            while (at_slot &&
                   analysis.entity_table[bases[at_slot - 1]].details().offset >
                       analysis.entity_table[e].details().offset) {
                bases[at_slot] = bases[at_slot - 1];
                at_slot--;
            }
            bases[at_slot] = e;
        }
        for (entity_index e : bases) {
            const entity &b = analysis.entity_table[e];
            name.clear();
            if (!layout_class_name(
                    analysis, tokens,
                    analysis.type_table[b.type.unqualified()].entity, false,
                    true, name.get()))
                nameable = false;
            common::buffer_format_append(
                lines.get(), "base\t%llu\t",
                static_cast<unsigned long long>(b.details().offset));
            common::buffer_append(lines.get(), name.data(), name.size());
            common::buffer_string_append(lines.get(), "\n");
        }
        for (entity_index member : analysis.members_of(x)) {
            const entity &m = analysis.entity_table[member];
            if (m.base_subobject)
                continue;
            if (m.bit_field)
                common::buffer_format_append(
                    lines.get(), "bits\t%llu\t%u\t",
                    static_cast<unsigned long long>(m.details().bit_offset),
                    static_cast<unsigned>(m.details().bit_width));
            else
                common::buffer_format_append(
                    lines.get(), "field\t%llu\t",
                    static_cast<unsigned long long>(m.details().offset));
            if (m.name) {
                size_t length = 0;
                const char *spelled =
                    tokens.pp.identifier_spelling(m.name - 1, &length);
                common::buffer_append(lines.get(), spelled, length);
            }
            common::buffer_string_append(lines.get(), "\n");
        }
        /* [abi:class-types] III: the virtual bases, after the members, in
           the order of clang's dump (the order of their construction) */
        for (uint32_t i = 0; i < x.details().virtual_base_count; i++) {
            const entity &b =
                analysis.entity_table[analysis.class_virtual_bases
                                          [x.details().first_virtual_base + i]];
            name.clear();
            if (!layout_class_name(
                    analysis, tokens,
                    analysis.type_table[b.type.unqualified()].entity, false,
                    true, name.get()))
                nameable = false;
            common::buffer_format_append(
                lines.get(), "base\t%llu\t",
                static_cast<unsigned long long>(b.details().offset));
            common::buffer_append(lines.get(), name.data(), name.size());
            common::buffer_string_append(lines.get(), "\n");
        }
        if (nameable)
            common::buffer_append(out, lines.data(), lines.size());
    }
}

/* -fcxx-dump-sections: whether output d was asked for, after its section
   line when sections were */
static bool section(const dump_request &r, dump_output d, common::Buffer *out)
{
    static constexpr auto names = enum_table<dump_output, const char *>({
#define X(identifier, name, phase, what) name,
        CPLUSPLUS_DUMPS(X)
#undef X
    });
    if (!r.has(d))
        return false;
    if (r.sections)
        common::buffer_format_append(out, "#cxx-dump %s\n", names[d]);
    return true;
}

void dump_analysis(const dump_request &r, const semantic_analysis &analysis,
                   const syntax_tree &tree, token_stream &tokens,
                   common::Buffer *out)
{
    EnumArray<analysis_result, size_t> by_result = {};
    section(r, dump_output::analysis, out);
    for (const analysed_declaration &d : analysis.declarations) {
        by_result[d.result]++;
        if (!r.has(dump_output::analysis))
            continue;
        const syntax_node &s = tree[d.node];
        source_position first = tokens.position(s.first_token);
        token_index last = s.first_token;
        if (s.end_token > s.first_token)
            last = s.end_token - 1;
        source_position end = tokens.position(last);
        common::buffer_format_append(
            out, "%s %s:%u:%u %s:%u:%u %s", syntax_kind_name(s.kind),
            first.file_name, first.line, first.column, end.file_name, end.line,
            end.column, analysis_result_name(d.result));
        if (d.result == analysis_result::unsupported)
            common::buffer_format_append(
                out, "=[%s]",
                analysis.unsupported[d.first_unsupported].subclause);
        common::buffer_string_append(out, "\n");
    }
    if (section(r, dump_output::unsupported, out)) {
        for (size_t i = 1; i < analysis.unsupported.size(); i++) {
            const unsupported_construct &u = analysis.unsupported[i];
            source_position at = tokens.position(tree[u.node].first_token);
            common::buffer_format_append(out, "[%s] %s %s:%u:%u", u.subclause,
                                         syntax_kind_name(tree[u.node].kind),
                                         at.file_name, at.line, at.column);
            /* the form that has no rules (a name and why, or the
               construct's first tokens), after a tab, then the file and line of
               the check that refused it */
            common::buffer_format_append(out, "\t%s", u.detail);
            /* the check in vcc that refused it */
            common::buffer_format_append(out, "\t%s:%u", u.file, u.line);
            /* a held name's refusal: the declaration not analysed that
               holds it */
            if (u.holder) {
                source_position held =
                    tokens.position(tree[u.holder].first_token);
                common::buffer_format_append(out, "\theld=%s:%u:%u",
                                             held.file_name, held.line,
                                             held.column);
            }
            common::buffer_string_append(out, "\n");
        }
    }
    if (section(r, dump_output::declaration_claims, out))
        dump_declaration_claims(analysis, tree, tokens, out);
    if (section(r, dump_output::type_claims, out))
        dump_type_claims(analysis, tree, tokens, out);
    if (section(r, dump_output::lookup_claims, out))
        dump_lookup_claims(analysis, tokens, out);
    if (section(r, dump_output::bindings, out))
        dump_bindings(analysis, tree, tokens, out, r.names);
    if (section(r, dump_output::check_tree, out))
        check_tree(analysis, tree, tokens, out);
    if (section(r, dump_output::tree, out))
        dump_tree(analysis, tokens, out);
    if (section(r, dump_output::symbols, out))
        dump_symbols(analysis, tokens, out);
    if (section(r, dump_output::layout_claims, out))
        dump_layout_claims(analysis, tokens, out);
    if (section(r, dump_output::stats, out)) {
        common::buffer_format_append(
            out,
            "declarations %zu\nwell-formed %zu\nill-formed %zu\n"
            "unsupported %zu\nnot-parsed %zu\ntypes %zu\nentities %zu\n",
            analysis.declarations.size(),
            by_result[analysis_result::well_formed],
            by_result[analysis_result::ill_formed],
            by_result[analysis_result::unsupported],
            by_result[analysis_result::not_parsed],
            analysis.type_table.size() - 1, analysis.entity_table.size() - 1);
    }
}

} // namespace cplusplus
