/*
 * parse-types.cpp: the parser's tokens, types, paths and patterns.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include <utility>

module rust;

import :internal;

extern "C++" {

namespace rust
{

const Token &Parser::ahead(uint32_t n) const
{
    if (position + n < tokens.count)
        return tokens[position + n];
    return tokens[tokens.count - 1];
}

void Parser::advance()
{
    if (position + 1 < tokens.count)
        position++;
    current = tokens[position];
}

bool Parser::take(TokenKind kind)
{
    if (!at(kind))
        return false;
    advance();
    return true;
}

void Parser::refuse_string_suffix()
{
    if (at(TokenKind::String) && current.suffix)
        unit.error(current.at, nullptr,
                   "suffixes on string literals are invalid");
}

void Parser::expect(TokenKind kind)
{
    refuse_string_suffix();
    if (take(kind) ||
        (kind == TokenKind::Semicolon && takes_missing_semicolon()))
        return;
    fail(token_spelling(kind));
}

void Parser::fail(const char *wanted)
{
    if (!failed && !refuse_conflict()) {
        const char *found = token_spelling(current.kind);
        if (at(TokenKind::Identifier))
            unit.error(current.at, nullptr, "expected `%s`, found `%.*s`",
                       wanted, unit.length_of(current.name),
                       unit.text_of(current.name));
        else
            unit.error(current.at, nullptr, "expected `%s`, found `%s`", wanted,
                       found);
    }
    stop();
}

void Parser::stop()
{
    failed = true;
    position = tokens.count - 1;
    current = tokens[position];
}

void Parser::unsupported(const char *what)
{
    if (!failed && lenient)
        lenient->refused = what;
    else if (!failed && may_be_refused)
        is_refused = true;
    else if (!failed)
        unit.unsupported(current.at, what);
    stop();
}

void Parser::split(TokenKind rest)
{
    current.kind = rest;
    current.at.at++;
    current.length--;
}

bool Parser::take_greater()
{
    if (at(TokenKind::ShiftRight)) {
        split(TokenKind::Greater);
        return true;
    }
    if (at(TokenKind::GreaterEqual)) {
        split(TokenKind::Equal);
        return true;
    }
    if (at(TokenKind::ShiftRightEqual)) {
        split(TokenKind::GreaterEqual);
        return true;
    }
    return take(TokenKind::Greater);
}

/* a field's name, a number in a tuple struct */
Name Parser::field_name()
{
    if (!at(TokenKind::Integer))
        return identifier();
    std::string_view text = unit.text_at(current);
    if (current.suffix) {
        unit.error(current.at, nullptr,
                   "suffixes on a tuple index are invalid");
        text.remove_suffix(unit.written(current.suffix).size());
    }
    const Name name = unit.intern(text);
    advance();
    return name;
}

/* reference.keywords.reserved */
bool Parser::is_reserved(Name name, uint32_t edition) const
{
    constexpr uint32_t added = 2018, added_later = 2024;
    for (const char *word :
         {"abstract", "become", "box", "do", "final", "macro", "override",
          "priv", "typeof", "unsized", "virtual", "yield"})
        if (unit.is_named(name, word))
            return true;
    return (edition >= added && unit.is_named(name, "try")) ||
           (edition >= added_later && unit.is_named(name, "gen"));
}

bool Parser::is_reserved() const
{
    return !current.is_raw && !scope->in_core &&
           is_reserved(current.name, unit.edition_at(current.at, *scope));
}

/* k#name that is no keyword */
bool Parser::is_forced(Name name) const
{
    return unit.length_of(name) > 2 &&
           std::string_view(unit.text_of(name), 2) == "k#";
}

Name Parser::identifier()
{
    Name name = current.name;
    if (at(TokenKind::Identifier) && is_reserved()) {
        unit.error(current.at, nullptr,
                   "expected identifier, found reserved keyword `%.*s`",
                   unit.length_of(name), unit.text_of(name));
        stop();
        return {};
    }
    if (!at(TokenKind::Identifier) || is_forced(name)) {
        fail("an identifier");
        return {};
    }
    advance();
    return name;
}

bool Parser::at_word(const char *word) const
{
    return at(TokenKind::Identifier) && !current.is_raw &&
           unit.is_named(current.name, word);
}

/* ---- types ---- */

/* the names in a.b or a.0, first to last; false: e is something else */
static bool field_names(Expression *e, OwnedArray<Expression *> &out)
{
    if (e->kind == Expression::Kind::Path && !e->path->of &&
        e->path->segments.count == 1) {
        e->name = e->path->last().name;
        e->path = nullptr;
    } else if (e->kind == Expression::Kind::Field && e->left) {
        if (!field_names(e->left, out))
            return false;
        e->left = nullptr;
    } else if (e->kind != Expression::Kind::Integer) {
        return false;
    }
    e->kind = Expression::Kind::Field;
    out.push_back(e);
    return true;
}

/* k#field_of(T, Variant.a), which core's field_of! writes */
void Parser::field_type(TypeSyntax &t)
{
    advance();
    expect(TokenKind::LeftParenthesis);
    t.kind = TypeSyntax::Kind::Field;
    t.element = type();
    expect(TokenKind::Comma);
    t.field = unit.pool.make<FieldOffset>();
    t.field->at = t.at;
    t.field->of = t.element;
    OwnedArray<Expression *> parts;
    Expression *named = expression();
    if (!failed && !field_names(named, parts))
        unit.error(named->at, nullptr,
                   "`field_of!` expects dot-separated field and variant names");
    t.field->parts = unit.pool.list(parts);
    take(TokenKind::Comma);
    expect(TokenKind::RightParenthesis);
}

TypeSyntax *Parser::type()
{
    auto *t = unit.pool.make<TypeSyntax>();
    t->at = current.at;
    /* (a type nests as deep as its brackets) */
    constexpr uint32_t deepest = 200;
    if (inner_depth > deepest || port::stack_guard_low()) {
        unsupported("a type nested this deep");
        return t;
    }
    inner_depth++;
    /* for<'a> fn(&'a T) */
    const bool is_higher_ranked = at(TokenKind::For);
    higher_ranked();
    const List<LifetimeParameter> binder = last_binder;
    if (is_higher_ranked && !at(TokenKind::Fn) && !at(TokenKind::Unsafe) &&
        !at(TokenKind::Extern))
        fail("fn");
    if (at(TokenKind::OpenGroup) && current.fragment == Fragment::Type) {
        advance();
        t = type();
        bare_object(*t);
        expect(TokenKind::CloseGroup);
    } else if (at(TokenKind::AndAnd)) {
        split(TokenKind::And);
        t->kind = TypeSyntax::Kind::Reference;
        t->lifetime.at = current.at;
        t->element = type();
    } else if (take(TokenKind::And)) {
        t->kind = TypeSyntax::Kind::Reference;
        t->lifetime = lifetime();
        t->is_mutable = take(TokenKind::Mut);
        t->element = type();
    } else if (take(TokenKind::Star)) {
        t->kind = TypeSyntax::Kind::Pointer;
        t->is_mutable = take(TokenKind::Mut);
        if (!t->is_mutable)
            expect(TokenKind::Const);
        t->element = type();
    } else if (at_word("k#field_of")) {
        field_type(*t);
    } else if (at(TokenKind::Not)) {
        advance();
        t->kind = TypeSyntax::Kind::Never;
    } else if (take(TokenKind::LeftBracket)) {
        t->kind = TypeSyntax::Kind::Slice;
        t->element = type();
        if (take(TokenKind::Semicolon)) {
            t->kind = TypeSyntax::Kind::Array;
            t->length = constant_argument(false);
        }
        expect(TokenKind::RightBracket);
    } else if (at(TokenKind::LeftParenthesis)) {
        const uint32_t from = position;
        advance();
        t->kind = TypeSyntax::Kind::Tuple;
        OwnedArray<TypeSyntax *> elements;
        bool comma = true;
        while (comma && !at(TokenKind::RightParenthesis)) {
            elements.push_back(type());
            bare_object(*elements.back());
            comma = list_goes_on(TokenKind::RightParenthesis);
        }
        expect(TokenKind::RightParenthesis);
        inner_depth--;
        if (elements.size() == 1 && !comma) {
            check_parentheses(from);
            return elements[0];
        }
        t->elements = unit.pool.list(elements);
        return t;
    } else if (at(TokenKind::Unsafe) && ahead(1).kind == TokenKind::Less) {
        /* unsafe<'a> T: one that is a T, whose lifetimes are not looked at */
        gate(t->at, "unsafe_binders", "unsafe binder types are experimental");
        advance();
        const Generics bound = generics();
        t = type();
        t->binder = both_binders(bound.lifetimes, t->binder);
    } else if (at(TokenKind::Fn) || at(TokenKind::Unsafe) ||
               at(TokenKind::Extern)) {
        t->kind = TypeSyntax::Kind::Function;
        if (is_higher_ranked)
            t->binder = binder;
        const bool is_unsafe = take(TokenKind::Unsafe);
        if (take(TokenKind::Extern))
            t->convention = calling_convention();
        t->convention.is_unsafe = is_unsafe;
        expect(TokenKind::Fn);
        expect(TokenKind::LeftParenthesis);
        OwnedArray<TypeSyntax *> parameters;
        while (!at(TokenKind::RightParenthesis)) {
            const bool is_left_out = attributes(Around::Parameter).is_left_out;
            t->convention.is_variadic = take(TokenKind::DotDotDot);
            if (t->convention.is_variadic)
                break;
            if (at(TokenKind::Identifier) &&
                ahead(1).kind == TokenKind::Colon) {
                advance();
                advance();
            }
            TypeSyntax *of = type_in("`fn` pointer parameters");
            if (!is_left_out)
                parameters.push_back(of);
            if (!take(TokenKind::Comma))
                break;
        }
        expect(TokenKind::RightParenthesis);
        if (t->convention.is_variadic && !t->convention.is_c)
            unit.error(t->at, "E0045",
                       "C-variadic functions with the \"Rust\" calling "
                       "convention are not supported");
        t->elements = unit.pool.list(parameters);
        if (take(TokenKind::Arrow)) {
            t->element = type_in("`fn` pointer return types", false);
        }
    } else if (at(TokenKind::Impl)) {
        t = implemented_type(t);
    } else if (at(TokenKind::Dyn) || (scope->edition < 2018 && at_word("dyn") &&
                                      ahead(1).kind == TokenKind::Identifier)) {
        advance();
        t->kind = TypeSyntax::Kind::Object;
        const bool was_conditional = std::exchange(allows_conditional, false);
        bounds(t->bounds, t->may_be_unsized);
        allows_conditional = was_conditional;
        for (const Path *bound : t->bounds)
            if (bound->constness == Constness::Always)
                refuse(t->at, nullptr,
                       "const trait bounds are not allowed in trait object "
                       "types");
        outlived_by(*t);
    } else if (at_word("_")) {
        advance();
    } else if (matching && at(TokenKind::Question)) {
        /* (`?A`, as a macro's `$t:ty`: an object without its `dyn`) */
        bounds(t->bounds, t->may_be_unsized);
    } else {
        t->kind = TypeSyntax::Kind::Path;
        t->path = path(false);
        if (at_bang(0))
            t = macro_type(t->path);
    }
    inner_depth--;
    return t;
}

/* ... by what bounds() has just found */
void Parser::outlived_by(TypeSyntax &t)
{
    t.outlives = bound_lifetimes;
    t.has_captures = has_captures;
    t.captures = captured_lifetimes;
}

/* 'a, if there is one; else where it would be */
Lifetime Parser::lifetime()
{
    Lifetime made{.at = current.at};
    if (at(TokenKind::Lifetime))
        made.name = current.name;
    take(TokenKind::Lifetime);
    return made;
}

/* 'a + 'b */
List<Lifetime> Parser::lifetimes()
{
    OwnedArray<Lifetime> found;
    while (at(TokenKind::Lifetime)) {
        found.push_back(lifetime());
        if (!take(TokenKind::Plus))
            break;
    }
    return unit.pool.list(found);
}

TypeSyntax *Parser::named_type(Name name, Location at)
{
    auto *t = unit.pool.make<TypeSyntax>();
    t->kind = TypeSyntax::Kind::Path;
    t->at = at;
    t->path = unit.pool.make<Path>();
    t->path->at = at;
    t->path->scope = scope;
    PathSegment s{.name = name, .at = at};
    t->path->segments = unit.pool.list(&s, 1);
    return t;
}

/* reference.types.impl-trait: of a parameter, a generic one more; of a result,
   a type that only the function's body knows */
TypeSyntax *Parser::implemented_type(TypeSyntax *t)
{
    if (!matching && is_nested_impl)
        refuse(t->at, "E0666", "nested `impl Trait` is not allowed");
    if (!matching && no_impl_in)
        return misplaced_impl(t);
    const bool was_nested = std::exchange(is_nested_impl, true);
    t = allowed_impl(t);
    is_nested_impl = was_nested;
    return t;
}

/* any type: nothing more is said of it */
TypeSyntax *Parser::misplaced_impl(TypeSyntax *t)
{
    const std::string_view what =
        unit.joined("`impl Trait` is not allowed in ", no_impl_in, "");
    /* (a type that is to be found out is not said again to be missing) */
    if (is_variable_type)
        refuse(t->at, "E0562", what);
    else
        unit.error(t->at, "E0562", "%.*s", static_cast<int>(what.size()),
                   what.data());
    advance();
    List<Path *> of;
    bool unused = false;
    bounds(of, unused);
    t->is_wrong = !is_variable_type;
    return t;
}

TypeSyntax *Parser::type_in(const char *where, bool may_have_more)
{
    const char *const was_in = std::exchange(no_impl_in, where);
    const bool was_nested = std::exchange(is_nested_impl, false);
    TypeSyntax *made = type();
    if (may_have_more)
        bare_object(*made);
    no_impl_in = was_in;
    is_nested_impl = was_nested;
    return made;
}

TypeSyntax *Parser::allowed_impl(TypeSyntax *t)
{
    if (matching) {
        advance();
        bounds(t->bounds, t->may_be_unsized);
        outlived_by(*t);
        return t;
    }
    if (!impl_of) {
        advance();
        t->kind = TypeSyntax::Kind::Opaque;
        OwnedArray<Predicate> predicates;
        bounds_of(t, t->bounds, t->may_be_unsized, predicates);
        outlived_by(*t);
        t->implied = unit.pool.list(predicates);
        return t;
    }
    Function &f = *impl_of;
    advance();
    if (opaques) {
        t->kind = TypeSyntax::Kind::Opaque;
        t->function = &f;
        t->number = opaques->size();
        /* (its bounds may name more of them) */
        opaques->push_back(t);
        OwnedArray<Predicate> predicates;
        bounds_of(t, t->bounds, t->may_be_unsized, predicates);
        outlived_by(*t);
        t->implied = unit.pool.list(predicates);
        return t;
    }
    std::array<char, 32> name{};
    snprintf(name.data(), name.size(), "impl#%u",
             f.generics.count + open_impls);
    const List<char> kept = unit.pool.list(
        name.data(), static_cast<uint32_t>(strlen(name.data())) + 1);
    Generic made{
        .name = unit.intern(kept.items), .at = t->at, .is_implicit = true};
    t = named_type(made.name, t->at);
    OwnedArray<Predicate> own, predicates;
    open_impls++;
    bounds_of(t, made.bounds, made.may_be_unsized, own);
    open_impls--;
    made.outlives = bound_lifetimes;
    /* (those of an `impl B` in its bounds are there by now) */
    for (const Predicate &p : f.generics.predicates)
        predicates.push_back(p);
    for (const Predicate &p : own)
        predicates.push_back(p);
    f.generics.predicates = unit.pool.list(predicates);
    OwnedArray<Generic> all;
    for (const Generic &g : f.generics)
        all.push_back(g);
    all.push_back(made);
    static_cast<List<Generic> &>(f.generics) = unit.pool.list(all);
    return t;
}

/* (one of an `impl Fn(..)` is nested in it, too) */
TypeSyntax *Parser::parameter_of_bound()
{
    const char *const was_in =
        std::exchange(no_impl_in, "the parameters of `Fn` trait bounds");
    TypeSyntax *made = type();
    no_impl_in = was_in;
    return made;
}

/* reference.paths.types: Fn(A, B) -> C is Fn<(A, B), Output = C> */
void Parser::function_arguments(PathSegment &s)
{
    auto *tuple = unit.pool.make<TypeSyntax>();
    auto *returned = unit.pool.make<TypeSyntax>();
    tuple->at = returned->at = current.at;
    tuple->kind = returned->kind = TypeSyntax::Kind::Tuple;
    expect(TokenKind::LeftParenthesis);
    s.names_result = at(TokenKind::DotDot);
    if (at(TokenKind::DotDot))
        gate(current.at, "return_type_notation",
             "return type notation is experimental");
    if (take(TokenKind::DotDot)) {
        expect(TokenKind::RightParenthesis);
        return;
    }
    OwnedArray<TypeSyntax *> parameters;
    while (!at(TokenKind::RightParenthesis) && !at(TokenKind::End)) {
        parameters.push_back(parameter_of_bound());
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightParenthesis);
    tuple->elements = unit.pool.list(parameters);
    if (take(TokenKind::Arrow)) {
        const char *where = "the return type of `Fn` trait bounds";
        if (!no_impl_in && opaques && !matching &&
            unit.has_feature(*scope->root(), "impl_trait_in_fn_trait_return"))
            where = nullptr;
        returned = type_in(where, false);
    }
    TypeBinding binding{.name = unit.intern("Output"),
                        .at = returned->at,
                        .type = returned,
                        .is_made = true};
    s.has_arguments = s.is_parenthesized = true;
    s.arguments = unit.pool.list(&tuple, 1);
    s.bindings = unit.pool.list(&binding, 1);
}

/* what e is, without the braces around it */
static Expression *in_braces(Expression *e)
{
    while (e->kind == Expression::Kind::Block && e->block &&
           e->block->statements.empty() && e->block->tail)
        e = e->block->tail;
    return e;
}

/* gca_macroless_args: whether a type's constant is made of its parts though no
   gca!() says so; what computes one is evaluated as ever */
static bool is_made_of_parts(const Expression &e)
{
    switch (e.kind) {
    case Expression::Kind::Integer:
    case Expression::Kind::Bool:
    case Expression::Kind::Character:
    case Expression::Kind::Path:
    case Expression::Kind::Call:
    case Expression::Kind::Tuple:
    case Expression::Kind::Array:
    case Expression::Kind::Struct:
        return true;
    default:
        return false;
    }
}

/* gca_min_const_items: what a type may have without a `const {}` around it,
   as it is made of it and not evaluated (rustc's
   lower_expr_to_const_arg_direct); false: refused */
bool Parser::require_direct(const Expression &e)
{
    bool is_direct = true;
    switch (e.kind) {
    case Expression::Kind::Integer:
    case Expression::Kind::Float:
    case Expression::Kind::Bool:
    case Expression::Kind::Character:
    case Expression::Kind::String:
    case Expression::Kind::ByteString:
    case Expression::Kind::CString:
    case Expression::Kind::Path:
    case Expression::Kind::Constant:
        return true;
    case Expression::Kind::Negate:
        if (e.left->kind == Expression::Kind::Integer)
            return true;
        break;
    case Expression::Kind::Call:
        if (e.left->kind != Expression::Kind::Path)
            break;
        for (const Expression *item : e.items)
            is_direct = require_direct(*item) && is_direct;
        return is_direct;
    case Expression::Kind::Tuple:
    case Expression::Kind::Array:
        for (const Expression *item : e.items)
            is_direct = require_direct(*item) && is_direct;
        return is_direct;
    case Expression::Kind::Struct:
        for (const FieldValue &field : e.fields)
            is_direct = require_direct(*field.value) && is_direct;
        return is_direct;
    case Expression::Kind::Block:
        if (e.block->statements.empty() && e.block->tail)
            return require_direct(*e.block->tail);
        break;
    default:
        break;
    }
    refuse(e.at, nullptr,
           "complex const arguments must be placed inside of a `const` block");
    return false;
}

Expression *Parser::constant_argument(bool is_operand)
{
    Expression *e = expression_with_tokens(is_operand);
    if (!scope->in_core && !matching && !failed &&
        unit.has_feature(*scope->root(), "gca_macroless_args") &&
        is_made_of_parts(*in_braces(e))) {
        in_braces(e)->is_of_type = true;
        e->is_complex = !require_direct(*e);
    }
    return e;
}

/* the tokens from there on, with what the macros' calls that are in
   calls_read since then became for what they were given */
List<Token> Parser::tokens_read(uint32_t from, size_t calls)
{
    const List<Token> whole{.items = tokens.items + from,
                            .count = position - from};
    if (calls == calls_read.size())
        return unit.kept(whole);
    OwnedArray<Token> all;
    OwnedArray<List<Token>> parts;
    parts.push_back(whole);
    for (size_t i = calls; i < calls_read.size(); i++)
        parts.push_back(calls_read[i].made);
    for (const List<Token> &part : parts)
        for (const Token &t : part) {
            bool is_given = false;
            for (size_t i = calls; i < calls_read.size(); i++) {
                const List<Token> &given = calls_read[i].given;
                is_given = is_given || (&t >= given.items &&
                                        &t < given.items + given.count);
            }
            if (!is_given)
                all.push_back(t);
        }
    return unit.pool.list(all);
}

/* a type's constant, or a discriminant, with its tokens */
Expression *Parser::expression_with_tokens(bool is_operand)
{
    const uint32_t from = position;
    const size_t calls = calls_read.size();
    constants_read++;
    Expression *e = nullptr;
    const char *const was_in = std::exchange(no_impl_in, "paths");
    const bool was_nested = std::exchange(is_nested_impl, false);
    if (is_operand)
        e = unary();
    else
        e = expression();
    no_impl_in = was_in;
    is_nested_impl = was_nested;
    e->add_more(unit.pool).written = tokens_read(from, calls);
    if (!--constants_read)
        calls_read.clear();
    return e;
}

/* `A + Send`, before 2021: t is the A */
void Parser::bare_object(TypeSyntax &t)
{
    if (t.kind != TypeSyntax::Kind::Path || !at(TokenKind::Plus) ||
        scope->edition >= 2021)
        return;
    advance();
    t.kind = TypeSyntax::Kind::Object;
    t.bounds = unit.pool.list(&t.path, 1);
    bounds(t.bounds, t.may_be_unsized);
    outlived_by(t);
}

/* a type, or a const parameter's value: a literal or a block
   (reference.items.generics.const.argument) */
TypeSyntax *Parser::generic_argument()
{
    const bool is_direct = at_word("gca") && ahead(1).kind == TokenKind::Not;
    if (!at_pattern_literal() && !at(TokenKind::LeftBrace) &&
        !at(TokenKind::Const) && !is_direct) {
        TypeSyntax *made = type();
        bare_object(*made);
        return made;
    }
    auto *t = unit.pool.make<TypeSyntax>();
    t->kind = TypeSyntax::Kind::Constant;
    t->at = current.at;
    t->length = constant_argument(true);
    return t;
}

/* (A<Item = B> is for bounds) */
void Parser::refuse_bindings(const PathSegment &s)
{
    if (matching || failed)
        return;
    for (const TypeBinding &b : s.bindings)
        refuse(b.at, "E0229",
               "associated item constraints are not allowed here");
}

void Parser::generic_arguments(PathSegment &s)
{
    OwnedArray<TypeSyntax *> arguments;
    OwnedArray<TypeBinding> bindings;
    OwnedArray<Lifetime> named;
    if (at(TokenKind::ShiftLeft))
        split(TokenKind::Less);
    else
        expect(TokenKind::Less);
    s.has_arguments = true;
    while (!at(TokenKind::Greater) && !at(TokenKind::ShiftRight) &&
           !at(TokenKind::ShiftRightEqual) && !at(TokenKind::GreaterEqual) &&
           !at(TokenKind::End)) {
        /* Add<Output = T> */
        if (at_associated(TokenKind::Equal)) {
            TypeBinding binding{.name = current.name, .at = current.at};
            advance();
            take(TokenKind::PathSeparator);
            if (at(TokenKind::Less)) {
                PathSegment own;
                generic_arguments(own);
                refuse_bindings(own);
                binding.arguments = own.arguments;
                binding.lifetimes = own.lifetimes;
            }
            expect(TokenKind::Equal);
            const bool was_nested = std::exchange(is_nested_impl, false);
            binding.type = generic_argument();
            is_nested_impl = was_nested;
            if (binding.type->kind == TypeSyntax::Kind::Constant)
                gate(binding.at, "gca_min_const_items",
                     "associated const equality is incomplete");
            bindings.push_back(binding);
        } else if (at_associated(TokenKind::Colon)) {
            /* (<I as A<T>>::Item: what is written so far is A's) */
            s.lifetimes = unit.pool.list(named);
            s.arguments = unit.pool.list(arguments);
            associated_bounds(s);
        } else if (at(TokenKind::Lifetime)) {
            named.push_back(lifetime());
        } else {
            arguments.push_back(generic_argument());
        }
        if (!take(TokenKind::Comma))
            break;
    }
    if (!take_greater())
        fail(">");
    s.lifetimes = unit.pool.list(named);
    s.arguments = unit.pool.list(arguments);
    s.bindings = unit.pool.list(bindings);
}

/* how many tokens behind the current one `<...>` ends, if that is next; 0: it
   is not one that a bound's name has */
uint32_t Parser::behind_arguments(bool &has_equal) const
{
    uint32_t n = 1, within = 1;
    if (ahead(1).kind == TokenKind::PathSeparator &&
        ahead(2).kind == TokenKind::Less)
        n++;
    if (ahead(n).kind != TokenKind::Less)
        return 1;
    n++;
    while (within) {
        switch (ahead(n).kind) {
        case TokenKind::Less:
            within++;
            break;
        case TokenKind::ShiftLeft:
            within += 2;
            break;
        case TokenKind::Greater:
            within--;
            break;
        case TokenKind::ShiftRight:
            if (within < 2)
                return 0;
            within -= 2;
            break;
        case TokenKind::GreaterEqual:
            /* (A<B<C>=D>: the `=` is of this one) */
            has_equal = true;
            if (--within)
                return 0;
            return n;
        case TokenKind::ShiftRightEqual:
            has_equal = true;
            if (within != 2)
                return 0;
            return n;
        case TokenKind::End:
        case TokenKind::Semicolon:
            return 0;
        case TokenKind::LeftBrace:
        case TokenKind::LeftBracket:
            n = closing(position + n) - position;
            break;
        default:
            break;
        }
        n++;
    }
    return n;
}

/* `Item: ` or `Item<T>: `; or with = */
bool Parser::at_associated(TokenKind after) const
{
    if (!at(TokenKind::Identifier))
        return false;
    bool has_equal = false;
    uint32_t n = behind_arguments(has_equal);
    /* f(..): A (return_type_notation) */
    if (after == TokenKind::Colon &&
        ahead(1).kind == TokenKind::LeftParenthesis &&
        ahead(2).kind == TokenKind::DotDot)
        n = 4;
    if (has_equal)
        return n && after == TokenKind::Equal;
    return ahead(n).kind == after;
}

/* Iterator<Item: A>, in a bound of T: <T as Iterator>::Item: A
   (reference.paths.generic.assoc-bounds) */
void Parser::associated_bounds(PathSegment &s)
{
    if (!of_associated) {
        /* (it is for the bounds that a trait makes) */
        if (!matching)
            refuse(current.at, "E0229",
                   "associated item constraints are not allowed here");
        while (!take(TokenKind::Colon) && !at(TokenKind::End))
            advance();
        List<Path *> of_none;
        bool unused = false;
        bounds(of_none, unused);
        return;
    }
    if (ahead(1).kind == TokenKind::LeftParenthesis) {
        /* Iterator<next(..): A> */
        while (!take(TokenKind::Colon))
            advance();
        List<Path *> of_result;
        bool unused = false;
        bounds(of_result, unused);
        return;
    }
    auto *named = unit.pool.make<TypeSyntax>();
    auto *of_trait = unit.pool.make<Path>();
    named->kind = TypeSyntax::Kind::Path;
    named->at = of_trait->at = current.at;
    if (leading)
        *of_trait = *leading;
    of_trait->scope = scope;
    OwnedArray<PathSegment> segments;
    for (const PathSegment &before : of_trait->segments)
        segments.push_back(before);
    segments.push_back(s);
    segments.back().bindings = {};
    of_trait->segments = unit.pool.list(segments);
    named->path = unit.pool.make<Path>();
    named->path->at = current.at;
    named->path->scope = scope;
    named->path->of = bounded_type;
    named->path->as_trait = of_trait;
    PathSegment name{.name = current.name, .at = current.at};
    advance();
    take(TokenKind::PathSeparator);
    if (at(TokenKind::Less))
        generic_arguments(name);
    expect(TokenKind::Colon);
    named->path->segments = unit.pool.list(&name, 1);
    predicate_of(named, *of_associated);
}

PathSegment Parser::segment(bool in_expression)
{
    PathSegment s;
    s.at = current.at;
    if (at(TokenKind::DollarCrate)) {
        s.name = unit.intern("crate");
        advance();
    } else if (at(TokenKind::SelfType) || at(TokenKind::SelfValue) ||
               at(TokenKind::Crate) || at(TokenKind::Super)) {
        s.name = unit.intern(token_spelling(current.kind));
        advance();
    } else {
        s.name = identifier();
    }
    bool turbofish =
        at(TokenKind::PathSeparator) && (ahead(1).kind == TokenKind::Less ||
                                         ahead(1).kind == TokenKind::ShiftLeft);
    if (turbofish)
        advance();
    if (turbofish ||
        (!in_expression && (at(TokenKind::Less) || at(TokenKind::ShiftLeft))))
        generic_arguments(s);
    else if (!in_expression && at(TokenKind::LeftParenthesis))
        function_arguments(s);
    return s;
}

Module *crate_of(const Unit &unit, Location at)
{
    /* (a procedural macro's own, but at the call, is of the macro's crate) */
    const Expansion *in = &unit.expansions[at.expansion];
    while (in->outside && (!in->macro->program || in->is_transparent))
        in = &unit.expansions[in->outside];
    return in->macro->scope->root();
}

/* what is before a path's segments: `::`, `<T as Trait>::` */
void Parser::begin_path(Path &into)
{
    Path *const p = &into;
    if (at(TokenKind::DollarCrate))
        p->macro_crate = crate_of(unit, current.at);
    if (at(TokenKind::Less) || at(TokenKind::ShiftLeft)) {
        if (at(TokenKind::ShiftLeft))
            split(TokenKind::Less);
        else
            advance();
        const char *const was_in = std::exchange(no_impl_in, "paths");
        p->of = type();
        if (take(TokenKind::As))
            p->as_trait = path(false);
        if (p->as_trait)
            p->as_trait->is_qualifier = true;
        if (p->as_trait)
            refuse_bindings(p->as_trait->last());
        no_impl_in = was_in;
        if (!take_greater())
            fail(">");
        expect(TokenKind::PathSeparator);
    } else {
        p->is_global = take(TokenKind::PathSeparator);
        /* (::core::marker::ConstParamTy_) */
        p->is_made = p->is_global && is_deriving;
    }
    p->is_made = p->is_made || p->at.at >= unit.made_from;
}

Path *Parser::path(bool in_expression)
{
    auto *p = unit.pool.make<Path>();
    p->at = current.at;
    p->scope = scope;
    OwnedArray<PathSegment> segments;
    if (at(TokenKind::OpenGroup)) {
        if (current.fragment != Fragment::Path &&
            current.fragment != Fragment::Type)
            fail("a path");
        advance();
        p = path(false);
        expect(TokenKind::CloseGroup);
        return p;
    }
    begin_path(*p);
    const Path *around = leading;
    do {
        /* (associated_bounds() names the trait again) */
        p->segments = unit.pool.list(segments);
        leading = p;
        segments.push_back(segment(in_expression));
    } while (take(TokenKind::PathSeparator));
    leading = around;
    p->segments = unit.pool.list(segments);
    unit.note_crate(scope, segments[0].name);
    return p;
}

/* ---- patterns ---- */

Pattern *Parser::pattern()
{
    Location start = current.at;
    take(TokenKind::Or);
    Pattern *first = pattern_alternative();
    if (!at(TokenKind::Or))
        return first;
    OwnedArray<Pattern *> alternatives;
    alternatives.push_back(first);
    while (take(TokenKind::Or))
        alternatives.push_back(pattern_alternative());
    auto *p = unit.pool.make<Pattern>();
    p->kind = Pattern::Kind::Or;
    p->at = start;
    p->alternatives = unit.pool.list(alternatives);
    return p;
}

static bool begins_literal(const Token &t)
{
    switch (t.kind) {
    case TokenKind::OpenGroup:
        return t.fragment == Fragment::Literal ||
               t.fragment == Fragment::Expression;
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::String:
    case TokenKind::ByteString:
    case TokenKind::CString:
    case TokenKind::Character:
    case TokenKind::Byte:
    case TokenKind::True:
    case TokenKind::False:
    case TokenKind::Minus:
        return true;
    default:
        return false;
    }
}

bool Parser::at_pattern_literal() const
{
    return begins_literal(current);
}

static bool begins_path(const Token &t)
{
    switch (t.kind) {
    case TokenKind::OpenGroup:
        return t.fragment == Fragment::Path;
    case TokenKind::Identifier:
    case TokenKind::PathSeparator:
    case TokenKind::Less:
    case TokenKind::ShiftLeft:
    case TokenKind::Crate:
    case TokenKind::DollarCrate:
    case TokenKind::SelfValue:
    case TokenKind::SelfType:
    case TokenKind::Super:
        return true;
    default:
        return false;
    }
}

/* `..9`, `..MAX`, and not the `..` that stands for other fields */
bool Parser::at_range_to() const
{
    const Token &next = ahead(1);
    return at(TokenKind::DotDot) && (begins_literal(next) || begins_path(next));
}

/* what a macro was given as an expression is a pattern only if it is a literal
   or a constant block */
bool Parser::at_other_expression() const
{
    uint32_t next = 0;
    while (ahead(next).kind == TokenKind::OpenGroup &&
           (ahead(next).fragment == Fragment::Expression ||
            ahead(next).fragment == Fragment::Literal))
        next++;
    if (!next)
        return false;
    if (ahead(next).kind == TokenKind::Const)
        return false;
    if (ahead(next).kind == TokenKind::Minus)
        next++;
    return !begins_literal(ahead(next)) ||
           ahead(next + 1).kind != TokenKind::CloseGroup;
}

/* a literal or a range from one */
Pattern *Parser::pattern_literal()
{
    if (at_other_expression()) {
        auto *any = unit.pool.make<Pattern>();
        any->kind = Pattern::Kind::Wildcard;
        any->at = current.at;
        unit.error(current.at, nullptr,
                   "arbitrary expressions aren't allowed in patterns");
        skip_tree();
        return any;
    }
    auto *p = unit.pool.make<Pattern>();
    p->kind = Pattern::Kind::Literal;
    p->at = current.at;
    if (!at(TokenKind::DotDotEqual) && !at(TokenKind::DotDot))
        p->first = unary();
    range_end(p);
    return p;
}

/* p a range, if one follows its first literal or path */
void Parser::range_end(Pattern *p)
{
    if (at(TokenKind::DotDotEqual) || at(TokenKind::DotDot) ||
        at(TokenKind::DotDotDot)) {
        p->kind = Pattern::Kind::Range;
        p->excludes_last = at(TokenKind::DotDot);
        if (at(TokenKind::DotDotDot) && !matching)
            unit.lint(Lint::RangesWithDots, current.at,
                      "`...` range patterns are deprecated");
        advance();
        if (at_pattern_literal() || begins_path(current))
            p->last = unary();
    }
}

void Parser::field_patterns(Pattern *p, TokenKind end)
{
    OwnedArray<FieldPattern> fields;
    bool named = end == TokenKind::RightBrace;
    size_t before_rest = 0;
    const bool was_in_slice = in_slice_pattern;
    in_slice_pattern = end == TokenKind::RightBracket;
    while (!at(end) && !at(TokenKind::End)) {
        const uint32_t from = position;
        const bool is_left_out =
            named && attributes(Around::PatternField).is_left_out;
        FieldPattern f;
        f.at = current.at;
        /* (`..` is no field) */
        if (position != from && at(TokenKind::DotDot))
            fail("an identifier");
        f.position = fields.size();
        const bool is_rest = at(TokenKind::DotDot) && !at_range_to();
        if (is_rest && p->has_rest)
            fail(token_spelling(end));
        if (is_rest) {
            advance();
            p->has_rest = true;
            if (!at(end) && !take(TokenKind::Comma))
                fail(token_spelling(end));
            if (named)
                break;
            before_rest = fields.size();
            continue;
        }
        if (named && (at(TokenKind::Identifier) || at(TokenKind::Integer)) &&
            ahead(1).kind == TokenKind::Colon) {
            f.name = field_name();
            advance();
            f.pattern = pattern();
        } else if (named) {
            /* { x }: { x: x } */
            const bool is_boxed = at_word("box") && !is_after_name(1);
            if (is_boxed) {
                gate(current.at, "box_patterns",
                     "box pattern syntax is experimental");
                advance();
            }
            f.pattern = pattern_path();
            f.name = f.pattern->name;
            f.pattern->is_of_field = true;
            if (f.pattern->kind != Pattern::Kind::Binding)
                fail("a field name");
            if (is_boxed) {
                auto *boxed = unit.pool.make<Pattern>();
                boxed->at = f.at;
                boxed->kind = Pattern::Kind::Dereferenced;
                boxed->element = f.pattern;
                f.pattern = boxed;
            }
        } else {
            f.pattern = pattern();
            /* (p if a) */
            if (at(TokenKind::If))
                gate(current.at, "guard_patterns",
                     "guard patterns are experimental");
            if (take(TokenKind::If)) {
                if (!matching)
                    unsupported("a guard inside a pattern");
                condition();
            }
        }
        f.is_rest = f.pattern->is_rest;
        if (f.is_rest && p->has_rest)
            fail(token_spelling(end));
        p->has_rest = p->has_rest || f.is_rest;
        if (!is_left_out)
            fields.push_back(f);
        if (f.is_rest)
            before_rest = fields.size();
        if (named && !take(TokenKind::Comma))
            break;
        if (!named && !list_goes_on(end))
            break;
    }
    in_slice_pattern = was_in_slice;
    expect(end);
    if (p->has_rest && !named)
        for (size_t i = before_rest; i < fields.size(); i++)
            fields[i].from_end = static_cast<uint32_t>(fields.size() - i);
    p->fields = unit.pool.list(fields);
}

/* a name with ref, mut or @, or a path and its fields */
Pattern *Parser::pattern_path()
{
    auto *p = unit.pool.make<Pattern>();
    p->at = current.at;
    p->kind = Pattern::Kind::Binding;
    /* (mut ref: a binding that may change, of a reference) */
    p->is_mutable = take(TokenKind::Mut);
    p->by_reference = take(TokenKind::Ref);
    if (p->is_mutable && p->by_reference)
        gate(p->at, "mut_ref",
             "mutable by-reference bindings are experimental");
    if (p->by_reference)
        p->reference_mutable = take(TokenKind::Mut);
    TokenKind after = ahead(1).kind;
    bool lone = after != TokenKind::PathSeparator &&
                after != TokenKind::LeftParenthesis &&
                after != TokenKind::LeftBrace && !at_bang(1) &&
                after != TokenKind::DotDotEqual && after != TokenKind::DotDot &&
                after != TokenKind::DotDotDot;
    if (p->by_reference || p->is_mutable ||
        (at(TokenKind::Identifier) && lone)) {
        p->name_at = current.at;
        p->name = identifier();
        p->is_rest = in_slice_pattern && at(TokenKind::At) &&
                     ahead(1).kind == TokenKind::DotDot;
        if (p->is_rest)
            advance();
        if (p->is_rest)
            advance();
        else if (take(TokenKind::At)) {
            pattern_place.keeps_alternatives = true;
            p->element = pattern_alternative();
        }
        return p;
    }
    p->kind = Pattern::Kind::Path;
    p->path = path(true);
    if (at_bang(0))
        return macro_pattern(p->path);
    if (at(TokenKind::LeftParenthesis) || at(TokenKind::LeftBrace))
        gate_qualified(*p->path);
    if (take(TokenKind::LeftParenthesis)) {
        p->kind = Pattern::Kind::TupleStruct;
        field_patterns(p, TokenKind::RightParenthesis);
    } else if (take(TokenKind::LeftBrace)) {
        p->kind = Pattern::Kind::Struct;
        field_patterns(p, TokenKind::RightBrace);
    } else if (at(TokenKind::DotDotEqual) || at(TokenKind::DotDot) ||
               at(TokenKind::DotDotDot)) {
        p->first = unit.pool.make<Expression>();
        p->first->kind = Expression::Kind::Path;
        p->first->at = p->at;
        p->first->path = p->path;
        range_end(p);
    }
    return p;
}

/* the token n ahead goes on after a name that is a pattern, or follows one */
bool Parser::is_after_name(uint32_t n) const
{
    switch (ahead(n).kind) {
    case TokenKind::Identifier:
    case TokenKind::LeftParenthesis:
    case TokenKind::LeftBracket:
    case TokenKind::And:
    case TokenKind::AndAnd:
    case TokenKind::Ref:
    case TokenKind::Mut:
    case TokenKind::True:
    case TokenKind::False:
    case TokenKind::Integer:
    case TokenKind::String:
    case TokenKind::Minus:
    case TokenKind::OpenGroup:
        return false;
    default:
        return true;
    }
}

bool matches_nothing(const Pattern &p)
{
    if (p.is_never || (p.element && matches_nothing(*p.element)))
        return true;
    bool has_one = false;
    for (const FieldPattern &f : p.fields)
        has_one = has_one || matches_nothing(*f.pattern);
    if (p.alternatives.empty())
        return has_one;
    bool all = true;
    for (const Pattern *alternative : p.alternatives)
        all = all && matches_nothing(*alternative);
    return all;
}

Pattern *Parser::pattern_alternative()
{
    auto *p = unit.pool.make<Pattern>();
    p->at = current.at;
    const uint32_t from = position;
    const PatternPlace place = std::exchange(pattern_place, {});
    constexpr uint32_t deepest = 200;
    if (inner_depth > deepest || port::stack_guard_low()) {
        unsupported("a pattern nested this deep");
        return p;
    }
    inner_depth++;
    if (at(TokenKind::OpenGroup) &&
        (current.fragment == Fragment::Pattern ||
         current.fragment == Fragment::PatternAlternative)) {
        advance();
        p = pattern();
        expect(TokenKind::CloseGroup);
    } else if (at_word("_") ||
               (matching && at(TokenKind::DotDot) && !at_range_to())) {
        advance();
    } else if (take(TokenKind::Not)) {
        gate(p->at, "never_patterns", "`!` patterns are experimental");
        p->is_never = true;
    } else if (at_word("box") && !is_after_name(1)) {
        gate(p->at, "box_patterns", "box pattern syntax is experimental");
        advance();
        p->kind = Pattern::Kind::Dereferenced;
        pattern_place = {.keeps_alternatives = true, .keeps_mutable = true};
        p->element = pattern_alternative();
    } else if (at(TokenKind::AndAnd) || at(TokenKind::And)) {
        p->kind = Pattern::Kind::Reference;
        if (at(TokenKind::AndAnd))
            split(TokenKind::And);
        else
            advance();
        p->is_mutable = take(TokenKind::Mut);
        pattern_place = {.keeps_alternatives = true, .keeps_mutable = true};
        p->element = pattern_alternative();
    } else if (take(TokenKind::LeftParenthesis)) {
        p->kind = Pattern::Kind::Tuple;
        uint32_t start = position;
        field_patterns(p, TokenKind::RightParenthesis);
        /* (p): p itself */
        bool comma = position >= 2 && position > start &&
                     tokens[position - 2].kind == TokenKind::Comma;
        if (p->fields.count == 1 && !p->has_rest && !comma) {
            p = p->fields[0].pattern;
            check_parentheses(from, *p, place);
        }
    } else if (at(TokenKind::LeftBracket)) {
        advance();
        p->kind = Pattern::Kind::Slice;
        field_patterns(p, TokenKind::RightBracket);
    } else if (at_pattern_literal() || at(TokenKind::DotDotEqual) ||
               at_range_to()) {
        p = pattern_literal();
    } else {
        p = pattern_path();
    }
    inner_depth--;
    return p;
}

} // namespace rust

} // extern "C++"
