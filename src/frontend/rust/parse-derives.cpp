/*
 * parse-derives.cpp: the traits that #[derive] writes an impl of, as text that
 * is read where the type is (reference.attributes.derive).  The others' are
 * made as their functions are lowered (lower-calls.cpp).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

namespace
{

/* the impl's text */
class ImplText
{
  public:
    /* conditions: the type's `where`, with the word */
    ImplText(const Unit &crate_unit, const Adt &type, List<Token> where)
        : unit(crate_unit), adt(type), conditions(where)
    {
        if (conditions.empty())
            return;
        conditions.items++;
        conditions.count--;
        if (!conditions.empty() &&
            conditions[conditions.count - 1].kind == TokenKind::Comma)
            conditions.count--;
    }

    void add(std::string_view text)
    {
        for (char c : text)
            out.push_back(static_cast<uint8_t>(c));
    }
    void add(Name name)
    {
        add({unit.text_of(name), static_cast<size_t>(unit.length_of(name))});
    }
    /* what is no keyword here, however it was written */
    void add_raw(Name name)
    {
        add("r#");
        add(name);
    }
    /* before, the i-th field's name or number, after */
    void add_field(std::string_view before, const Variant &v, uint32_t i,
                   std::string_view after)
    {
        add(before);
        if (v.shape == Variant::Shape::Named)
            add_raw(v.fields[i].name);
        else
            add_number(i);
        add(after);
    }
    void add_number(uint32_t n)
    {
        std::array<char, 16> text{};
        const int length = snprintf(text.data(), text.size(), "%u", n);
        add({text.data(), static_cast<size_t>(length)});
    }

    void begin(std::string_view trait, List<Token> generics);
    void add(List<Token> tokens)
    {
        append_text(unit, tokens.items, tokens.count, out);
        add(" ");
    }
    void add_replacing(List<Token> given, Name replaced);
    void add_bounds(List<Token> generics, Name parameter, Name replaced);
    void add_self(Name replaced);
    void add_from(List<Token> generics);
    void add_coercion(std::string_view trait, Name pointee,
                      List<Token> generics);
    void add_default(const Variant &v);
    void add_hash();

    OwnedArray<uint8_t> out;
    bool is_constant = false; /* `impl const` */
    bool has_bounds = true;   /* where T: trait, for each T */

  private:
    void hash_variant(const Variant &v);

    const Unit &unit;
    const Adt &adt;
    List<Token> conditions; /* without a comma at the end */
};

/* tokens with __S for the parameter replaced */
void ImplText::add_replacing(List<Token> given, Name replaced)
{
    uint32_t from = 0;
    for (uint32_t i = 0; i < given.count; i++) {
        if (given[i].kind != TokenKind::Identifier || given[i].name != replaced)
            continue;
        add(List<Token>{.items = given.items + from, .count = i - from});
        add("__S ");
        from = i + 1;
    }
    add(List<Token>{.items = given.items + from, .count = given.count - from});
}

/* the levels of brackets that t opens or closes, < and > too */
static int levels_of(const Token &t)
{
    switch (t.kind) {
    case TokenKind::Less:
    case TokenKind::LeftParenthesis:
    case TokenKind::LeftBracket:
        return 1;
    case TokenKind::Greater:
    case TokenKind::RightParenthesis:
    case TokenKind::RightBracket:
        return -1;
    case TokenKind::ShiftRight:
        return -2;
    default:
        return 0;
    }
}

/* what `generics`, which are written with the `<`, say of the parameter:
   `: A<T> + ?Sized` or nothing */
static List<Token> bounds_written(List<Token> generics, Name parameter)
{
    int depth = 0;
    uint32_t from = 0;
    for (uint32_t i = 0; i < generics.count; i++) {
        const Token &t = generics[i];
        if (from && depth == 1 &&
            (t.kind == TokenKind::Comma || t.kind == TokenKind::Equal))
            return {.items = generics.items + from, .count = i - from};
        depth += levels_of(t);
        if (from && depth <= 0)
            return {.items = generics.items + from, .count = i - from};
        if (depth == 1 && t.kind == TokenKind::Identifier &&
            t.name == parameter && i + 1 < generics.count &&
            generics[i + 1].kind == TokenKind::Colon)
            from = i + 1;
    }
    return {};
}

/* `parameter: ` what its bounds in `generics` say, with __S for `replaced` */
void ImplText::add_bounds(List<Token> generics, Name parameter, Name replaced)
{
    const List<Token> bounds = bounds_written(generics, parameter);
    if (bounds.empty())
        return;
    if (parameter == replaced)
        add("__S");
    else
        add_raw(parameter);
    add_replacing(bounds, replaced);
    if (bounds.items[bounds.count].kind == TokenKind::ShiftRight)
        add(">");
    add(", ");
}

/* A<T>, with __S for the parameter replaced */
void ImplText::add_self(Name replaced)
{
    add_raw(adt.name);
    if (adt.generics.empty() && adt.generics.lifetimes.empty())
        return;
    add("<");
    for (const LifetimeParameter &p : adt.generics.lifetimes) {
        add("'");
        add(p.name);
        add(",");
    }
    for (const Generic &g : adt.generics) {
        if (g.name == replaced)
            add("__S");
        else
            add_raw(g.name);
        add(",");
    }
    add(">");
}

/* of the one field, whose type is F: impl<T> From<F> for A<T> */
void ImplText::add_from(List<Token> generics)
{
    const Variant &v = adt.variants[0];
    add("impl ");
    add(generics);
    add("::core::convert::From<");
    add(v.fields[0].written);
    add("> for ");
    add_self({});
    add(" where ");
    add(conditions);
    add("{ fn from(value: ");
    add(v.fields[0].written);
    if (v.shape == Variant::Shape::Tuple) {
        add(") -> Self { Self(value) } }");
        return;
    }
    add(") -> Self { Self {");
    add_field("", v, 0, ": value } } }");
}

/* impl<T, __S: ?Sized> trait<A<__S>> for A<T> where T: Unsize<__S> { } */
void ImplText::add_coercion(std::string_view trait, Name pointee,
                            List<Token> generics)
{
    /* (up to the > and a comma before it) */
    uint32_t count = generics.count - 1;
    if (generics[count - 1].kind == TokenKind::Comma)
        count--;
    add("impl ");
    add(List<Token>{.items = generics.items, .count = count});
    if (generics[generics.count - 1].kind == TokenKind::ShiftRight)
        add(">");
    add(", __S: ?Sized> ");
    add(trait);
    add("<");
    add_self(pointee);
    add("> for ");
    add_self({});
    add(" where ");
    add_raw(pointee);
    add(": ::core::marker::Unsize<__S>, ");
    for (const Generic &g : adt.generics)
        if (!g.constant)
            add_bounds(generics, g.name, pointee);
    if (!conditions.empty()) {
        add(conditions);
        add(", ");
        add_replacing(conditions, pointee);
    }
    add("{ }");
}

/* impl<T> trait for A<T> where T: trait { */
void ImplText::begin(std::string_view trait, List<Token> generics)
{
    add("impl ");
    append_text(unit, generics.items, generics.count, out);
    add(" ");
    if (is_constant)
        add("const ");
    add(trait);
    add(" for ");
    add_self({});
    add(" where ");
    for (const Generic &g : adt.generics)
        if (!g.constant && has_bounds) {
            add_raw(g.name);
            add(": ");
            if (is_constant)
                add("[const] ");
            add(trait);
            add(",");
        }
    add(conditions);
    add("{");
}

void ImplText::add_default(const Variant &v)
{
    constexpr std::string_view made = "::core::default::Default::default(),";
    add("#[inline] fn default() -> Self { ");
    add_raw(adt.name);
    if (adt.is_enum) {
        add("::");
        add_raw(v.name);
    }
    if (v.shape == Variant::Shape::Named) {
        add("{");
        for (uint32_t i = 0; i < v.fields.count; i++) {
            add_field("", v, i, ": ");
            add(made);
        }
        add("}");
    } else if (v.shape == Variant::Shape::Tuple) {
        add("(");
        for (uint32_t i = 0; i < v.fields.count; i++)
            add(made);
        add(")");
    }
    add("} }");
}

void ImplText::hash_variant(const Variant &v)
{
    add_raw(adt.name);
    add("::");
    add_raw(v.name);
    if (v.shape == Variant::Shape::Named)
        add("{");
    else if (v.shape == Variant::Shape::Tuple)
        add("(");
    for (uint32_t i = 0; i < v.fields.count; i++) {
        if (v.shape == Variant::Shape::Named)
            add_field("", v, i, ":");
        add("__");
        add_number(i);
        add(",");
    }
    if (v.shape == Variant::Shape::Named)
        add("}");
    else if (v.shape == Variant::Shape::Tuple)
        add(")");
    add(" => {");
    for (uint32_t i = 0; i < v.fields.count; i++) {
        add("::core::hash::Hash::hash(__");
        add_number(i);
        add(", __state);");
    }
    add("}");
}

void ImplText::add_hash()
{
    /* (not one of the type's own) */
    constexpr std::string_view longest = "__H________________";
    std::string_view hasher = longest.substr(0, 3);
    for (uint32_t i = 0; i < adt.generics.count; i++)
        for (const Generic &g : adt.generics)
            if (hasher ==
                std::string_view(unit.text_of(g.name),
                                 static_cast<size_t>(unit.length_of(g.name))))
                hasher = longest.substr(0, hasher.size() + 1);
    add("fn hash<");
    add(hasher);
    add(": ::core::hash::Hasher>(&self, __state: &mut ");
    add(hasher);
    add(") {");
    if (adt.is_enum) {
        if (adt.variants.count > 1)
            add("::core::hash::Hash::hash(&::core::mem::discriminant(self), "
                "__state);");
        /* (a match of a reference has an arm) */
        if (adt.variants.empty())
            add("match *self {");
        else
            add("match self {");
        for (const Variant &v : adt.variants)
            hash_variant(v);
        add("}");
    } else {
        const Variant &v = adt.variants[0];
        /* (of a packed one, copies) */
        std::string_view before = "::core::hash::Hash::hash(&self.";
        std::string_view after = ", __state);";
        if (adt.representation.packed) {
            before = "::core::hash::Hash::hash(&{ self.";
            after = " }, __state);";
        }
        for (uint32_t i = 0; i < v.fields.count; i++)
            add_field(before, v, i, after);
    }
    add("} }");
}

} // namespace

/* the items that text is, read here as if `at` were where all of it is */
void Parser::written_items(const OwnedArray<uint8_t> &text, Location at)
{
    OwnedArray<Token> made;
    const List<uint8_t> kept = unit.pool.list(text);
    const uint32_t from = unit.add_source(
        "<derive>",
        static_cast<const char *>(static_cast<const void *>(kept.items)),
        kept.count);
    tokenize(unit, unit.sources[from], made);
    for (Token &t : made)
        t.at = at;
    const Stream outside = here();
    tokens = unit.pool.list(made);
    go_to(0);
    nest();
    const uint32_t before = unit.impls.size();
    is_deriving = true;
    while (!this->at(TokenKind::End))
        attributed_item();
    is_deriving = false;
    for (uint32_t n = before; n < unit.impls.size(); n++)
        unit.impls[n]->is_derived = true;
    leave(outside);
}

void Parser::written_derives(const Adt &a, uint32_t derived,
                             const HeaderText &written)
{
    if (derived & derive::Default) {
        const Variant *chosen = nullptr;
        for (const Variant &v : a.variants)
            if (!a.is_enum || v.is_default)
                chosen = &v;
        if (!chosen) {
            unit.error(a.derived_at(derive::Default), "E0665",
                       "`#[derive(Default)]` on enum with no `#[default]`");
            return;
        }
        ImplText text(unit, a, written.conditions);
        text.is_constant = a.derives_constant(derive::Default);
        /* (the variant has no fields) */
        text.has_bounds = !a.is_enum;
        text.begin("::core::default::Default", written.generics);
        text.add_default(*chosen);
        written_items(text.out, a.derived_at(derive::Default));
    }
    if (derived & derive::Hash) {
        ImplText text(unit, a, written.conditions);
        text.is_constant = a.derives_constant(derive::Hash);
        text.begin("::core::hash::Hash", written.generics);
        text.add_hash();
        written_items(text.out, a.derived_at(derive::Hash));
    }
    if (derived & derive::ConstParamTy) {
        ImplText text(unit, a, written.conditions);
        text.begin("::core::marker::ConstParamTy_", written.generics);
        text.add("}");
        written_items(text.out, a.derived_at(derive::ConstParamTy));
    }
    if (derived & derive::From) {
        if (a.is_enum || a.is_union || a.variants[0].fields.count != 1) {
            unit.error(a.at, nullptr,
                       "`#[derive(From)]` can only be used on structs with "
                       "exactly one field");
            return;
        }
        ImplText text(unit, a, written.conditions);
        text.add_from(written.generics);
        written_items(text.out, a.at);
    }
    if (derived & derive::CoercePointee) {
        const Generic *pointee = nullptr;
        for (const Generic &g : a.generics)
            if (!g.constant && (!pointee || g.is_pointee))
                pointee = &g;
        if (!pointee || a.is_enum) {
            unit.error(a.at, nullptr,
                       "`CoercePointee` can only be derived on `struct`s that "
                       "are generic over at least one type");
            return;
        }
        for (const char *trait :
             {"::core::ops::CoerceUnsized", "::core::ops::DispatchFromDyn"}) {
            ImplText text(unit, a, written.conditions);
            text.add_coercion(trait, pointee->name, written.generics);
            written_items(text.out, a.at);
        }
    }
}

} // namespace rust

} // extern "C++"
