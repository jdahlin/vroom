/*
 * parse-derives.cpp: the traits that #[derive] writes an impl of, as text that
 * is read where the type is (reference.attributes.derive).  The others' are
 * made as their functions are lowered (lower-calls.cpp).
 */
#include <stdio.h>

#include <array>

#include "macros.h"
#include "parser.h"

namespace rust
{

namespace
{

/* the impl's text */
class ImplText
{
  public:
    ImplText(const Unit &crate_unit, const Adt &type)
        : unit(crate_unit), adt(type)
    {
    }

    void add(std::string_view text)
    {
        for (char c : text)
            out.append(static_cast<uint8_t>(c));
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
    void add_self(Name replaced);
    void add_from(List<Token> generics);
    void add_coercion(std::string_view trait, Name pointee,
                      List<Token> generics);
    void add_default(const Variant &v);
    void add_hash();

    OwnedArray<uint8_t> out;

  private:
    void hash_variant(const Variant &v);

    const Unit &unit;
    const Adt &adt;
};

/* A<T>, with __S for the parameter replaced */
void ImplText::add_self(Name replaced)
{
    add_raw(adt.name);
    if (adt.generics.empty())
        return;
    add("<");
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
    add(", __S: ?Sized> ");
    add(trait);
    add("<");
    add_self(pointee);
    add("> for ");
    add_self({});
    add(" where ");
    add_raw(pointee);
    add(": ::core::marker::Unsize<__S> { }");
}

/* impl<T> trait for A<T> where T: trait { */
void ImplText::begin(std::string_view trait, List<Token> generics)
{
    add("impl ");
    append_text(unit, generics.items, generics.count, out);
    add(" ");
    add(trait);
    add(" for ");
    add_raw(adt.name);
    if (!adt.generics.empty()) {
        add("<");
        for (const Generic &g : adt.generics) {
            add_raw(g.name);
            add(",");
        }
        add(">");
    }
    add(" where ");
    for (const Generic &g : adt.generics)
        if (!g.constant) {
            add_raw(g.name);
            add(": ");
            add(trait);
            add(",");
        }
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
    add("fn hash<__H: ::core::hash::Hasher>(&self, __state: &mut __H) {");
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
    expansions++;
    while (!this->at(TokenKind::End))
        attributed_item();
    leave(outside);
}

/* generics: a's, as they are written */
void Parser::written_derives(const Adt &a, uint32_t derived,
                             List<Token> generics_written)
{
    if (derived & derive::Default) {
        const Variant *chosen = nullptr;
        for (const Variant &v : a.variants)
            if (!a.is_enum || v.is_default)
                chosen = &v;
        if (!chosen) {
            unit.error(a.at, "E0665",
                       "`#[derive(Default)]` on enum with no `#[default]`");
            return;
        }
        ImplText text(unit, a);
        text.begin("::core::default::Default", generics_written);
        text.add_default(*chosen);
        written_items(text.out, a.at);
    }
    if (derived & derive::Hash) {
        ImplText text(unit, a);
        text.begin("::core::hash::Hash", generics_written);
        text.add_hash();
        written_items(text.out, a.at);
    }
    if (derived & derive::ConstParamTy) {
        ImplText text(unit, a);
        text.begin("::core::marker::ConstParamTy_", generics_written);
        text.add("}");
        written_items(text.out, a.at);
    }
    if (derived & derive::From) {
        if (a.is_enum || a.is_union || a.variants[0].fields.count != 1) {
            unit.error(a.at, nullptr,
                       "`#[derive(From)]` can only be used on structs with "
                       "exactly one field");
            return;
        }
        ImplText text(unit, a);
        text.add_from(generics_written);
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
            ImplText text(unit, a);
            text.add_coercion(trait, pointee->name, generics_written);
            written_items(text.out, a.at);
        }
    }
}

} // namespace rust
