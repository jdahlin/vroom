/*
 * unit.h: one crate being compiled: its source text, names, items and
 * diagnostics.  The prelude (prelude.cpp), the part of core written in Rust,
 * is a second source text of the same unit: a Location at or past
 * prelude_base is in it, and its items are found where the crate has none of
 * the name.
 */
#ifndef VCC_FRONTEND_RUST_UNIT_H
#define VCC_FRONTEND_RUST_UNIT_H

#include <stdarg.h>

#include "common/attributes.h"
#include "common/string-index.h"
#include "syntax.h"

namespace rust
{

struct SourceText {
    const char *path = nullptr;
    const char *text = nullptr; /* followed by a NUL */
    uint32_t length = 0;
};

/* the items a name has in one of the two texts */
struct Definitions {
    Adt *adt = nullptr;
    Alias *alias = nullptr;
    Trait *trait = nullptr;
    Function *function = nullptr;
    Constant *constant = nullptr;
    /* a prelude enum's variant (Some, Err), or one a `use` names */
    Variant *variant = nullptr;
};

/* `use Enum::Variant` or, all true, `use Enum::*` */
struct VariantImport {
    PathSegment of, variant;
    bool all = false;
};

struct NameEntry {
    const char *text = nullptr;
    uint32_t length = 0;
    Definitions crate, prelude;
    /* the methods and associated functions of the name (Function::same_name) */
    Function *first_method = nullptr;
};

struct Place {
    const SourceText *source = nullptr;
    uint32_t line = 0, column = 0;
};

class Unit
{
  public:
    Unit() = default;
    Unit(const Unit &) = delete;
    Unit &operator=(const Unit &) = delete;
    ~Unit();

    Pool pool;
    SourceText crate, prelude;
    uint32_t prelude_base = 0;
    int errfd = 2;
    uint32_t errors = 0;

    OwnedArray<Function *> functions;
    OwnedArray<Adt *> adts;
    OwnedArray<Constant *> constants;
    OwnedArray<Impl *> impls;
    OwnedArray<Trait *> traits;
    OwnedArray<Alias *> aliases;
    /* what `use std::...` names: it must be in the prelude */
    OwnedArray<PathSegment> imports;
    OwnedArray<VariantImport> variant_imports;
    /* #![no_main] */
    bool no_main = false;

    Name intern(const char *text, uint32_t length);
    Name intern(const char *text);
    NameEntry &entry(Name name)
    {
        return names[name.id];
    }
    /* for "%.*s" */
    int length_of(Name name) const
    {
        return static_cast<int>(names[name.id].length);
    }
    const char *text_of(Name name) const
    {
        return names[name.id].text;
    }
    bool is_named(Name name, const char *text) const;

    bool in_prelude(Location at) const
    {
        return at.at >= prelude_base;
    }
    Place place_of(Location at) const;

    /* one error at `at`; code: rustc's number of it ("E0308"), or null */
    VFORMAT(4, 5)
    void error(Location at, const char *code, const char *format, ...);
    /* a part of the language this front end does not have yet */
    void unsupported(Location at, const char *what);

  private:
    void report(Location at, const char *code, const char *format,
                va_list arguments);
    OwnedArray<NameEntry> names;
    common::StringIndex index{};
};

/* a module of std the prelude has something of */
bool is_module(const Unit &unit, Name name);

/* the prelude's Rust source */
SourceText prelude_source();

/* the tokens of one of the unit's texts, ended by TokenKind::End */
void tokenize(Unit &unit, const SourceText &source, uint32_t base,
              OwnedArray<Token> &out);
/* its items, added to the unit */
void parse(Unit &unit, const OwnedArray<Token> &tokens, bool in_prelude);
/* the crate's names bound to its items, impls to their traits */
void collect_items(Unit &unit);

} // namespace rust
#endif
