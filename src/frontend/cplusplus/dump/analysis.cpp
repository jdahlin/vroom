/*
 * analysis.cpp: the developer outputs of semantic analysis (dump.h):
 * analysis, unsupported, declaration-claims, type-claims, lookup-claims,
 * check-tree, tree, symbols, layout-claims and stats, which
 * vtest cxx-sema checks against clang; and the selftest of the tables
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
        DeclarationIndex first = e[x].first_declaration;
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
        /* the claims' encoding: what vtest cxx-sema compares with clang */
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

static bool is_pointer_size_keyword(const char *s, size_t n)
{
    if (n == 7)
        return !memcmp(s, "__ptr32", 7) || !memcmp(s, "__ptr64", 7);
    if (n == 6)
        return !memcmp(s, "_ptr32", 6) || !memcmp(s, "_ptr64", 6) ||
               !memcmp(s, "__sptr", 6) || !memcmp(s, "__uptr", 6);
    return false;
}

/* `id [] ... initializer`: the initializer completes the bound, so a bound
   still unknown is of one that was refused */
static bool initialized_array(TokenStream &tokens, TokenIndex id,
                              TokenIndex end)
{
    OwnedBuffer spelled;
    auto spelling = [&](TokenIndex t) {
        spelled.clear();
        tokens.spelling(t, spelled.get());
        if (spelled.size() != 1)
            return '\0';
        return spelled.data()[0];
    };
    TokenIndex t = id + 1;
    while (t < end && spelling(t) == '[') {
        for (uint32_t open = 0; t < end; t++) {
            if (spelling(t) == '[')
                open++;
            else if (spelling(t) == ']' && --open == 0)
                break;
        }
        t++;
    }
    if (t >= end)
        return false;
    char next = spelling(t);
    return next == '=' || next == '(' || next == '{';
}

/*
 * declaration-claims: per declared name
 *
 *     FILE <tab> LINE-LINE <tab> LINE:COLUMN <tab> KIND <tab> NAME <tab> CLAIM
 *          <tab> LINE:COLUMN of NAME
 *
 * as declarator-claims writes it (declarator-claims.h), so that
 * src/scripts/cxx-parse.py's check runs on it: LINE-LINE the declaration's lines
 * (a function-definition's up to its body), LINE:COLUMN just after the
 * declaration, KIND type, function or object ([] appended for an array of
 * unknown bound).  A declaration with a token a macro made is left out: its
 * tokens are not at one place in the file.
 */
static void dump_declaration_claims(const SyntaxTree &tree, TokenStream &tokens,
                                    common::Buffer *out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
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
        /* [impl.clang] __ptr32, __ptr64, __sptr and __uptr are type
           sugar for clang, whose canonical type of `int *const __ptr64` has
           lost the const and of a __ptr32 pointer is `__sptr __ptr32 int *`;
           the types here have no such attributes */
        TokenIndex last = node.end_token - 1;
        auto body = d.declaration.function_definition().function_body();
        if (body && !body.function_try_block())
            last = tree[body.index()].first_token - 1;
        bool pointer_size = false;
        OwnedBuffer spelled;
        for (TokenIndex t = node.first_token; t <= last; t++) {
            spelled.clear();
            tokens.spelling(t, spelled.get());
            pointer_size |=
                is_pointer_size_keyword(spelled.data(), spelled.size());
        }
        claim.clear();
        if (from_macro || pointer_size ||
            !write_type_claim(analysis.type_table, d.type, claim.get()))
            continue;
        const Type &record = analysis.type_table[d.type.unqualified()];
        if (d.kind != Entity::Kind::TypedefName &&
            record.kind == Type::Kind::Array && !record.bound_known &&
            initialized_array(tokens, d.id, node.end_token))
            continue;
        SourcePosition end = tokens.position(node.end_token - 1);
        uint32_t extent = tokens.preprocessing(node.end_token - 1).extent;
        print(out, end.file_name, "\t", tokens.position(node.first_token).line,
              "-", tokens.position(last).line, "\t", end.line, ":",
              end.column + extent, "\t");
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
static bool dump_value_claim(const ImplementationDefinedBehavior &b,
                             const ExpressionMeaning &m, common::Buffer *out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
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
 * vtest cxx-sema compares with the value clang evaluates.  An expression
 * with a token a macro made, or one spelled over lines, is left out.
 */
static void dump_type_claims(const SyntaxTree &tree, TokenStream &tokens,
                             common::Buffer *out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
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
            if (dump_value_claim(b, x.meaning, claim.get())) {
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
 * (itanium_symbol_name); vtest cxx-sema compares with clang -O0 on a file
 * it accepts and checks each defined one against its object's symbols.
 * An entity whose symbol needs rules not written yet is "unsupported", a
 * tab and FILE:LINE:COLUMN of its name.
 */
static void dump_symbols(TokenStream &tokens, common::Buffer *out,
                         bool microsoft)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    OwnedArray<EntityIndex> seen;
    OwnedBuffer symbol;
    for (const DeclaredName &d : analysis.declared_names) {
        if (!d.entity)
            continue;
        const Entity &e = analysis.entity_table[d.entity];
        if (e.kind != Entity::Kind::Function &&
            e.kind != Entity::Kind::Variable)
            continue;
        if (e.automatic_variable())
            continue;
        bool well_formed = false;
        for (const AnalysedDeclaration &a : analysis.declarations)
            if (a.node == d.outermost)
                well_formed = a.result == AnalysisResult::WellFormed;
        bool again = false;
        for (EntityIndex s : seen)
            if (s == analysis.index_of(d.entity))
                again = true;
        if (!well_formed || again)
            continue;
        seen.append(analysis.index_of(d.entity));
        symbol.clear();
        bool encoded = false;
        if (microsoft)
            encoded = microsoft_symbol_name(
                analysis, tokens, analysis.index_of(d.entity), symbol.get());
        else
            encoded = itanium_symbol_name(
                analysis, tokens.pp, analysis.index_of(d.entity), symbol.get());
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
            analysis.explicitly_instantiated(
                analysis.declared_of(analysis.index_of(d.entity)));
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
                                     !e.enclosing.is_global() && e.definition &&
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
 * place of the name in that entity's first declaration.  vtest cxx-sema
 * compares each with the declaration clang's AST says the name at that
 * place refers to (the first of its redeclarations).  A use or a
 * declaration with a token a macro made is left out, and so is an entity
 * without a declared name (a namespace, a built-in function).
 */
static void dump_lookup_claims(TokenStream &tokens, common::Buffer *out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    /* each entity's first declared name, in the order they were declared */
    OwnedArray<TokenIndex, EntityIndex> first;
    first.resize(analysis.entity_table.size());
    for (EntityIndex e; e.index() < analysis.entity_table.size(); e++)
        first[e] = 0;
    /* only a name of the entity's first declaration: one declaration
       analysis records no declared_name for (a member's, in its class)
       leaves the entity's claims out rather than naming a later one */
    for (const DeclaredName &d : analysis.declared_names) {
        if (!d.entity || !d.id || first[analysis.index_of(d.entity)])
            continue;
        DeclarationIndex f = analysis.entity_table[d.entity].first_declaration;
        if (f && analysis.entity_table.declaration(f).node != d.declaration)
            continue;
        first[analysis.index_of(d.entity)] = d.id;
    }
    /* a function in several target_version versions: a use names its
       resolver, which clang's AST has as the default version's
       declaration, not its first */
    for (sema::Function f : analysis.multiversioned_functions)
        first[f.index()] = TokenIndex{};
    OwnedBuffer spelling;
    for (const SemanticAnalysis::NameUse &u : analysis.name_uses) {
        if (!u.entity ||
            analysis.index_of(u.entity).index() >= analysis.entity_table.size())
            continue;
        TokenIndex declared_at = first[analysis.index_of(u.entity)];
        /* (a use before the specialization names the template's) */
        for (const auto &n : analysis.specialization_names)
            if (n.entity == u.entity && n.id <= u.at)
                declared_at = n.id;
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
        /* an operator or conversion function applied implicitly is
           recorded at an operand's name, which does not name it */
        if (tokens[u.at].kind == TokenKind::Identifier) {
            spelling.clear();
            tokens.spelling(declared_at, spelling.get());
            if (spelling.size() == 8 &&
                !memcmp(spelling.data(), "operator", spelling.size()))
                continue;
        }
        spelling.clear();
        tokens.spelling(u.at, spelling.get());
        print(out, at.file_name, "\t", at.line, ":", at.column, "\t");
        common::buffer_append(out, spelling.data(), spelling.size());
        print(out, "\t", kind, "\t", declared.file_name, ":", declared.line,
              ":", declared.column, "\n");
    }
}

/*
 * A class's name as clang -fdump-record-layouts writes it: its enclosing
 * namespaces and classes, an unnamed namespace as (anonymous namespace),
 * an inline namespace left out, an unnamed class as (unnamed at
 * LINE:COLUMN), the place of its class-key (clang has the file there too,
 * which vtest cxx-sema takes out).  A class of block scope is its name
 * alone; false for a class nested in one (clang names the function).
 */
static bool layout_class_name(TokenStream &tokens, EntityIndex c, bool nested,
                              bool base, common::Buffer *out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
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
            if (!layout_class_name(tokens, scope, true, false, out))
                return false;
        } else if (!layout_class_name(tokens, scope, true, false, out)) {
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
            tokens.files.identifiers.spelling(spelled_name - 1, &length);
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
 * vtest cxx-sema compares each record with the one of that name in
 * clang -fdump-record-layouts-complete.  A class whose class-key a macro
 * made, or whose name clang would write another way, is left out.
 */
static void dump_layout_claims(TokenStream &tokens, common::Buffer *out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    OwnedBuffer name, lines;
    for (EntityIndex c{1u}; c.index() < analysis.entity_table.size(); c++) {
        const Entity &x = analysis.entity_table[c];
        if (x.kind != Entity::Kind::ClassType || !x.defined ||
            !x.details().size || tokens.expansion(x.details().class_key))
            continue;
        name.clear();
        if (!layout_class_name(tokens, c, false, false, name.get()))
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
        Optional<const DynamicClass &> d =
            analysis.dynamic_of(analysis.class_of(c));
        if (d && !d->primary_base)
            /* [abi:class-types] I: the virtual table pointer */
            common::buffer_string_append(lines.get(), "vptr\t0\n");
        /* the non-virtual bases by offset, declaration order among equal
           ones (clang's dump sorts them: a primary base declared after
           another base comes first) */
        OwnedArray<EntityIndex> bases;
        const sema::Class walked = analysis.class_of(c);
        for (sema::Base e : walked.bases()) {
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
                    tokens, analysis.type_table[b.type.unqualified()].entity,
                    false, true, name.get()))
                nameable = false;
            print(lines.get(), "base\t",
                  static_cast<unsigned long long>(b.details().offset), "\t");
            common::buffer_append(lines.get(), name.data(), name.size());
            common::buffer_string_append(lines.get(), "\n");
        }
        const sema::Class owner = analysis.class_of(c);
        for (sema::Field member : owner.members()) {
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
                    tokens.files.identifiers.spelling(m.name - 1, &length);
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
                    tokens, analysis.type_table[b.type.unqualified()].entity,
                    false, true, name.get()))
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
static void dump_microsoft_layout_claims(TokenStream &tokens,
                                         common::Buffer *out)
{
    const SemanticAnalysis &analysis = sema::current_analysis();
    OwnedBuffer name;
    for (EntityIndex c{1u}; c.index() < analysis.entity_table.size(); c++) {
        const Entity &x = analysis.entity_table[c];
        if (x.kind != Entity::Kind::ClassType || !x.defined ||
            tokens.expansion(x.details().class_key))
            continue;
        name.clear();
        if (!layout_class_name(tokens, c, false, false, name.get()))
            continue;
        MicrosoftLayout layout;
        if (!microsoft_class_layout(analysis.class_of(c), layout)) {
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
                if (base.entity && layout_class_name(tokens, base.entity, false,
                                                     false, base_name.get())) {
                    print(out, "base:");
                    common::buffer_append(out, base_name.data(),
                                          base_name.size());
                }
            } else if (member.name) {
                size_t length = 0;
                const char *spelled =
                    tokens.files.identifiers.spelling(member.name - 1, &length);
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
        if (d.result == AnalysisResult::IllFormed)
            for (SyntaxRef use : analysis.failed_instantiation_uses)
                if (use == d.node)
                    print(out, "=[instantiation]");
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
        dump_declaration_claims(tree, tokens, out);
    if (section(r, DumpOutput::TypeClaims, out))
        dump_type_claims(tree, tokens, out);
    if (section(r, DumpOutput::LookupClaims, out))
        dump_lookup_claims(tokens, out);
    if (section(r, DumpOutput::CheckTree, out))
        check_tree(analysis, tree, tokens, out);
    if (section(r, DumpOutput::Tree, out))
        dump_tree(analysis, tokens, out);
    if (section(r, DumpOutput::Symbols, out))
        dump_symbols(tokens, out, tokens.files.behavior.microsoft_abi);
    if (section(r, DumpOutput::MicrosoftSymbols, out))
        dump_symbols(tokens, out, true);
    if (section(r, DumpOutput::MicrosoftLayoutClaims, out))
        dump_microsoft_layout_claims(tokens, out);
    if (section(r, DumpOutput::LayoutClaims, out))
        dump_layout_claims(tokens, out);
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
