/*
 * names-style.cpp: the lints non_camel_case_types, non_snake_case and
 * non_upper_case_globals: how the names that a program gives are written.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

/* the character that begins at text[at], which then is behind it */
uint32_t next_character(std::string_view text, size_t &at)
{
    const auto first = static_cast<uint8_t>(text[at++]);
    if (first < 0xC0)
        return first;
    uint32_t more = 1;
    uint32_t c = first & 0x1Fu;
    if (first >= 0xF0) {
        more = 3;
        c = first & 0x07u;
    } else if (first >= 0xE0) {
        more = 2;
        c = first & 0x0Fu;
    }
    for (; more && at < text.size(); more--)
        c = (c << 6) | (static_cast<uint8_t>(text[at++]) & 0x3Fu);
    return c;
}

enum class Case : uint8_t { None, Upper, Lower, Title };

struct CaseRange {
    uint32_t first, last;
    Case written;
};

/* the letters of the scripts that have two cases; where the two alternate,
   written is that of an even one */
static constexpr auto cases = std::to_array<CaseRange>({
    {.first = 'A', .last = 'Z', .written = Case::Upper},
    {.first = 'a', .last = 'z', .written = Case::Lower},
    {.first = 0xC0, .last = 0xD6, .written = Case::Upper},
    {.first = 0xD8, .last = 0xDE, .written = Case::Upper},
    {.first = 0xDF, .last = 0xF6, .written = Case::Lower},
    {.first = 0xF8, .last = 0xFF, .written = Case::Lower},
    {.first = 0x386, .last = 0x386, .written = Case::Upper},
    {.first = 0x388, .last = 0x38F, .written = Case::Upper},
    {.first = 0x391, .last = 0x3AB, .written = Case::Upper},
    {.first = 0x3AC, .last = 0x3CE, .written = Case::Lower},
    {.first = 0x400, .last = 0x42F, .written = Case::Upper},
    {.first = 0x430, .last = 0x45F, .written = Case::Lower},
    {.first = 0x531, .last = 0x556, .written = Case::Upper},
    {.first = 0x561, .last = 0x586, .written = Case::Lower},
    {.first = 0x10D0, .last = 0x10FA, .written = Case::Lower},
    {.first = 0x1C90, .last = 0x1CBA, .written = Case::Upper},
});

/* Georgian's small letters: without a case in what begins a sentence */
bool is_georgian(uint32_t c)
{
    return 0x10D0 <= c && c <= 0x10FA;
}

static constexpr auto alternating = std::to_array<CaseRange>({
    {.first = 0x100, .last = 0x137, .written = Case::Upper},
    {.first = 0x139, .last = 0x148, .written = Case::Lower},
    {.first = 0x14A, .last = 0x177, .written = Case::Upper},
    {.first = 0x1CD, .last = 0x1DC, .written = Case::Lower},
    {.first = 0x1DE, .last = 0x1EF, .written = Case::Upper},
    {.first = 0x1F8, .last = 0x21F, .written = Case::Upper},
    {.first = 0x222, .last = 0x233, .written = Case::Upper},
    {.first = 0x3D8, .last = 0x3EF, .written = Case::Upper},
    {.first = 0x460, .last = 0x481, .written = Case::Upper},
    {.first = 0x48A, .last = 0x4BF, .written = Case::Upper},
    {.first = 0x4D0, .last = 0x52F, .written = Case::Upper},
    {.first = 0x1E00, .last = 0x1E95, .written = Case::Upper},
    {.first = 0x1EA0, .last = 0x1EFF, .written = Case::Upper},
});

Case case_of(uint32_t c)
{
    for (const CaseRange &r : cases)
        if (r.first <= c && c <= r.last)
            return r.written;
    for (const CaseRange &r : alternating)
        if (r.first <= c && c <= r.last) {
            if ((r.written == Case::Upper) == (c % 2 == 0))
                return Case::Upper;
            return Case::Lower;
        }
    /* DŽ Dž dž, LJ Lj lj, NJ Nj nj */
    if (0x1C4 <= c && c <= 0x1CC) {
        constexpr std::array<Case, 3> three{Case::Upper, Case::Title,
                                            Case::Lower};
        return three[(c - 0x1C4) % three.size()];
    }
    return Case::None;
}

std::string_view without_underscores(std::string_view name)
{
    while (name.starts_with('_'))
        name.remove_prefix(1);
    while (name.ends_with('_'))
        name.remove_suffix(1);
    return name;
}

bool has_case(uint32_t c)
{
    return case_of(c) != Case::None && !is_georgian(c);
}

/* a character that is not as `wanted` has it */
bool has_other(std::string_view name, Case wanted)
{
    bool found = false;
    for (size_t at = 0; at < name.size();) {
        const Case written = case_of(next_character(name, at));
        found = found || (written != Case::None && written != wanted);
    }
    return found;
}

bool is_camel_case(std::string_view name)
{
    name = without_underscores(name);
    if (name.empty())
        return true;
    size_t at = 0;
    uint32_t before = next_character(name, at);
    bool is_so = case_of(before) != Case::Lower || is_georgian(before);
    while (at < name.size()) {
        const uint32_t c = next_character(name, at);
        /* (X86_64: neither side of the _ could be told by its case) */
        if (c == '_')
            is_so = is_so && before != '_' && !has_case(before);
        else if (before == '_')
            is_so = is_so && !has_case(c);
        before = c;
    }
    return is_so;
}

bool is_snake_case(std::string_view name)
{
    while (name.starts_with('\''))
        name.remove_prefix(1);
    name = without_underscores(name);
    return !name.contains("__") && !has_other(name, Case::Lower);
}

class StyleCheck
{
  public:
    explicit StyleCheck(Unit &of) : unit(of)
    {
    }
    void run();

  private:
    void type(const char *what, Name name, Location at);
    void snake(const char *what, Name name, Location at)
    {
        report_not_snake(unit, what, name, at);
    }
    void global(const char *what, Name name, Location at)
    {
        report_not_upper(unit, what, name, at);
    }
    void generics(const Generics &g);
    void adt(const Adt &a);
    void function(const Function &f, const char *what);
    void constant(const Constant &c);

    Unit &unit;
};

void StyleCheck::type(const char *what, Name name, Location at)
{
    if (name && !is_camel_case(unit.written(name)))
        unit.lint(Lint::NonCamelCaseTypes, at,
                  "%s `%.*s` should have an upper camel case name", what,
                  unit.length_of(name), unit.text_of(name));
}

void StyleCheck::generics(const Generics &g)
{
    for (const LifetimeParameter &l : g.lifetimes)
        snake("lifetime", l.name, l.at);
    for (const Generic &one : g) {
        if (one.is_implicit)
            continue;
        if (one.constant)
            global("const parameter", one.name, one.at);
        else
            type("type parameter", one.name, one.at);
    }
}

void StyleCheck::adt(const Adt &a)
{
    generics(a.generics);
    if (!a.representation.is_c)
        type("type", a.name, a.at);
    for (const Variant &v : a.variants) {
        if (a.is_enum && !a.representation.is_c)
            type("variant", v.name, v.at);
        if (v.shape == Variant::Shape::Named)
            for (const FieldSyntax &f : v.fields)
                snake("structure field", f.name, f.at);
    }
}

void StyleCheck::function(const Function &f, const char *what)
{
    if (f.is_alias || f.constant)
        return;
    generics(f.generics);
    /* (what C calls it is not the program's to say) */
    if (!f.is_c || f.link_name != f.name)
        snake(what, f.name, f.at);
    /* (a body's are variables) */
    if (!f.body)
        for (const Parameter &p : f.parameters)
            if (p.pattern && p.pattern->kind == Pattern::Kind::Binding)
                snake("variable", p.pattern->name, p.pattern->at);
}

void StyleCheck::constant(const Constant &c)
{
    if (c.is_block || c.is_external || !c.name || c.function)
        return;
    if (!c.is_static)
        global("constant", c.name, c.at);
    else if (c.link_name != c.name)
        global("static variable", c.name, c.at);
}

void StyleCheck::run()
{
    for (const Adt *a : unit.adts)
        if (!a->module->in_core && !a->is_external)
            adt(*a);
    for (const Alias *a : unit.aliases)
        if (!a->module->in_core) {
            type("type", a->name, a->at);
            generics(a->generics);
        }
    for (const Trait *t : unit.traits) {
        if (t->module->in_core)
            continue;
        type("trait", t->name, t->at);
        generics(t->generics);
        for (const Alias *a : t->types)
            type("associated type", a->name, a->at);
        for (const Constant *c : t->constants)
            global("associated constant", c->name, c->at);
        for (const Function *f : t->functions)
            function(*f, "trait method");
    }
    for (const Impl *i : unit.impls) {
        if (i->module->in_core || i->is_derived)
            continue;
        generics(i->generics);
        if (i->trait_path)
            continue;
        for (const Alias *a : i->types)
            type("associated type", a->name, a->at);
        for (const Constant *c : i->constants)
            global("associated constant", c->name, c->at);
        for (const Function *f : i->functions)
            function(*f, "method");
    }
    for (const Function *f : unit.functions)
        if (!f->module->in_core && !f->impl && !f->trait &&
            (f->body || !f->is_c))
            function(*f, "function");
    for (const Constant *c : unit.constants)
        if (!c->module->in_core)
            constant(*c);
    for (const Module *m : unit.modules)
        if (!m->in_core && !m->is_block && m->parent)
            snake("module", m->name, m->at);
}

} // namespace

void report_not_snake(Unit &unit, const char *what, Name name, Location at)
{
    if (name && !is_snake_case(unit.written(name)))
        unit.lint(Lint::NonSnakeCase, at,
                  "%s `%.*s` should have a snake case name", what,
                  unit.length_of(name), unit.text_of(name));
}

void report_not_upper(Unit &unit, const char *what, Name name, Location at)
{
    if (name && has_other(unit.written(name), Case::Upper))
        unit.lint(Lint::NonUpperCaseGlobals, at,
                  "%s `%.*s` should have an upper case name", what,
                  unit.length_of(name), unit.text_of(name));
}

void check_style(Unit &unit)
{
    if (unit.has_levels)
        StyleCheck(unit).run();
}

} // namespace rust

} // extern "C++"
