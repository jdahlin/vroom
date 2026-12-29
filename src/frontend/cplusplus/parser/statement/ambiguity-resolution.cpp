/*
 * ambiguity-resolution.cpp: [stmt.ambig] Ambiguity resolution: what a statement
 * can be by its first tokens.  How the two readings are then tried is
 * ambiguity-resolution.h's.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {
#include "ambiguity-resolution.h"

namespace cplusplus
{

/*
 * A declaration-statement is a block-declaration ([stmt.dcl]); every
 * alternative but simple-declaration starts with its own keyword, and a
 * simple-declaration with a decl-specifier-seq.  A decl-specifier that no
 * expression starts with makes the statement a declaration; a type-name or
 * a fundamental type's keyword before ( or { is what [stmt.ambig]/1 is
 * about (an expression's functional cast, [expr.type.conv]); a name that
 * is declared and not a type begins an expression.
 */
Parser::Reading Parser::reading_at(unsigned ahead)
{
    /* [ext.gnu] __extension__ before either: what follows it decides */
    if (at(ExtensionKeyword::Extension, ahead))
        return reading_at(ahead + 1);
    StandardKeyword k = keyword_of(peek(ahead));
    switch (k) {
    case StandardKeyword::Using:
    case StandardKeyword::StaticAssert:
    case StandardKeyword::Asm:
    case StandardKeyword::Typedef:
    case StandardKeyword::Static:
    case StandardKeyword::Extern:
    case StandardKeyword::ThreadLocal:
    case StandardKeyword::Register:
    case StandardKeyword::Mutable:
    case StandardKeyword::Inline:
    case StandardKeyword::Constexpr:
    case StandardKeyword::Consteval:
    case StandardKeyword::Constinit:
    case StandardKeyword::Const:
    case StandardKeyword::Volatile:
    case StandardKeyword::Class:
    case StandardKeyword::Struct:
    case StandardKeyword::Union:
    case StandardKeyword::Enum:
    case StandardKeyword::Namespace:
    case StandardKeyword::Friend:
    case StandardKeyword::Virtual:
    case StandardKeyword::Explicit:
    case StandardKeyword::Template:
    case StandardKeyword::Concept:
        return Reading::Declaration;
    case StandardKeyword::Auto:
        /* placeholder-type-specifier; auto(x) and auto{x} are P0849R8's
           functional casts (C++23), which the expression reading leaves to
           a later step */
        if (at(PreprocessingOpOrPunc::LeftParenthesis, ahead + 1) ||
            at(PreprocessingOpOrPunc::LeftBrace, ahead + 1))
            return Reading::Either;
        return Reading::Declaration;
    case StandardKeyword::Typename:
        /* [expr.type.conv]/1: typename T::U{} and typename T::U(x) are
           functional casts, as in a condition; typename T::U x a declaration */
    case StandardKeyword::Decltype:
    /* an extension's keyword: either reading is P9's */
    case StandardKeyword::Extension:
        return Reading::Either;
    default:
        break;
    }
    if (is_simple_type_keyword(k)) {
        if (at(PreprocessingOpOrPunc::LeftParenthesis, ahead + 1) ||
            at(PreprocessingOpOrPunc::LeftBrace, ahead + 1))
            return Reading::Either;
        return Reading::Declaration;
    }
    /* ::operator new(n): a declaration's declarator-id in a block is not
       qualified ([dcl.meaning]/1), so this is an expression */
    if (at(PreprocessingOpOrPunc::ColonColon, ahead) &&
        at(StandardKeyword::Operator, ahead + 1))
        return Reading::Expression;
    if (at_identifier(ahead) || at(PreprocessingOpOrPunc::ColonColon, ahead)) {
        /* a '<' after a name is read by what the name is (id_expression,
           decl_specifier_seq) */
        unsigned length = 0;
        NameClass named = classify_name(ahead, &length, false);
        /* [stmt.ambig]: X::~X() and X::X(a), no declaration in a block
           ([dcl.meaning]/1) */
        if (named == NameClass::Constructor ||
            at(PreprocessingOpOrPunc::Tilde, ahead + length) ||
            (length > 1 &&
             at(PreprocessingOpOrPunc::Tilde, ahead + length - 1)))
            return Reading::Expression;
        switch (named) {
        case NameClass::Type:
            return Reading::Either;
        /* a concept-name: C<T> is an expression, C auto x a declaration */
        case NameClass::Concept: {
            unsigned end = ahead + length;
            if (at(PreprocessingOpOrPunc::Less, end))
                end = angle_group_end(end);
            if (end && (at(StandardKeyword::Auto, end) ||
                        at(StandardKeyword::Decltype, end)))
                return Reading::Declaration;
            return Reading::Expression;
        }
        /* [temp.res]/2: a dependent name without typename is assumed not
           to name a type */
        case NameClass::Dependent:
        case NameClass::NotAType:
        case NameClass::None:
            return Reading::Expression;
        case NameClass::Unknown:
            if (call_of_undeclared_name(ahead) ||
                call_of_undeclared_template_id(ahead))
                return Reading::Expression;
            /* a name declared nowhere names no type ([stmt.ambig]/1 needs
               a type-name to begin a declaration): as clang [impl.clang],
               the statement is a declaration with that unknown type name
               when a declarator's name follows it (Z z; Z *z;), else an
               expression, which analysis diagnoses or binds by
               argument-dependent lookup ([basic.lookup.argdep]) */
            /* (with -fms-compatibility a dependent base may have the type,
               which the analysis says) */
            if (length == 1 && at_identifier(ahead) &&
                (undeclared_for_certain(tokens.identifier(position + ahead)) ||
                 names_dependent_base_member(
                     tokens.identifier(position + ahead)))) {
                if (at_identifier(ahead + 1) ||
                    ((at(PreprocessingOpOrPunc::Star, ahead + 1) ||
                      at(PreprocessingOpOrPunc::Ampersand, ahead + 1) ||
                      at(PreprocessingOpOrPunc::AmpersandAmpersand,
                         ahead + 1)) &&
                     at_identifier(ahead + 2)))
                    return Reading::Declaration;
                return Reading::Expression;
            }
            /* (N::f(); of an undeclared N, in a template too) */
            if (length == 1 && at_identifier(ahead) &&
                at(PreprocessingOpOrPunc::ColonColon, ahead + 1) &&
                at_identifier(ahead + 2) &&
                at(PreprocessingOpOrPunc::LeftParenthesis, ahead + 3) &&
                undeclared_for_certain(tokens.identifier(position + ahead),
                                       true))
                return Reading::Expression;
            /* (A::f(x); of an alias A of a class the parser does not know: a
               declaration would have a type redeclare x) */
            if (length > 1 && at_identifier(ahead) &&
                !names.within_template() &&
                at(PreprocessingOpOrPunc::LeftParenthesis, ahead + length))
                return Reading::Expression;
            return Reading::Unknown;
        case NameClass::Constructor:
            return Reading::Unknown;
        }
    }
    return Reading::Expression;
}

/* whether the statement at `ahead` is a name, or a qualified template-id with
   the keyword template, and no more */
bool Parser::name_alone(unsigned ahead)
{
    if (at_identifier(ahead) && at(PreprocessingOpOrPunc::Semicolon, ahead + 1))
        return true;
    unsigned end = ahead;
    while (at_identifier(end) && at(PreprocessingOpOrPunc::ColonColon, end + 1))
        end += 2;
    if (end == ahead || !at(StandardKeyword::Template, end) ||
        !at_identifier(end + 1))
        return false;
    end += 2;
    if (at(PreprocessingOpOrPunc::Less, end))
        end = angle_group_end(end);
    return end && at(PreprocessingOpOrPunc::Semicolon, end);
}

/*
 * [temp.names]/2 (C++20): an unqualified name followed by a < that lookup
 * finds nothing for names a template, of a function, which only
 * argument-dependent lookup finds ([basic.lookup.argdep]): name<...>( ...
 * is a call of it.  Not where the name may have a declaration the parser
 * does not know, which could make it a type.
 */
bool Parser::call_of_undeclared_template_id(unsigned ahead)
{
    if (!tokens.files.behavior.has(LanguageFeature::FunctionNamesBeforeLess) ||
        !at_identifier(ahead) || !at(PreprocessingOpOrPunc::Less, ahead + 1))
        return false;
    unsigned end = angle_group_end(ahead + 1);
    if (!end || !at(PreprocessingOpOrPunc::LeftParenthesis, end))
        return false;
    uint32_t name = tokens.identifier(position + ahead);
    ScopeIndex found = 0;
    bool dependent = false;
    if (names.lookup_unqualified(name, found, dependent) !=
        NameKind::NotDeclared)
        return false;
    for (uint32_t declared : friend_names)
        if (declared == name)
            return true;
    return undeclared_before_less(name);
}

/*
 * [basic.lookup.argdep]: a call of a hidden friend's name, which only
 * argument-dependent lookup finds; in a template, of a name not declared
 * before it ([temp.res]: found at the instantiation by the dependent
 * arguments).  As a declaration, T(x); would need T declared and would
 * declare x anew, hiding the object x: not read so.
 */
bool Parser::call_of_undeclared_name(unsigned ahead)
{
    if (!at_identifier(ahead) ||
        !at(PreprocessingOpOrPunc::LeftParenthesis, ahead + 1))
        return false;
    uint32_t name = tokens.identifier(position + ahead);
    ScopeIndex found = 0;
    bool dependent = false;
    if (names.lookup_unqualified(name, found, dependent) !=
        NameKind::NotDeclared)
        return false;
    /* in a template a name no declaration before it declares names no type,
       a dependent base class's member included ([temp.dep]/3): whatever its
       arguments are, f(g())->h(); is a call ([temp.dep]/1) */
    if (names.within_template() && (!collecting_members || deferring) &&
        !lookup_in_member_scope &&
        !(tree.count(SyntaxKind::Unparsed) && !deferring &&
          unparsed_may_declare(name)))
        return true;
    if (names.in_class_with_unresolved_base()) {
        /* a member function of a class with a base the parser cannot look
           into (a specialization of a template whose own base is a
           parameter: V8's NodeBase members in a class derived by
           FixedInputValueNodeT<N, Derived>): T(x); is a call, no type of
           that base is named so */
    } else if (names.within_template()) {
        /* (a dependent base class may declare it) */
        if (dependent)
            return false;
    } else {
        /* (not in a template: a call that depends on nothing is bound at
           its definition, which analysis does not check) */
        bool befriended = false;
        for (uint32_t declared : friend_names)
            befriended = befriended || declared == name;
        /* (a function's name, whatever its arguments; so a name no
           declaration has, which one in an argument's namespace may) */
        return befriended || undeclared_for_certain(name, true);
    }
    for (unsigned i = ahead + 2;; i += 2) {
        unsigned length = 0;
        if (!at_identifier(i) ||
            classify_name(i, &length, false) != NameClass::NotAType ||
            length != 1)
            return false;
        if (at(PreprocessingOpOrPunc::RightParenthesis, i + 1))
            return at(PreprocessingOpOrPunc::Semicolon, i + 2);
        if (!at(PreprocessingOpOrPunc::Comma, i + 1))
            return false;
    }
}

} // namespace cplusplus

} // extern "C++"
