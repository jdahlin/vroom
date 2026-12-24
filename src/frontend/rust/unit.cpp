/*
 * unit.cpp: a crate's memory, names and diagnostics (unit.h), and the
 * collection of its items by name.
 */
#include "unit.h"

#include <stdio.h>

#include <algorithm>
#include <array>

#include "port/fd.h"

namespace rust
{

Pool::~Pool()
{
    while (last) {
        Chunk *before = last->before;
        cplusplus::heap_free(last);
        last = before;
    }
}

void *Pool::take(size_t bytes)
{
    constexpr size_t chunk_bytes = size_t{64} * 1024;
    constexpr size_t granule = 16;
    bytes = (bytes + granule - 1) / granule * granule;
    if (used + bytes > room) {
        size_t size = std::max(chunk_bytes, bytes + granule);
        auto *chunk = static_cast<Chunk *>(cplusplus::heap_malloc(size));
        if (!chunk)
            common::out_of_memory();
        chunk->before = last;
        last = chunk;
        used = granule;
        room = size;
    }
    char *at = static_cast<char *>(static_cast<void *>(last)) + used;
    used += bytes;
    return at;
}

Unit::~Unit()
{
    common::string_index_free(&index);
}

static const char *entry_text(const void *entries, uint32_t i, uint32_t *length)
{
    const NameEntry &entry = static_cast<const NameEntry *>(entries)[i];
    *length = entry.length;
    return entry.text;
}

Name Unit::intern(const char *text, uint32_t length)
{
    if (names.empty())
        names.append({.text = ""}); /* (Name 0: none) */
    uint32_t found = common::string_index_find(&index, names.data(), entry_text,
                                               text, length);
    if (found != VSTRING_INDEX_NONE)
        return {found};
    auto made = names.size();
    /* (a name's text is a slice of a source text or a literal: it stays) */
    names.append({.text = text, .length = length});
    common::string_index_add(&index, names.data(), entry_text, made);
    return {made};
}

Name Unit::intern(const char *text)
{
    return intern(text, static_cast<uint32_t>(strlen(text)));
}

bool Unit::is_named(Name name, const char *text) const
{
    const NameEntry &entry = names[name.id];
    return entry.length == strlen(text) &&
           !memcmp(entry.text, text, entry.length);
}

Place Unit::place_of(Location at) const
{
    Place place{.source = &crate, .line = 1, .column = 1};
    uint32_t offset = at.at;
    if (in_prelude(at)) {
        place.source = &prelude;
        offset -= prelude_base;
    }
    for (uint32_t i = 0; i < offset && i < place.source->length; i++) {
        /* (a column counts characters: not UTF-8's continuation bytes) */
        if (place.source->text[i] == '\n') {
            place.line++;
            place.column = 1;
        } else if ((place.source->text[i] & 0xc0) != 0x80) {
            place.column++;
        }
    }
    return place;
}

/* the source line of `place` with a caret below its column */
static void show_line(int fd, const Place &place)
{
    /* (the text may have NULs) */
    const char *line = place.source->text;
    const char *end = line + place.source->length;
    for (uint32_t n = 1; n < place.line; line++)
        if (*line == '\n')
            n++;
    int length = 0;
    while (line + length < end && line[length] != '\n')
        length++;
    dprintf(fd, "%5u | %.*s\n      | ", place.line, length, line);
    uint32_t column = 1;
    for (const char *c = line; column < place.column; c++) {
        if ((c[1] & 0xc0) != 0x80)
            column++;
        char shown = ' ';
        if (*c == '\t')
            shown = '\t';
        if ((*c & 0xc0) != 0x80)
            dprintf(fd, "%c", shown);
    }
    dprintf(fd, "^\n");
}

void Unit::report(Location at, const char *code, const char *format,
                  va_list arguments)
{
    /* one message a place: what follows from an error is not another one */
    constexpr uint32_t most_errors = 50;
    if (errors++ >= most_errors)
        return;
    std::array<char, 1024> message{};
    vsnprintf(message.data(), message.size(), format, arguments);
    Place place = place_of(at);
    dprintf(errfd, "%s:%u:%u: error: %s", place.source->path, place.line,
            place.column, message.data());
    if (code)
        dprintf(errfd, " [%s]", code);
    dprintf(errfd, "\n");
    show_line(errfd, place);
}

void Unit::error(Location at, const char *code, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    report(at, code, format, arguments);
    va_end(arguments);
}

void Unit::unsupported(Location at, const char *what)
{
    error(at, nullptr, "%s is not supported yet", what);
}

/* ---- the items by name ---- */

static constexpr auto modules = std::to_array<const char *>(
    {"std", "core", "fmt", "mem", "ops", "cmp", "process", "ptr", "iter",
     "consts", "clone", "marker", "option", "result", "default"});

bool is_module(const Unit &unit, Name name)
{
    bool found = false;
    for (const char *module : modules)
        found = found || unit.is_named(name, module);
    return found;
}

class Collector
{
  public:
    explicit Collector(Unit &crate_unit) : unit(crate_unit)
    {
    }
    void run();

  private:
    Definitions &definitions(Name name, bool in_prelude)
    {
        NameEntry &entry = unit.entry(name);
        if (in_prelude)
            return entry.prelude;
        return entry.crate;
    }
    /* reference.names.namespaces: an item defined twice in one */
    void defined_twice(Location at, Name name)
    {
        unit.error(at, "E0428", "the name `%.*s` is defined multiple times",
                   unit.length_of(name), unit.text_of(name));
    }
    bool names_type(const Definitions &d) const
    {
        return d.adt || d.alias || d.trait;
    }
    void add_method(Function *f)
    {
        NameEntry &entry = unit.entry(f->name);
        f->same_name = entry.first_method;
        entry.first_method = f;
    }
    void adt(Adt *a);
    void impl(Impl *i);
    void variants(const VariantImport &import);

    Unit &unit;
};

void Collector::adt(Adt *a)
{
    Definitions &d = definitions(a->name, a->in_prelude);
    if (names_type(d))
        defined_twice(a->at, a->name);
    d.adt = a;
    for (Variant &v : a->variants) {
        for (const Variant &other : a->variants)
            if (other.index < v.index && other.name == v.name)
                defined_twice(v.at, v.name);
        if (a->is_enum && a->in_prelude)
            definitions(v.name, true).variant = &v;
    }
}

void Collector::impl(Impl *i)
{
    if (i->trait_path) {
        const PathSegment &named = i->trait_path->last();
        const NameEntry &entry = unit.entry(named.name);
        i->trait = entry.crate.trait;
        if (!i->trait)
            i->trait = entry.prelude.trait;
        if (!i->trait) {
            unit.error(named.at, "E0405", "cannot find trait `%.*s`",
                       unit.length_of(named.name), unit.text_of(named.name));
            return;
        }
        i->next_of_trait = i->trait->first_impl;
        i->trait->first_impl = i;
        for (Function *f : i->functions) {
            bool declared = false;
            for (const Function *wanted : i->trait->functions)
                declared = declared || wanted->name == f->name;
            if (!declared)
                unit.error(f->at, "E0407",
                           "method `%.*s` is not a member of trait `%.*s`",
                           unit.length_of(f->name), unit.text_of(f->name),
                           unit.length_of(i->trait->name),
                           unit.text_of(i->trait->name));
        }
        for (const Alias *wanted : i->trait->types) {
            bool given = false;
            for (const Alias *a : i->types)
                given = given || wanted->name == a->name;
            if (!given)
                unit.error(i->at, "E0046",
                           "not all trait items implemented, missing: `%.*s`",
                           unit.length_of(wanted->name),
                           unit.text_of(wanted->name));
        }
        for (const Function *wanted : i->trait->functions) {
            bool given = wanted->body != nullptr;
            for (const Function *f : i->functions)
                given = given || wanted->name == f->name;
            if (!given)
                unit.error(i->at, "E0046",
                           "not all trait items implemented, missing: `%.*s`",
                           unit.length_of(wanted->name),
                           unit.text_of(wanted->name));
        }
        return;
    }
    for (Function *f : i->functions)
        add_method(f);
}

void Collector::variants(const VariantImport &import)
{
    const NameEntry &entry = unit.entry(import.of.name);
    const Adt *a = entry.crate.adt;
    if (!a)
        a = entry.prelude.adt;
    bool found = false;
    if (a && a->is_enum)
        for (Variant &v : a->variants) {
            if (!import.all && v.name != import.variant.name)
                continue;
            found = true;
            definitions(v.name, false).variant = &v;
        }
    if (found)
        return;
    const PathSegment &named = import.variant;
    if (import.all)
        unit.error(named.at, "E0432", "unresolved import: no such enum");
    else
        unit.error(named.at, "E0432",
                   "unresolved import `%.*s`: no enum has it",
                   unit.length_of(named.name), unit.text_of(named.name));
}

void Collector::run()
{
    for (Adt *a : unit.adts)
        adt(a);
    for (Alias *a : unit.aliases) {
        Definitions &d = definitions(a->name, unit.in_prelude(a->at));
        if (names_type(d))
            defined_twice(a->at, a->name);
        d.alias = a;
    }
    for (Trait *t : unit.traits) {
        Definitions &d = definitions(t->name, unit.in_prelude(t->at));
        if (names_type(d))
            defined_twice(t->at, t->name);
        d.trait = t;
        for (Function *f : t->functions)
            add_method(f);
    }
    for (Function *f : unit.functions) {
        Definitions &d = definitions(f->name, f->in_prelude);
        if (d.function || d.constant)
            defined_twice(f->at, f->name);
        d.function = f;
    }
    for (Constant *c : unit.constants) {
        Definitions &d = definitions(c->name, c->in_prelude);
        if (d.function || d.constant)
            defined_twice(c->at, c->name);
        d.constant = c;
    }
    for (Impl *i : unit.impls)
        impl(i);
    for (const VariantImport &import : unit.variant_imports)
        variants(import);
    for (const PathSegment &named : unit.imports) {
        const Definitions &d = unit.entry(named.name).prelude;
        if (!names_type(d) && !d.function && !d.constant && !d.variant &&
            !is_module(unit, named.name))
            unit.error(named.at, "E0432",
                       "unresolved import `%.*s`: the prelude does not have it",
                       unit.length_of(named.name), unit.text_of(named.name));
    }
}

void collect_items(Unit &unit)
{
    Collector(unit).run();
}

} // namespace rust
