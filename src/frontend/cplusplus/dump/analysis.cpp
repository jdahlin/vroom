/*
 * analysis.cpp: the developer outputs of semantic analysis (dump.h):
 * analysis, unsupported, declaration-claims, type-claims, lookup-claims,
 * check-tree, tree, symbols, layout-claims and stats, which
 * vtest suite cxx-sema checks against clang; and the selftest of the tables
 * analysis builds on.
 */
#include "common/int128.h"
#include <algorithm>
#include <math.h>
#include <string.h>

#include "../cplusplus-internal.h"
#include "dump.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus
{

#include "type-claims.h"
#include "tree-check.h"

static bool analysis_check(common::Buffer *out, bool condition,
                           const char *what)
{
    if (!condition)
        print(out, "selftest: FAILED: ", what, "\n");
    return condition;
}

/* the type and entity tables have no rule that uses them before step S1:
   what they promise is checked here */
bool dump_analysis_selftest(common::Buffer *out)
{
    bool ok = true;
    {
        Types t;
        TypeIndex i = t.fundamental(FundamentalType::Int);
        TypeIndex c = t.fundamental(FundamentalType::Char);
        ok &=
            analysis_check(out, i && c && i != c, "distinct fundamental types");
        ok &= analysis_check(out, t.fundamental(FundamentalType::Int) == i,
                             "a type made again is the same type");
        QualifiedType plain = QualifiedType::make(i, cv_none);
        QualifiedType constant = QualifiedType::make(i, cv_const);
        ok &= analysis_check(
            out,
            plain.unqualified() == constant.unqualified() &&
                !(plain == constant) && constant.cv() == cv_const,
            "[basic.type.qualifier]/1: cv-qualified versions are "
            "distinct types of one record");
        TypeIndex p = t.pointer_to(plain), pc = t.pointer_to(constant);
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
        QualifiedType two[] = {plain, QualifiedType::make(c, cv_none)};
        TypeIndex f = t.function(plain, {two, 2}, false);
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
            t.of_entity(Type::Kind::ClassType, EntityIndex{1u}) !=
                    t.of_entity(Type::Kind::ClassType, EntityIndex{2u}) &&
                t.of_entity(Type::Kind::ClassType, EntityIndex{1u}) !=
                    t.of_entity(Type::Kind::Enumeration, EntityIndex{1u}),
            "one type per class and enumeration");
        ok &= analysis_check(out,
                             t.pointer_to_member(EntityIndex{1u}, plain) !=
                                 t.pointer_to_member(EntityIndex{2u}, plain),
                             "[dcl.mptr]/1: pointers to members by class");
        /* enough types for the table to grow several times */
        size_t before = t.size();
        QualifiedType chain = plain;
        for (int k = 0; k < 1000; k++)
            chain = QualifiedType::make(t.pointer_to(chain), cv_none);
        ok &= analysis_check(out, t.size() == before + 999,
                             "p was the first of the chain");
        QualifiedType again = plain;
        for (int k = 0; k < 1000; k++)
            again = QualifiedType::make(t.pointer_to(again), cv_none);
        ok &= analysis_check(out, again == chain && t.size() == before + 999,
                             "types are found again after the table grew");
    }
    {
        Entities e;
        EntityIndex n = e.make(Entity::Kind::NamespaceEntity, 7, 0);
        EntityIndex x = e.make(Entity::Kind::Variable, 8, n);
        ok &=
            analysis_check(out, n && x && e[x].enclosing == n && e[x].name == 8,
                           "an entity and its enclosing entity");
        e.add_declaration(x, SyntaxRef(NodeIndex(11u)));
        e.add_declaration(n, SyntaxRef(NodeIndex(5u)));
        e.add_declaration(x, SyntaxRef(NodeIndex(12u)));
        uint32_t first = e[x].first_declaration;
        ok &= analysis_check(
            out,
            e.declaration(first).node == NodeIndex(11u) &&
                e.declaration(e.declaration(first).next).node ==
                    NodeIndex(12u) &&
                e[x].last_declaration == e.declaration(first).next &&
                !e.declaration(e[x].last_declaration).next &&
                e.declaration(e[n].first_declaration).node == NodeIndex(5u),
            "[basic.link]/1: an entity's declarations in order");
    }
    {
        /* the claims' encoding: what vtest suite cxx-sema compares with clang */
        Types t;
        QualifiedType i =
            QualifiedType::make(t.fundamental(FundamentalType::Int), cv_none);
        QualifiedType c =
            QualifiedType::make(t.fundamental(FundamentalType::Char), cv_none);
        QualifiedType ci = QualifiedType::make(i.unqualified(), cv_const);
        QualifiedType pci =
            QualifiedType::make(t.pointer_to(ci), cv_const | cv_volatile);
        QualifiedType a3 = QualifiedType::make(t.array_of(pci, 3), cv_none);
        QualifiedType parameters[] = {c, i};
        QualifiedType f = QualifiedType::make(
            t.function(QualifiedType::make(t.pointer_to(a3), cv_none),
                       {parameters, 2}, true),
            cv_none);
        QualifiedType g = QualifiedType::make(t.function(i, {}, true), cv_none);
        QualifiedType s = QualifiedType::make(
            t.of_entity(Type::Kind::ClassType, EntityIndex{1u}), cv_none);
        OwnedBuffer encoded;
        auto claim = [&](QualifiedType type, ValueCategory category,
                         const char *expected) {
            encoded.clear();
            bool written =
                write_expression_claim(t, type, category, encoded.get());
            if (!*expected)
                return analysis_check(
                    out, !written && !encoded.size(),
                    "a type without an encoding writes nothing");
            return analysis_check(
                out,
                written && encoded.size() == strlen(expected) &&
                    !memcmp(encoded.data(), expected, encoded.size()),
                expected);
        };
        ok &= claim(i, ValueCategory::Prvalue, "int");
        ok &= claim(i, ValueCategory::Lvalue,
                    "::vcc_claim::lvalue_reference_to<int>");
        ok &= claim(ci, ValueCategory::Xvalue,
                    "::vcc_claim::rvalue_reference_to<::vcc_claim::const_<"
                    "int>>");
        ok &= claim(f, ValueCategory::Lvalue,
                    "::vcc_claim::lvalue_reference_to<::vcc_claim::function<"
                    "::vcc_claim::pointer_to<::vcc_claim::array_of<::vcc_"
                    "claim::const_<::vcc_claim::volatile_<::vcc_claim::"
                    "pointer_to<::vcc_claim::const_<int>>>>, (3)>>(char, int, "
                    "...)>>");
        ok &=
            claim(g, ValueCategory::Prvalue, "::vcc_claim::function<int(...)>");
        ok &= claim(QualifiedType::make(t.pointer_to(s), cv_none),
                    ValueCategory::Prvalue, "");
    }
    return ok;
}

/*
 * declaration-claims: per declared name
 *
 *     FILE <tab> LINE-LINE <tab> LINE:COLUMN <tab> KIND <tab> NAME <tab> CLAIM
 *          <tab> LINE:COLUMN of NAME
 *
 * as declarator-claims writes it (declarator-claims.h), so that
 * bench/cxx-parse.py's check runs on it: LINE-LINE the declaration's lines
 * (a function-definition's up to its body), LINE:COLUMN just after the
 * declaration, KIND type, function or object ([] appended for an array of
 * unknown bound).  A declaration with a token a macro made is left out: its
 * tokens are not at one place in the file.
 */
static void dump_declaration_claims(const SemanticAnalysis &analysis,
                                    const SyntaxTree &tree, TokenStream &tokens,
                                    common::Buffer *out)
{
    OwnedBuffer claim;
    for (const DeclaredName &d : analysis.declared_names) {
        if (!d.claimable)
            continue;
        /* [ext:gnu_attributes] noreturn is part of the function's type for
           clang (void () __attribute__((noreturn))), which the types here
           do not say */
        if (d.entity &&
            (analysis.entity_table[d.entity].gnu_flags &
             (GnuFlag::Noreturn | GnuFlag::Nothrow | GnuFlag::PassObjectSize)))
            continue;
        const SyntaxNode &node = tree[d.declaration];
        bool from_macro = false;
        for (TokenIndex t = node.first_token; t < node.end_token; t++)
            if (tokens.expansion(t))
                from_macro = true;
        claim.clear();
        if (from_macro ||
            !write_type_claim(analysis.type_table, d.type, claim.get()))
            continue;
        TokenIndex last = node.end_token - 1;
        auto body = d.declaration.function_definition().function_body();
        if (body && !body.function_try_block())
            last = tree[body.index()].first_token - 1;
        SourcePosition end = tokens.position(node.end_token - 1);
        uint32_t extent = tokens.preprocessing(node.end_token - 1).extent;
        print(out, end.file_name, "\t", tokens.position(node.first_token).line,
              "-", tokens.position(last).line, "\t", end.line, ":",
              end.column + extent, "\t");
        const Type &record = analysis.type_table[d.type.unqualified()];
        if (d.kind == Entity::Kind::TypedefName)
            common::buffer_string_append(out, "type");
        else if (d.kind == Entity::Kind::Function)
            common::buffer_string_append(out, "function");
        else
            common::buffer_string_append(out, "object");
        if (record.kind == Type::Kind::Array && !record.bound_known)
            common::buffer_string_append(out, "[]");
        common::buffer_string_append(out, "\t");
        tokens.spelling(d.id, out);
        common::buffer_string_append(out, "\t");
        common::buffer_append(out, claim.data(), claim.size());
        SourcePosition name = tokens.position(d.id);
        print(out, "\t", name.line, ":", name.column, "\n");
    }
}

/*
 * The value of a constant prvalue as a C++ literal clang compares it with:
 * an integer as unsigned long long or long long, a float or double as a
 * hexadecimal floating literal; false when there is none (a long double, an
 * infinity or a NaN, a pointer).
 */
static bool dump_value_claim(const SemanticAnalysis &analysis,
                             const ImplementationDefinedBehavior &b,
                             const ExpressionMeaning &m, common::Buffer *out)
{
    const Type &record = analysis.type_table[m.type.unqualified()];
    if (m.category != ValueCategory::Prvalue ||
        m.evaluation != Constness::Constant ||
        record.kind != Type::Kind::Fundamental)
        return false;
    FundamentalType t = record.fundamental;
    if (fundamental_type_is_integral(t)) {
        common::Int128 v = integer_value(b, t, m.value);
        if (v < 0 && v == -(static_cast<common::Int128>(1) << 63))
            common::buffer_string_append(out, "(-9223372036854775807LL - 1)");
        else if (v < 0)
            print(out, "(-", static_cast<unsigned long long>(-v), "LL)");
        else
            print(out, static_cast<unsigned long long>(v), "ULL");
        return true;
    }
    if (t != FundamentalType::Float && t != FundamentalType::Double)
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
 * vtest suite cxx-sema compares with the value clang evaluates.  An expression
 * with a token a macro made, or one spelled over lines, is left out.
 */
static void dump_type_claims(const SemanticAnalysis &analysis,
                             const SyntaxTree &tree, TokenStream &tokens,
                             common::Buffer *out)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    bool values = b.has(LanguageFeature::ListInitialization);
    OwnedBuffer claim, spelling;
    size_t j = 0;
    for (const AnalysedExpression &x : analysis.expressions) {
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
        AnalysisResult result = analysis.declarations[j].result;
        if (result != AnalysisResult::WellFormed &&
            result != AnalysisResult::Unsupported)
            continue;
        TokenIndex first = x.at.token(), end = x.at.token() + 1;
        if (!x.at.is_token()) {
            first = tree[x.at.index()].first_token;
            end = tree[x.at.index()].end_token;
        }
        bool from_macro = false;
        spelling.clear();
        for (TokenIndex t = first; t < end; t++) {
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
             (GnuFlag::Noreturn | GnuFlag::Nothrow | GnuFlag::PassObjectSize)))
            continue;
        claim.clear();
        QualifiedType claimed = x.meaning.type;
        ValueCategory category = x.meaning.category;
        if (x.meaning.xvalue_lane) {
            claimed = QualifiedType::make(claimed.unqualified(),
                                          x.meaning.xvalue_lane_cv);
            category = ValueCategory::Xvalue;
        }
        if (!write_expression_claim(analysis.type_table, claimed, category,
                                    claim.get()))
            continue;
        if (!x.placeable)
            continue;
        /* just after the statement of a block the expression is in, or
           after its declaration */
        TokenIndex after = tree[x.declaration].end_token - 1;
        if (x.place)
            after = x.place;
        if (tokens.expansion(after))
            continue;
        SourcePosition at = tokens.position(after);
        uint32_t extent = tokens.preprocessing(after).extent;
        print(out, at.file_name, "\t", at.line, ":", at.column + extent, "\t");
        SourcePosition first_at = tokens.position(first);
        SourcePosition last_at = tokens.position(end - 1);
        print(out, first_at.line, ":", first_at.column, "-", last_at.line, ":",
              last_at.column + tokens.preprocessing(end - 1).extent, "\t");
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
 * (itanium_symbol_name); vtest suite cxx-sema compares with clang -O0 on a file
 * it accepts and checks each defined one against its object's symbols.
 * An entity whose symbol needs rules not written yet is "unsupported", a
 * tab and FILE:LINE:COLUMN of its name.
 */
static void dump_symbols(const SemanticAnalysis &analysis, TokenStream &tokens,
                         common::Buffer *out, bool microsoft)
{
    OwnedArray<EntityIndex> seen;
    OwnedBuffer symbol;
    for (const DeclaredName &d : analysis.declared_names) {
        if (!d.entity)
            continue;
        const Entity &e = analysis.entity_table[d.entity];
        if (e.kind != Entity::Kind::Function &&
            e.kind != Entity::Kind::Variable)
            continue;
        if (e.kind == Entity::Kind::Variable && e.automatic)
            continue;
        bool well_formed = false;
        for (const AnalysedDeclaration &a : analysis.declarations)
            if (a.node == d.outermost)
                well_formed = a.result == AnalysisResult::WellFormed;
        bool again = false;
        for (EntityIndex s : seen)
            if (s == d.entity)
                again = true;
        if (!well_formed || again)
            continue;
        seen.append(d.entity);
        symbol.clear();
        bool encoded = false;
        if (microsoft)
            encoded =
                microsoft_symbol_name(analysis, tokens, d.entity, symbol.get());
        else
            encoded = itanium_symbol_name(analysis, tokens.pp, d.entity,
                                          symbol.get());
        if (!encoded) {
            /* (and where the name is declared) */
            common::buffer_string_append(out, "unsupported");
            if (d.id) {
                SourcePosition at = tokens.position(d.id);
                print(out, "\t", at.file_name, ":", at.line, ":", at.column);
            }
            common::buffer_string_append(out, "\n");
            continue;
        }
        common::buffer_append(out, symbol.data(), symbol.size());
        const char *linkage = "none";
        if (e.linkage_of_name == Entity::Linkage::External)
            linkage = "external";
        else if (e.linkage_of_name == Entity::Linkage::Internal)
            linkage = "internal";
        const char *defined = "declared";
        if (e.defined)
            defined = "defined";
        /* emitted where it is odr-used ([basic.def.odr]/11) */
        if (e.defined && e.inline_)
            defined = "inline";
        /* [temp.explicit]/10 and /11: emitted, or not here */
        EntityDetails::InstantiationKind explicit_ =
            analysis.explicitly_instantiated(d.entity);
        if (e.defined &&
            explicit_ == EntityDetails::InstantiationKind::Definition)
            defined = "defined";
        if (explicit_ == EntityDetails::InstantiationKind::Declaration)
            defined = "declared";
        /* [dcl.fct.def.delete]: no code, so no symbol of its own */
        if (e.deleted)
            defined = "declared";
        print(out, "\t", defined, "\t", linkage, "\n");
    }
    /* Member function definitions and declarations in linkage specifications
       may not be recorded in declared_names. Include their defined entities. */
    if (microsoft) {
        for (uint32_t i = 1; i < analysis.entity_table.size(); ++i) {
            EntityIndex id{i};
            const Entity &e = analysis.entity_table[id];
            bool member_definition = e.kind == Entity::Kind::Function &&
                                     e.enclosing && e.definition &&
                                     analysis.entity_table[e.enclosing].kind ==
                                         Entity::Kind::ClassType;
            bool c_definition =
                e.c_language_linkage &&
                (e.kind == Entity::Kind::Function ||
                 (e.kind == Entity::Kind::Variable && !e.automatic));
            if ((!member_definition && !c_definition) || e.implicit ||
                !e.defined)
                continue;
            bool again = false;
            for (EntityIndex s : seen)
                if (s == id)
                    again = true;
            if (again)
                continue;
            symbol.clear();
            if (!microsoft_symbol_name(analysis, tokens, id, symbol.get())) {
                common::buffer_string_append(out, "unsupported\n");
                continue;
            }
            common::buffer_append(out, symbol.data(), symbol.size());
            const char *definition = "defined", *linkage = "internal";
            if (e.inline_)
                definition = "inline";
            if (e.linkage_of_name == Entity::Linkage::External)
                linkage = "external";
            print(out, "\t", definition, "\t", linkage, "\n");
        }
    }
}

/*
 * lookup-claims: a line per name whose lookup analysis resolved
 * (semantic_analysis::name_uses), with the declaration it found:
 *
 *     FILE <tab> LINE:COLUMN <tab> NAME <tab> KIND <tab> FILE:LINE:COLUMN
 *
 * the place of the name, its spelling, the kind of entity found, and the
 * place of the name in that entity's first declaration.  vtest suite cxx-sema
 * compares each with the declaration clang's AST says the name at that
 * place refers to (the first of its redeclarations).  A use or a
 * declaration with a token a macro made is left out, and so is an entity
 * without a declared name (a namespace, a built-in function).
 */
static void dump_lookup_claims(const SemanticAnalysis &analysis,
                               TokenStream &tokens, common::Buffer *out)
{
    /* each entity's first declared name, in the order they were declared */
    OwnedArray<TokenIndex, EntityIndex> first;
    first.resize(analysis.entity_table.size());
    for (EntityIndex e; e.index() < analysis.entity_table.size(); e++)
        first[e] = 0;
    /* only a name of the entity's first declaration: one declaration
       analysis records no declared_name for (a member's, in its class)
       leaves the entity's claims out rather than naming a later one */
    for (const DeclaredName &d : analysis.declared_names) {
        if (!d.entity || !d.id || first[d.entity])
            continue;
        uint32_t f = analysis.entity_table[d.entity].first_declaration;
        if (f && analysis.entity_table.declaration(f).node != d.declaration)
            continue;
        first[d.entity] = d.id;
    }
    /* a function in several target_version versions: a use names its
       resolver, which clang's AST has as the default version's
       declaration, not its first */
    for (EntityIndex f : analysis.multiversioned_functions)
        first[f] = TokenIndex{};
    OwnedBuffer spelling;
    for (const SemanticAnalysis::NameUse &u : analysis.name_uses) {
        if (!u.entity || u.entity.index() >= analysis.entity_table.size() ||
            u.declares)
            continue;
        TokenIndex declared_at = first[u.entity];
        if (!declared_at || tokens.expansion(u.at) ||
            tokens.expansion(declared_at))
            continue;
        const char *kind = "other";
        switch (analysis.entity_table[u.entity].kind) {
        case Entity::Kind::Variable:
            kind = "variable";
            break;
        case Entity::Kind::Function:
            kind = "function";
            break;
        case Entity::Kind::Enumerator:
            kind = "enumerator";
            break;
        case Entity::Kind::ClassType:
            kind = "class";
            break;
        case Entity::Kind::Enumeration:
            kind = "enumeration";
            break;
        case Entity::Kind::TypedefName:
            kind = "typedef";
            break;
        default:
            break;
        }
        SourcePosition at = tokens.position(u.at);
        SourcePosition declared = tokens.position(declared_at);
        spelling.clear();
        tokens.spelling(u.at, spelling.get());
        print(out, at.file_name, "\t", at.line, ":", at.column, "\t");
        common::buffer_append(out, spelling.data(), spelling.size());
        print(out, "\t", kind, "\t", declared.file_name, ":", declared.line,
              ":", declared.column, "\n");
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
static const char *binding_kind(const Entity &x, Entity::Kind k)
{
    if (k == Entity::Kind::ClassType && x.union_)
        return "union";
    switch (k) {
    case Entity::Kind::Variable:
        return "variable";
    case Entity::Kind::StructuredBinding:
        return "binding";
    case Entity::Kind::Function:
        return "function";
    case Entity::Kind::Enumerator:
        return "enumerator";
    case Entity::Kind::ClassType:
        return "class";
    case Entity::Kind::Enumeration:
        return "enumeration";
    case Entity::Kind::TypedefName:
        return "typedef";
    case Entity::Kind::TemplateEntity:
        return "template";
    case Entity::Kind::NamespaceEntity:
        return "namespace";
    default:
        return "other";
    }
}

static bool binding_place(TokenStream &tokens, SourceLocation at,
                          const char **file, uint32_t *offset)
{
    Optional<const SourceFiles::Entry &> e = tokens.pp.files.find(at);
    if (!e || e->scratch)
        return false;
    *file = e->name.c_str();
    *offset = at - e->base;
    return true;
}

/* the entity whose key a binding to e takes: a specialization's
   template's (recursively: a member template of a class template's
   specialization) */
static EntityIndex binding_entity(const SemanticAnalysis &analysis,
                                  EntityIndex e)
{
    size_t entity_count = analysis.entity_table.size();
    for (int depth = 0; depth < 8; depth++) {
        if (!analysis.entity_table[e].instantiation)
            break;
        EntityIndex pattern = analysis.specialized_template(e);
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
static bool binding_is_type(const SemanticAnalysis &analysis, EntityIndex e)
{
    switch (analysis.entity_table[e].kind) {
    case Entity::Kind::ClassType:
    case Entity::Kind::Enumeration:
    case Entity::Kind::TypedefName:
    case Entity::Kind::Enumerator:
        return true;
    case Entity::Kind::TemplateEntity:
        return analysis.is_type_template(e);
    default:
        return false;
    }
}

/* whether hash x is in the sorted hashes */
static bool spelling_hash_in(const uint32_t *first, size_t count, uint32_t x)
{
    return std::binary_search(first, first + count, x,
                              [](uint32_t a, uint32_t b) { return a < b; });
}

/* the identifier tokens of the tree that declare a name no entity keeps
   or follow . or -> (a member's name): none of them is the name of a type
   ([class.access.ref]: the name after . or -> is looked up in the object's
   class), so a rename of a type of that spelling leaves them */
static void mark_plain_names(const SyntaxTree &tree, TokenStream &tokens,
                             OwnedArray<uint8_t> &plain,
                             OwnedArray<uint32_t> &head)
{
    const SyntaxNode *nodes = tree.node_data();
    size_t count = tree.size();
    OwnedBuffer a, b;
    for (size_t k = 1; k < count; k++) {
        const SyntaxNode &n = nodes[k];
        if (n.kind == SyntaxKind::QualifiedId && n.child_count >= 2) {
            /* Class::name in a declarator: the name of a member, or, when it
               repeats the last name of the nested-name-specifier, the
               class's own (a constructor or destructor): bound as that
               name is */
            const SyntaxChild *c =
                tree.children(NodeIndex(static_cast<uint32_t>(k)));
            const SyntaxChild &last = c[n.child_count - 1];
            if (c[0].is_token())
                continue;
            const SyntaxNode &spec = nodes[c[0].index()];
            if (spec.kind != SyntaxKind::NestedNameSpecifier ||
                spec.child_count < 2)
                continue;
            const SyntaxChild *sc = tree.children(NodeIndex(c[0].index()));
            const SyntaxChild &component = sc[spec.child_count - 2];
            TokenIndex class_token;
            if (component.is_token())
                class_token = TokenIndex(component.index());
            else
                class_token = nodes[component.index()].first_token;
            TokenIndex name_token;
            if (last.is_token())
                name_token = TokenIndex(last.index());
            else
                name_token = nodes[last.index()].end_token - 1;
            if (tokens[name_token].kind != TokenKind::Identifier ||
                tokens[class_token].kind != TokenKind::Identifier)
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
        case SyntaxKind::EnumeratorList:
        case SyntaxKind::NamedNamespaceDefinition:
        case SyntaxKind::PtrDeclarator:
        case SyntaxKind::MemberDeclaration:
        case SyntaxKind::SimpleDeclaration:
        case SyntaxKind::ParameterDeclaration:
        case SyntaxKind::Designator:
            any_child = true;
            break;
        case SyntaxKind::PrimaryExpression:
        case SyntaxKind::PostfixExpression:
        case SyntaxKind::UnaryExpression:
        case SyntaxKind::MultiplicativeExpression:
        case SyntaxKind::AdditiveExpression:
        case SyntaxKind::ShiftExpression:
        case SyntaxKind::CompareExpression:
        case SyntaxKind::RelationalExpression:
        case SyntaxKind::EqualityExpression:
        case SyntaxKind::AndExpression:
        case SyntaxKind::ExclusiveOrExpression:
        case SyntaxKind::InclusiveOrExpression:
        case SyntaxKind::LogicalAndExpression:
        case SyntaxKind::LogicalOrExpression:
        case SyntaxKind::ConditionalExpression:
        case SyntaxKind::AssignmentExpression:
        case SyntaxKind::Expression:
        case SyntaxKind::ExpressionStatement:
        case SyntaxKind::JumpStatement:
        case SyntaxKind::Condition:
        case SyntaxKind::InitializerList:
        case SyntaxKind::BracedInitList:
        case SyntaxKind::DesignatedInitializerClause:
        case SyntaxKind::NewInitializer:
        case SyntaxKind::SimpleCapture:
        case SyntaxKind::InitCapture:
        case SyntaxKind::MemInitializer:
            /* a bare identifier in an expression is a variable or function
               unless it is called, braced or qualified (T(x), T{x}, T::x) or
               opens a template-id (T<int>) */
            expression_names = true;
            break;
        case SyntaxKind::EnumeratorDefinition:
        case SyntaxKind::MemberDeclarator:
        case SyntaxKind::NoptrDeclarator:
        case SyntaxKind::LabeledStatement:
        case SyntaxKind::InitDeclarator:
            first_only = true;
            break;
        default:
            break;
        }
        if (!any_child && !first_only && !expression_names)
            continue;
        const SyntaxChild *c =
            tree.children(NodeIndex(static_cast<uint32_t>(k)));
        for (uint32_t i = 0; i < n.child_count; i++) {
            if (c[i].is_token()) {
                TokenIndex t(c[i].index());
                bool followed = false;
                if (expression_names && t.index() + 1 < plain.size()) {
                    a.clear();
                    tokens.spelling(TokenIndex(t.index() + 1), a.get());
                    followed = (a.size() == 1 &&
                                (a.data()[0] == '(' || a.data()[0] == '{' ||
                                 a.data()[0] == '<')) ||
                               (a.size() == 2 && !memcmp(a.data(), "::", 2));
                }
                if (tokens[t].kind == TokenKind::Identifier &&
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
    OwnedBuffer previous;
    for (size_t i = 1; i < plain.size(); i++) {
        if (plain[i] || tokens[TokenIndex(static_cast<uint32_t>(i))].kind !=
                            TokenKind::Identifier)
            continue;
        previous.clear();
        tokens.spelling(TokenIndex(static_cast<uint32_t>(i - 1)),
                        previous.get());
        bool after_member_operator =
            (previous.size() == 1 && previous.data()[0] == '.') ||
            (previous.size() == 2 && !memcmp(previous.data(), "->", 2));
        if (!after_member_operator)
            continue;
        /* (p->Base::f(): Base is a class's name) */
        previous.clear();
        if (i + 1 < plain.size())
            tokens.spelling(TokenIndex(static_cast<uint32_t>(i + 1)),
                            previous.get());
        if (previous.size() == 2 && !memcmp(previous.data(), "::", 2))
            continue;
        plain[i] = 1;
    }
}

static bool binding_is_enumerator(const SemanticAnalysis &analysis,
                                  EntityIndex e)
{
    return e && analysis.entity_table[e].kind == Entity::Kind::Enumerator;
}

static void dump_bindings(const SemanticAnalysis &analysis,
                          const SyntaxTree &tree, TokenStream &tokens,
                          common::Buffer *out, const char *names)
{
    /* @types: the tokens bound to a type, and the tokens no entity is bound
       to (or a macro made) that are spelled as one of those, which a rename
       of the types must refuse; the spellings by hash, so a collision only
       writes a line more */
    bool types_only = !strcmp(names, "@types");
    bool every_name = !*names || types_only;
    size_t entity_count = analysis.entity_table.size();
    size_t token_count = tokens.made();
    /* every binding: a token, the entity, and whether it declares it */
    struct Binding {
        TokenIndex at;
        EntityIndex entity;
        bool declares;
    };
    OwnedArray<Binding> bindings;
    for (const DeclaredName &d : analysis.declared_names)
        bindings.append(
            Binding{.at = d.id, .entity = d.entity, .declares = true});
    for (const SemanticAnalysis::NameUse &u : analysis.name_uses)
        bindings.append(
            Binding{.at = u.at, .entity = u.entity, .declares = u.declares});
    for (const SemanticAnalysis::NameUse &u : analysis.instantiation_uses)
        bindings.append(
            Binding{.at = u.at, .entity = u.entity, .declares = u.declares});
    /* each entity's first declared name: of its first declaration, or the
       first name a binding says declares it */
    OwnedArray<TokenIndex, EntityIndex> first;
    first.resize(entity_count);
    for (EntityIndex e; e.index() < entity_count; e++)
        first[e] = 0;
    for (const DeclaredName &d : analysis.declared_names) {
        if (!d.entity || !d.id || d.entity.index() >= entity_count ||
            first[d.entity])
            continue;
        uint32_t f = analysis.entity_table[d.entity].first_declaration;
        if (f && analysis.entity_table.declaration(f).node != d.declaration)
            continue;
        first[d.entity] = d.id;
    }
    for (const Binding &b : bindings)
        if (b.declares && b.entity && b.entity.index() < entity_count && b.at &&
            !first[b.entity])
            first[b.entity] = b.at;
    /* the bindings of each token, as a chain (1-based, 0 the end) */
    OwnedArray<uint32_t> head, next;
    head.resize(token_count);
    next.resize(bindings.size());
    for (size_t i = 0; i < token_count; i++)
        head[i] = 0;
    for (size_t i = bindings.size(); i-- > 0;) {
        next[i] = 0;
        const Binding &b = bindings[i];
        if (!b.at || b.at.index() >= token_count || !b.entity ||
            b.entity.index() >= entity_count)
            continue;
        next[i] = head[b.at.index()];
        head[b.at.index()] = static_cast<uint32_t>(i + 1);
    }
    OwnedBuffer spelling, line, written;
    OwnedArray<uint8_t> type_token, plain;
    plain.resize(token_count);
    for (size_t i = 0; i < token_count; i++)
        plain[i] = 0;
    for (TokenIndex t : analysis.plain_names)
        if (t.index() < token_count)
            plain[t.index()] = 1;
    if (types_only)
        mark_plain_names(tree, tokens, plain, head);
    OwnedArray<uint32_t> type_spellings, enumerator_spellings;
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
                    tokens.spelling(TokenIndex(static_cast<uint32_t>(i)),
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
        std::sort(enumerator_spellings.data(),
                  enumerator_spellings.data() + enumerator_spellings.size(),
                  [](uint32_t x, uint32_t y) { return x < y; });
        std::sort(type_spellings.data(),
                  type_spellings.data() + type_spellings.size(),
                  [](uint32_t x, uint32_t y) { return x < y; });
    }
    for (size_t i = 0; i < token_count; i++) {
        TokenIndex at(static_cast<uint32_t>(i));
        const Token &t = tokens[at];
        if (t.kind != TokenKind::Identifier)
            continue;
        const char *file = "";
        uint32_t offset = 0;
        SourceLocation place = t.location;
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
            if (!spelling_hash_in(type_spellings.data(), type_spellings.size(),
                                  h))
                continue;
        }
        bool may_be_enumerator = false;
        if (!head[i] && types_only && plain[i] == 2) {
            uint32_t h = common::hash_bytes(spelling.data(), spelling.size());
            if (spelling_hash_in(enumerator_spellings.data(),
                                 enumerator_spellings.size(), h))
                may_be_enumerator = true;
        }
        if (!head[i] && types_only && plain[i] && !may_be_enumerator) {
            /* a name that declares no entity: its own key, so that a rename
               of a type of that spelling is not blocked by it */
            print(out, file, "\t", offset, "\t");
            common::buffer_append(out, spelling.data(), spelling.size());
            print(out, "\tdeclaration\tother\t", file, ":", offset, "\n");
            continue;
        }
        if (!head[i]) {
            print(out, file, "\t", offset, "\t");
            common::buffer_append(out, spelling.data(), spelling.size());
            const char *how = "unbound";
            if (tokens.expansion(at)) {
                how = "expanded";
                if (at_spelling)
                    how = "macro";
            }
            print(out, "\t", how, "\t-\t-\n");
            continue;
        }
        /* a line per distinct role and key */
        written.clear();
        for (uint32_t k = head[i]; k; k = next[k - 1]) {
            const Binding &b = bindings[k - 1];
            EntityIndex e = binding_entity(analysis, b.entity);
            const char *how = "use";
            if (b.declares)
                how = "declaration";
            if (tokens.expansion(at)) {
                how = "expanded";
                if (at_spelling)
                    how = "macro";
            }
            line.clear();
            print(line.get(), file, "\t", offset, "\t");
            common::buffer_append(line.get(), spelling.data(), spelling.size());
            print(line.get(), "\t", how, "\t",
                  binding_kind(analysis.entity_table[e],
                               analysis.entity_table[e].kind));
            const char *declared_file = {};
            uint32_t declared_offset = 0;
            TokenIndex declared_at = first[e];
            if (declared_at && !tokens.expansion(declared_at) &&
                binding_place(tokens, tokens[declared_at].location,
                              &declared_file, &declared_offset))
                print(line.get(), "\t", declared_file, ":", declared_offset);
            else
                common::buffer_string_append(line.get(), "\t-");
            if (types_only) {
                /* the nearest enclosing entity with a declared name, which
                   tells two declarations of one name in one scope from two
                   in scopes of their own */
                const char *scope_file = "";
                uint32_t scope_offset = 0;
                bool found = false;
                EntityIndex x = analysis.entity_table[e].enclosing;
                for (int depth = 0; x && depth < 32 && !found; depth++) {
                    TokenIndex named_at = first[x];
                    if (named_at && !tokens.expansion(named_at) &&
                        binding_place(tokens, tokens[named_at].location,
                                      &scope_file, &scope_offset))
                        found = true;
                    else
                        x = analysis.entity_table[x].enclosing;
                }
                if (found)
                    print(line.get(), "\t", scope_file, ":", scope_offset);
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
 * which vtest suite cxx-sema takes out).  A class of block scope is its name
 * alone; false for a class nested in one (clang names the function).
 */
static bool layout_class_name(const SemanticAnalysis &analysis,
                              TokenStream &tokens, EntityIndex c, bool nested,
                              bool base, common::Buffer *out)
{
    const Entity &x = analysis.entity_table[c];
    /* a class template's specialization: clang writes its arguments
       (A<int>), not written here */
    if (x.kind == Entity::Kind::ClassType && x.instantiation)
        return false;
    EntityIndex scope = x.enclosing;
    if (scope) {
        const Entity &s = analysis.entity_table[scope];
        if (s.kind == Entity::Kind::BlockScope ||
            s.kind == Entity::Kind::Function) {
            if (nested)
                return false;
        } else if (s.kind == Entity::Kind::NamespaceEntity) {
            if (!layout_class_name(analysis, tokens, scope, true, false, out))
                return false;
        } else if (!layout_class_name(analysis, tokens, scope, true, false,
                                      out)) {
            return false;
        }
    }
    if (x.kind == Entity::Kind::NamespaceEntity) {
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
    if (!spelled_name && (nested || base) && x.kind == Entity::Kind::ClassType)
        spelled_name = x.details().linkage_name;
    if (spelled_name) {
        size_t length = 0;
        const char *spelled =
            tokens.pp.identifier_spelling(spelled_name - 1, &length);
        common::buffer_append(out, spelled, length);
    } else if (x.kind == Entity::Kind::ClassType && x.defined) {
        SourcePosition at = tokens.position(x.details().class_key);
        print(out, "(unnamed at ", at.line, ":", at.column, ")");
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
 * vtest suite cxx-sema compares each record with the one of that name in
 * clang -fdump-record-layouts-complete.  A class whose class-key a macro
 * made, or whose name clang would write another way, is left out.
 */
static void dump_layout_claims(const SemanticAnalysis &analysis,
                               TokenStream &tokens, common::Buffer *out)
{
    OwnedBuffer name, lines;
    for (EntityIndex c{1u}; c.index() < analysis.entity_table.size(); c++) {
        const Entity &x = analysis.entity_table[c];
        if (x.kind != Entity::Kind::ClassType || !x.defined ||
            !x.details().size || tokens.expansion(x.details().class_key))
            continue;
        name.clear();
        if (!layout_class_name(analysis, tokens, c, false, false, name.get()))
            continue;
        SourcePosition at = tokens.position(x.details().class_key);
        lines.clear();
        print(lines.get(), "record\t", at.file_name, ":", at.line, ":",
              at.column, "\t");
        common::buffer_append(lines.get(), name.data(), name.size());
        print(lines.get(), "\t",
              static_cast<unsigned long long>(x.object_size()), "\t",
              static_cast<unsigned long long>(x.details().data_size), "\t",
              x.details().alignment, "\n");
        bool nameable = true;
        Optional<const DynamicClass &> d = analysis.dynamic_of(c);
        if (d && !d->primary_base)
            /* [abi:class-types] I: the virtual table pointer */
            common::buffer_string_append(lines.get(), "vptr\t0\n");
        /* the non-virtual bases by offset, declaration order among equal
           ones (clang's dump sorts them: a primary base declared after
           another base comes first) */
        OwnedArray<EntityIndex> bases;
        for (EntityIndex e : analysis.bases_of(x)) {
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
        for (EntityIndex e : bases) {
            const Entity &b = analysis.entity_table[e];
            name.clear();
            if (!layout_class_name(
                    analysis, tokens,
                    analysis.type_table[b.type.unqualified()].entity, false,
                    true, name.get()))
                nameable = false;
            print(lines.get(), "base\t",
                  static_cast<unsigned long long>(b.details().offset), "\t");
            common::buffer_append(lines.get(), name.data(), name.size());
            common::buffer_string_append(lines.get(), "\n");
        }
        for (EntityIndex member : analysis.members_of(x)) {
            const Entity &m = analysis.entity_table[member];
            if (m.base_subobject)
                continue;
            if (m.bit_field)
                print(lines.get(), "bits\t",
                      static_cast<unsigned long long>(m.details().bit_offset),
                      "\t", static_cast<unsigned>(m.details().bit_width), "\t");
            else
                print(lines.get(), "field\t",
                      static_cast<unsigned long long>(m.details().offset),
                      "\t");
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
            const Entity &b =
                analysis.entity_table[analysis.class_virtual_bases
                                          [x.details().first_virtual_base + i]];
            name.clear();
            if (!layout_class_name(
                    analysis, tokens,
                    analysis.type_table[b.type.unqualified()].entity, false,
                    true, name.get()))
                nameable = false;
            print(lines.get(), "base\t",
                  static_cast<unsigned long long>(b.details().offset), "\t");
            common::buffer_append(lines.get(), name.data(), name.size());
            common::buffer_string_append(lines.get(), "\n");
        }
        if (nameable)
            common::buffer_append(out, lines.data(), lines.size());
    }
}

/* Independent Microsoft x64 record claims; never modify the Itanium layout. */
static void dump_microsoft_layout_claims(const SemanticAnalysis &analysis,
                                         TokenStream &tokens,
                                         common::Buffer *out)
{
    OwnedBuffer name;
    for (EntityIndex c{1u}; c.index() < analysis.entity_table.size(); c++) {
        const Entity &x = analysis.entity_table[c];
        if (x.kind != Entity::Kind::ClassType || !x.defined ||
            tokens.expansion(x.details().class_key))
            continue;
        name.clear();
        if (!layout_class_name(analysis, tokens, c, false, false, name.get()))
            continue;
        MicrosoftLayout layout;
        if (!microsoft_class_layout(analysis, c, layout)) {
            print(out, "unsupported\t");
            common::buffer_append(out, name.data(), name.size());
            print(out, "\n");
            continue;
        }
        print(out, "record\t");
        common::buffer_append(out, name.data(), name.size());
        print(out, "\t", static_cast<unsigned long long>(layout.size), "\t",
              layout.alignment, "\n");
        for (const MicrosoftLayoutMember &field : layout.members) {
            const Entity &member = analysis.entity_table[field.entity];
            print(out, "field\t", static_cast<unsigned long long>(field.offset),
                  "\t");
            if (member.base_subobject) {
                /* a base subobject has no name: "base:" and its class's */
                const Type &base =
                    analysis.type_table[member.type.unqualified()];
                OwnedBuffer base_name;
                if (base.entity &&
                    layout_class_name(analysis, tokens, base.entity, false,
                                      false, base_name.get())) {
                    print(out, "base:");
                    common::buffer_append(out, base_name.data(),
                                          base_name.size());
                }
            } else if (member.name) {
                size_t length = 0;
                const char *spelled =
                    tokens.pp.identifier_spelling(member.name - 1, &length);
                common::buffer_append(out, spelled, length);
            }
            print(out, "\n");
        }
    }
}

/* -fcxx-dump-sections: whether output d was asked for, after its section
   line when sections were */
static bool section(const DumpRequest &r, DumpOutput d, common::Buffer *out)
{
    static constexpr auto names = enum_table<DumpOutput, const char *>({
#define X(identifier, name, phase, what) name,
        CPLUSPLUS_DUMPS(X)
#undef X
    });
    if (!r.has(d))
        return false;
    if (r.sections)
        print(out, "#cxx-dump ", names[d], "\n");
    return true;
}

void dump_analysis(const DumpRequest &r, const SemanticAnalysis &analysis,
                   const SyntaxTree &tree, TokenStream &tokens,
                   common::Buffer *out)
{
    EnumArray<AnalysisResult, size_t> by_result = {};
    section(r, DumpOutput::Analysis, out);
    for (const AnalysedDeclaration &d : analysis.declarations) {
        by_result[d.result]++;
        if (!r.has(DumpOutput::Analysis))
            continue;
        const SyntaxNode &s = tree[d.node];
        SourcePosition first = tokens.position(s.first_token);
        TokenIndex last = s.first_token;
        if (s.end_token > s.first_token)
            last = s.end_token - 1;
        SourcePosition end = tokens.position(last);
        print(out, syntax_kind_name(s.kind), " ", first.file_name, ":",
              first.line, ":", first.column, " ", end.file_name, ":", end.line,
              ":", end.column, " ", analysis_result_name(d.result));
        if (d.result == AnalysisResult::Unsupported)
            print(out, "=[",
                  analysis.unsupported[d.first_unsupported].subclause, "]");
        common::buffer_string_append(out, "\n");
    }
    if (section(r, DumpOutput::Unsupported, out)) {
        for (size_t i = 1; i < analysis.unsupported.size(); i++) {
            const UnsupportedConstruct &u = analysis.unsupported[i];
            SourcePosition at = tokens.position(tree[u.node].first_token);
            print(out, "[", u.subclause, "] ",
                  syntax_kind_name(tree[u.node].kind), " ", at.file_name, ":",
                  at.line, ":", at.column);
            /* the form that has no rules (a name and why, or the
               construct's first tokens), after a tab, then the file and line of
               the check that refused it */
            print(out, "\t", u.detail);
            /* the check in vcc that refused it */
            print(out, "\t", u.file, ":", u.line);
            /* a held name's refusal: the declaration not analysed that
               holds it */
            if (u.holder) {
                SourcePosition held =
                    tokens.position(tree[u.holder].first_token);
                print(out, "\theld=", held.file_name, ":", held.line, ":",
                      held.column);
            }
            common::buffer_string_append(out, "\n");
        }
    }
    if (section(r, DumpOutput::DeclarationClaims, out))
        dump_declaration_claims(analysis, tree, tokens, out);
    if (section(r, DumpOutput::TypeClaims, out))
        dump_type_claims(analysis, tree, tokens, out);
    if (section(r, DumpOutput::LookupClaims, out))
        dump_lookup_claims(analysis, tokens, out);
    if (section(r, DumpOutput::Bindings, out))
        dump_bindings(analysis, tree, tokens, out, r.names);
    if (section(r, DumpOutput::CheckTree, out))
        check_tree(analysis, tree, tokens, out);
    if (section(r, DumpOutput::Tree, out))
        dump_tree(analysis, tokens, out);
    if (section(r, DumpOutput::Symbols, out))
        dump_symbols(analysis, tokens, out,
                     tokens.files.behavior.microsoft_abi);
    if (section(r, DumpOutput::MicrosoftSymbols, out))
        dump_symbols(analysis, tokens, out, true);
    if (section(r, DumpOutput::MicrosoftLayoutClaims, out))
        dump_microsoft_layout_claims(analysis, tokens, out);
    if (section(r, DumpOutput::LayoutClaims, out))
        dump_layout_claims(analysis, tokens, out);
    if (section(r, DumpOutput::Stats, out)) {
        print(out, "declarations ", analysis.declarations.size(),
              "\nwell-formed ", by_result[AnalysisResult::WellFormed],
              "\nill-formed ", by_result[AnalysisResult::IllFormed],
              "\nunsupported ", by_result[AnalysisResult::Unsupported],
              "\nnot-parsed ", by_result[AnalysisResult::NotParsed], "\ntypes ",
              analysis.type_table.size() - 1, "\nentities ",
              analysis.entity_table.size() - 1, "\n");
    }
}

} // namespace cplusplus
