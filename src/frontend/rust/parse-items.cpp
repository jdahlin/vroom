/*
 * parse-items.cpp: the parser's items, their attributes and generics
 * (reference.items, .attributes).
 */
#include <array>

#include "intrinsics.h"
#include "parser.h"

namespace rust
{

/* by Intrinsic, from its second */
static constexpr auto intrinsic_names = std::to_array<const char *>({
    "__wrapping_add",   "__wrapping_sub",  "__wrapping_mul", "__add_overflows",
    "__sub_overflows",  "__mul_overflows", "__count_ones",   "__leading_zeros",
    "__trailing_zeros", "__sqrt",          "__size_of",      "__align_of",
    "__length",         "__data",          "__make_slice",   "__transmute",
    "__offset",         "__equal_parts",   "__clone_parts",  "__format_parts",
});
static_assert(intrinsic_names.size() + 1 ==
              static_cast<size_t>(Intrinsic::Count));

static Intrinsic intrinsic_named(const Unit &unit, Name name)
{
    for (size_t i = 0; i < intrinsic_names.size(); i++)
        if (unit.is_named(name, intrinsic_names[i]))
            return static_cast<Intrinsic>(i + 1);
    return Intrinsic::None;
}

/* ---- attributes ---- */

/* what is said of code that this compiler does the same without */
static constexpr auto hints = std::to_array<const char *>(
    {"inline", "cold", "allow", "warn", "deny", "forbid", "expect", "must_use",
     "doc", "track_caller", "rustfmt"});

/* the rest of an attribute, up to its ] */
void Parser::skip_attribute_arguments()
{
    uint32_t open = 0;
    while (!at(TokenKind::End) && (open || !at(TokenKind::RightBracket))) {
        if (at(TokenKind::LeftBracket) || at(TokenKind::LeftParenthesis))
            open++;
        if (at(TokenKind::RightBracket) || at(TokenKind::RightParenthesis))
            open--;
        advance();
    }
}

struct DeriveRow {
    const char *name;
    uint32_t flag;
};
static constexpr auto derives = std::to_array<DeriveRow>({
    {.name = "Debug", .flag = derive::Debug},
    {.name = "Clone", .flag = derive::Clone},
    {.name = "Copy", .flag = derive::Copy},
    {.name = "PartialEq", .flag = derive::PartialEq},
    /* (it adds no method) */
    {.name = "Eq", .flag = 0},
});

Attributes Parser::attributes()
{
    Attributes given;
    while (at(TokenKind::Hash)) {
        advance();
        expect(TokenKind::LeftBracket);
        /* #[unsafe(no_mangle)] */
        bool wrapped = take(TokenKind::Unsafe);
        if (wrapped)
            expect(TokenKind::LeftParenthesis);
        Location where = current.at;
        Name name = identifier();
        if (unit.is_named(name, "derive")) {
            expect(TokenKind::LeftParenthesis);
            while (at(TokenKind::Identifier)) {
                const DeriveRow *found = nullptr;
                for (const DeriveRow &row : derives)
                    if (unit.is_named(current.name, row.name))
                        found = &row;
                if (!found) {
                    unsupported("deriving this trait");
                    return given;
                }
                given.derives |= found->flag;
                advance();
                if (!take(TokenKind::Comma))
                    break;
            }
            expect(TokenKind::RightParenthesis);
        } else if (unit.is_named(name, "no_mangle")) {
            given.keeps_name = true;
        } else if (unit.is_named(name, "repr")) {
            /* (every struct is laid out as C's: layout.cpp) */
            expect(TokenKind::LeftParenthesis);
            if (!at_word("C")) {
                unsupported("this representation");
                return given;
            }
            advance();
            given.is_c = true;
            expect(TokenKind::RightParenthesis);
        } else {
            bool known = false;
            for (const char *hint : hints)
                known = known || unit.is_named(name, hint);
            if (!known && !failed)
                unit.error(where, nullptr,
                           "the attribute `%.*s` is not supported yet",
                           unit.length_of(name), unit.text_of(name));
            skip_attribute_arguments();
        }
        if (wrapped)
            expect(TokenKind::RightParenthesis);
        expect(TokenKind::RightBracket);
    }
    return given;
}

/* #![...] at the crate's start */
void Parser::inner_attributes()
{
    while (at(TokenKind::Hash) && ahead(1).kind == TokenKind::Not) {
        advance();
        advance();
        expect(TokenKind::LeftBracket);
        Location where = current.at;
        Name name = identifier();
        bool known = false;
        for (const char *hint : hints)
            known = known || unit.is_named(name, hint);
        if (unit.is_named(name, "no_main"))
            unit.no_main = true;
        else if (!known && !failed)
            unit.error(where, nullptr,
                       "the attribute `%.*s` is not supported yet",
                       unit.length_of(name), unit.text_of(name));
        skip_attribute_arguments();
        expect(TokenKind::RightBracket);
    }
}

/* ---- generics ---- */

/* A + B + 'a, after the colon */
void Parser::bounds(List<Path *> &out)
{
    OwnedArray<Path *> found;
    for (Path *p : out)
        found.append(p);
    do {
        if (take(TokenKind::Lifetime))
            continue;
        if (take(TokenKind::Question)) { /* ?Sized */
            path(false);
            continue;
        }
        if (at(TokenKind::LeftBrace) || at(TokenKind::Comma))
            break;
        found.append(path(false));
    } while (take(TokenKind::Plus));
    out = unit.pool.list(found);
}

List<Generic> Parser::generics()
{
    OwnedArray<Generic> found;
    if (!take(TokenKind::Less))
        return {};
    while (!at(TokenKind::Greater) && !at(TokenKind::End)) {
        if (take(TokenKind::Lifetime)) {
            if (take(TokenKind::Colon)) {
                while (take(TokenKind::Lifetime))
                    take(TokenKind::Plus);
            }
        } else if (at(TokenKind::Const)) {
            unsupported("a const generic parameter");
        } else {
            Generic g;
            g.at = current.at;
            g.name = identifier();
            if (take(TokenKind::Colon))
                bounds(g.bounds);
            found.append(g);
        }
        if (!take(TokenKind::Comma))
            break;
    }
    if (!take_greater())
        fail(">");
    return unit.pool.list(found);
}

/* where T: A, ...: the bounds added to T's */
void Parser::where_clause(List<Generic> &of)
{
    if (!take(TokenKind::Where))
        return;
    while (!at(TokenKind::LeftBrace) && !at(TokenKind::Semicolon) &&
           !at(TokenKind::End)) {
        Location where = current.at;
        Generic *named = nullptr;
        if (at(TokenKind::Identifier) && ahead(1).kind == TokenKind::Colon)
            for (Generic &g : of)
                if (g.name == current.name)
                    named = &g;
        if (!named) {
            if (!failed)
                unit.unsupported(where, "this where clause");
            fail("a type parameter");
            return;
        }
        advance();
        advance();
        bounds(named->bounds);
        if (!take(TokenKind::Comma))
            break;
    }
}

/* ---- functions ---- */

/* self, mut self, &self, &'a mut self, self: T */
void Parser::self_parameter(OwnedArray<Parameter> &out)
{
    Parameter p;
    p.pattern = unit.pool.make<Pattern>();
    p.pattern->kind = Pattern::Kind::Binding;
    p.pattern->at = current.at;
    auto *self_type = unit.pool.make<TypeSyntax>();
    self_type->kind = TypeSyntax::Kind::Path;
    self_type->at = current.at;
    self_type->path = unit.pool.make<Path>();
    self_type->path->at = current.at;
    PathSegment s{.name = unit.intern("Self"), .at = current.at};
    self_type->path->segments = unit.pool.list(&s, 1);
    p.type = self_type;
    if (take(TokenKind::And)) {
        take(TokenKind::Lifetime);
        p.type = unit.pool.make<TypeSyntax>();
        p.type->kind = TypeSyntax::Kind::Reference;
        p.type->at = self_type->at;
        p.type->element = self_type;
        p.type->is_mutable = take(TokenKind::Mut);
    } else {
        p.pattern->is_mutable = take(TokenKind::Mut);
    }
    p.pattern->name = unit.intern("self");
    expect(TokenKind::SelfValue);
    if (take(TokenKind::Colon))
        p.type = type();
    out.append(p);
}

void Parser::function_parameters(Function *f)
{
    OwnedArray<Parameter> parameters;
    expect(TokenKind::LeftParenthesis);
    uint32_t n = 0;
    if (at(TokenKind::And)) {
        n = 1;
        if (ahead(n).kind == TokenKind::Lifetime)
            n++;
    }
    if (ahead(n).kind == TokenKind::Mut)
        n++;
    if (ahead(n).kind == TokenKind::SelfValue) {
        self_parameter(parameters);
        f->has_self = true;
        if (!at(TokenKind::RightParenthesis))
            expect(TokenKind::Comma);
    }
    while (!at(TokenKind::RightParenthesis) && !at(TokenKind::End)) {
        if (take(TokenKind::DotDotDot)) {
            f->is_variadic = true;
            break;
        }
        Parameter p;
        p.pattern = pattern();
        expect(TokenKind::Colon);
        p.type = type();
        parameters.append(p);
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightParenthesis);
    f->parameters = unit.pool.list(parameters);
}

/* from `fn` on */
Function *Parser::function(bool in_block)
{
    auto *f = unit.pool.make<Function>();
    f->in_prelude = in_prelude;
    expect(TokenKind::Fn);
    f->at = current.at;
    f->name = identifier();
    f->generics = generics();
    function_parameters(f);
    if (take(TokenKind::Arrow))
        f->result = type();
    where_clause(f->generics);
    if (in_block && take(TokenKind::Semicolon))
        return f;
    f->body = block();
    return f;
}

/* extern "C" { fn f(...); static X: T; } */
void Parser::external_block()
{
    bool intrinsics = false;
    if (at(TokenKind::String)) {
        List<uint8_t> abi = current.text;
        intrinsics = in_prelude && abi.count == 9;
        if (!intrinsics && (abi.count != 1 || abi[0] != 'C'))
            unsupported("this calling convention");
        else
            advance();
    }
    expect(TokenKind::LeftBrace);
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        attributes();
        if (take(TokenKind::Pub) && take(TokenKind::LeftParenthesis)) {
            advance();
            expect(TokenKind::RightParenthesis);
        }
        bool is_safe = at_word("safe");
        if (is_safe || at(TokenKind::Unsafe))
            advance();
        if (take(TokenKind::Static)) {
            auto *c = unit.pool.make<Constant>();
            c->is_static = c->is_external = c->is_public = true;
            c->keeps_name = true;
            c->in_prelude = in_prelude;
            c->is_mutable = take(TokenKind::Mut);
            c->at = current.at;
            c->name = identifier();
            expect(TokenKind::Colon);
            c->annotation = type();
            expect(TokenKind::Semicolon);
            unit.constants.append(c);
            continue;
        }
        Function *f = function(true);
        f->is_unsafe = !is_safe;
        if (f->body)
            unit.error(f->at, nullptr,
                       "a function in an `extern` block has no body");
        if (intrinsics) {
            f->intrinsic = intrinsic_named(unit, f->name);
            VCHECK(f->intrinsic != Intrinsic::None);
        } else {
            f->is_c = f->keeps_name = f->is_public = true;
        }
        unit.functions.append(f);
    }
    expect(TokenKind::RightBrace);
}

/* ---- structs, enums ---- */

void Parser::variant_fields(Variant &v)
{
    OwnedArray<FieldSyntax> fields;
    TokenKind end = TokenKind::RightBrace;
    if (take(TokenKind::LeftParenthesis)) {
        v.shape = Variant::Shape::Tuple;
        end = TokenKind::RightParenthesis;
    } else if (take(TokenKind::LeftBrace)) {
        v.shape = Variant::Shape::Named;
    } else {
        return;
    }
    while (!at(end) && !at(TokenKind::End)) {
        attributes();
        if (take(TokenKind::Pub) && take(TokenKind::LeftParenthesis)) {
            advance();
            expect(TokenKind::RightParenthesis);
        }
        FieldSyntax f;
        f.at = current.at;
        if (v.shape == Variant::Shape::Named) {
            f.name = identifier();
            expect(TokenKind::Colon);
        }
        for (const FieldSyntax &other : fields)
            if (f.name && other.name == f.name)
                unit.error(f.at, "E0124", "field `%.*s` is already declared",
                           unit.length_of(f.name), unit.text_of(f.name));
        f.type = type();
        fields.append(f);
        if (!take(TokenKind::Comma))
            break;
    }
    expect(end);
    v.fields = unit.pool.list(fields);
}

void Parser::structure(const Attributes &given)
{
    auto *a = unit.pool.make<Adt>();
    a->in_prelude = in_prelude;
    a->derives = given.derives;
    a->at = current.at;
    a->name = identifier();
    a->generics = generics();
    where_clause(a->generics);
    Variant v{.name = a->name, .at = a->at};
    v.adt = a;
    bool braces = at(TokenKind::LeftBrace);
    variant_fields(v);
    if (!braces) {
        where_clause(a->generics);
        expect(TokenKind::Semicolon);
    }
    a->variants = unit.pool.list(&v, 1);
    unit.adts.append(a);
}

void Parser::enumeration(const Attributes &given)
{
    auto *a = unit.pool.make<Adt>();
    a->in_prelude = in_prelude;
    a->derives = given.derives;
    a->is_enum = true;
    a->is_c = given.is_c;
    a->at = current.at;
    a->name = identifier();
    a->generics = generics();
    where_clause(a->generics);
    expect(TokenKind::LeftBrace);
    OwnedArray<Variant> variants;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        attributes();
        Variant v;
        v.at = current.at;
        v.adt = a;
        v.index = variants.size();
        v.name = identifier();
        variant_fields(v);
        if (take(TokenKind::Equal))
            v.discriminant = expression();
        variants.append(v);
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightBrace);
    a->variants = unit.pool.list(variants);
    unit.adts.append(a);
}

/* ---- the others ---- */

/* after const or static */
void Parser::constant(bool is_public, const Attributes &given)
{
    auto *c = unit.pool.make<Constant>();
    c->is_static = tokens[position - 1].kind == TokenKind::Static;
    c->is_mutable = c->is_static && take(TokenKind::Mut);
    c->is_public = is_public;
    c->keeps_name = given.keeps_name;
    c->in_prelude = in_prelude;
    c->at = current.at;
    c->name = identifier();
    expect(TokenKind::Colon);
    c->annotation = type();
    expect(TokenKind::Equal);
    c->value = expression();
    expect(TokenKind::Semicolon);
    unit.constants.append(c);
}

/* after `type`; declared_only: a trait's, which its impls define */
Alias *Parser::alias(bool declared_only)
{
    auto *a = unit.pool.make<Alias>();
    a->at = current.at;
    a->name = identifier();
    a->generics = generics();
    if (declared_only) {
        List<Path *> unread;
        if (take(TokenKind::Colon))
            bounds(unread);
    } else {
        expect(TokenKind::Equal);
        a->type = type();
    }
    expect(TokenKind::Semicolon);
    return a;
}

/* a::b, a::{b, c::d}: the names at its ends (Unit::imports) */
void Parser::use_tree()
{
    if (take(TokenKind::LeftBrace)) {
        while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
            use_tree();
            if (!take(TokenKind::Comma))
                break;
        }
        expect(TokenKind::RightBrace);
        return;
    }
    if (take(TokenKind::SelfValue))
        return;
    if (at(TokenKind::Star)) {
        unsupported("a `use` of everything in a module");
        return;
    }
    PathSegment named{.name = current.name, .at = current.at};
    identifier();
    if (take(TokenKind::PathSeparator))
        use_tree();
    else if (at(TokenKind::As))
        unsupported("a `use` under another name");
    else
        unit.imports.append(named);
}

/* Enum::Variant, Enum::{A, B}, Enum::* */
void Parser::variant_imports()
{
    if (take(TokenKind::SelfValue) || take(TokenKind::Crate))
        expect(TokenKind::PathSeparator);
    VariantImport import{.of = {.name = current.name, .at = current.at}};
    identifier();
    expect(TokenKind::PathSeparator);
    bool is_list = take(TokenKind::LeftBrace);
    do {
        if (is_list && at(TokenKind::RightBrace))
            break;
        import.variant = {.name = current.name, .at = current.at};
        import.all = take(TokenKind::Star);
        if (!import.all)
            identifier();
        unit.variant_imports.append(import);
    } while (is_list && take(TokenKind::Comma));
    if (is_list)
        expect(TokenKind::RightBrace);
}

/* the names of core are in scope without it: only checked to exist */
void Parser::use_declaration()
{
    take(TokenKind::PathSeparator);
    if (!at_word("std") && !at_word("core")) {
        variant_imports();
        expect(TokenKind::Semicolon);
        return;
    }
    use_tree();
    expect(TokenKind::Semicolon);
}

void Parser::trait()
{
    auto *t = unit.pool.make<Trait>();
    t->at = current.at;
    t->name = identifier();
    if (at(TokenKind::Less))
        unsupported("a generic trait");
    if (take(TokenKind::Colon))
        bounds(t->supertraits);
    expect(TokenKind::LeftBrace);
    OwnedArray<Function *> functions;
    OwnedArray<Alias *> types;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        attributes();
        if (take(TokenKind::Type)) {
            types.append(alias(true));
            continue;
        }
        bool is_unsafe = take(TokenKind::Unsafe);
        if (at(TokenKind::Const))
            unsupported("an associated constant");
        Function *f = function(true);
        f->is_unsafe = is_unsafe;
        f->trait = t;
        functions.append(f);
    }
    expect(TokenKind::RightBrace);
    t->functions = unit.pool.list(functions);
    t->types = unit.pool.list(types);
    unit.traits.append(t);
}

void Parser::implementation()
{
    auto *i = unit.pool.make<Impl>();
    i->at = current.at;
    i->in_prelude = in_prelude;
    i->generics = generics();
    if (at(TokenKind::Not))
        unsupported("a negative impl");
    i->self_type = type();
    if (take(TokenKind::For)) {
        if (i->self_type->kind != TypeSyntax::Kind::Path) {
            unit.error(i->at, "E0404", "expected a trait before `for`");
        } else {
            i->trait_path = i->self_type->path;
            if (i->trait_path->last().has_arguments)
                unsupported("a generic trait");
        }
        i->self_type = type();
    }
    where_clause(i->generics);
    expect(TokenKind::LeftBrace);
    OwnedArray<Function *> functions;
    OwnedArray<Alias *> types;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        Attributes given = attributes();
        bool is_public = take(TokenKind::Pub);
        if (is_public && take(TokenKind::LeftParenthesis)) {
            advance();
            expect(TokenKind::RightParenthesis);
        }
        if (take(TokenKind::Type)) {
            types.append(alias(false));
            continue;
        }
        if (at(TokenKind::Const) && ahead(1).kind == TokenKind::Fn)
            advance();
        bool is_unsafe = take(TokenKind::Unsafe);
        if (at(TokenKind::Const))
            unsupported("an associated constant");
        Function *f = function(false);
        f->is_public = is_public;
        f->is_unsafe = is_unsafe;
        f->keeps_name = given.keeps_name;
        f->impl = i;
        for (const Function *other : functions)
            if (other->name == f->name)
                unit.error(f->at, "E0592",
                           "duplicate definitions with name `%.*s`",
                           unit.length_of(f->name), unit.text_of(f->name));
        functions.append(f);
    }
    expect(TokenKind::RightBrace);
    i->functions = unit.pool.list(functions);
    i->types = unit.pool.list(types);
    unit.impls.append(i);
}

void Parser::item()
{
    Attributes given = attributes();
    bool is_public = take(TokenKind::Pub);
    if (is_public && take(TokenKind::LeftParenthesis)) { /* pub(crate) */
        advance();
        expect(TokenKind::RightParenthesis);
    }
    if (at(TokenKind::Const) && ahead(1).kind != TokenKind::Identifier)
        advance(); /* const fn: any function */
    bool is_unsafe = false;
    if (at(TokenKind::Unsafe)) {
        advance();
        is_unsafe = true;
    }
    bool is_c = false;
    if (take(TokenKind::Extern)) {
        if (at(TokenKind::LeftBrace) || ahead(1).kind == TokenKind::LeftBrace) {
            external_block();
            return;
        }
        if (at(TokenKind::String)) {
            if (current.text.count != 1 || current.text[0] != 'C')
                unsupported("this calling convention");
            advance();
        }
        is_c = true;
    }
    if (at(TokenKind::Fn)) {
        Function *f = function(false);
        f->is_public = is_public;
        f->is_unsafe = is_unsafe;
        f->is_c = is_c;
        f->keeps_name = given.keeps_name;
        if (f->has_self)
            unit.error(f->at, nullptr,
                       "`self` parameter is only allowed in associated "
                       "functions");
        unit.functions.append(f);
        return;
    }
    TokenKind kind = current.kind;
    switch (kind) {
    case TokenKind::Struct:
        advance();
        structure(given);
        return;
    case TokenKind::Enum:
        advance();
        enumeration(given);
        return;
    case TokenKind::Const:
    case TokenKind::Static:
        advance();
        constant(is_public, given);
        return;
    case TokenKind::Type:
        advance();
        unit.aliases.append(alias(false));
        return;
    case TokenKind::Trait:
        advance();
        trait();
        return;
    case TokenKind::Impl:
        advance();
        implementation();
        return;
    case TokenKind::Mod:
        unsupported("a module");
        return;
    case TokenKind::Use:
        advance();
        use_declaration();
        return;
    case TokenKind::Async:
        unsupported("an async function");
        return;
    default:
        break;
    }
    if (at_word("union") || at_word("macro_rules"))
        unsupported("this item");
    else
        fail("an item");
}

void Parser::crate()
{
    inner_attributes();
    while (!at(TokenKind::End))
        item();
}

void parse(Unit &unit, const OwnedArray<Token> &tokens, bool in_prelude)
{
    Parser(unit, tokens, in_prelude).crate();
}

} // namespace rust
