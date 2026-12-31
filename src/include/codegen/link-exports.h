/*
 * link-exports.h: what a unit of -flto offers the others of its link (doc/PLAN-lto.md, L4): its small functions, as
 * they are once optimized, over a table of the symbols they name, so that they are read without the unit.
 *
 * A unit that calls one takes a copy, which is inlined there and never emitted.  The copy may name what its own unit
 * keeps to itself, a `static` or an inline function that is inlined everywhere at home: the own unit then gives
 * that, a static under a name that is one in the program (link_name).
 */
#ifndef VCC_CODEGEN_LINK_EXPORTS_H
#define VCC_CODEGEN_LINK_EXPORTS_H

#include <stddef.h>
#include <stdint.h>
#include <string_view>

#include "common/buffer.h"
#include "common/hash-table.h"
#include "common/vector.h"

namespace cc
{
enum class AstSymbolKind : uint8_t;
struct Unit;
} // namespace cc

namespace codegen
{
namespace gen
{
class PrebuiltFunctions;
} // namespace gen

/* where a unit's symbol is for the others */
enum class LinkPlace : uint8_t {
    Outside, /* they reach it by its name as it is */
    Static,  /* its unit gives it a name first */
    Copied,  /* an inline function or variable: its unit has to emit it */
};

struct LinkExportSymbol {
    uint32_t name,
        name_length; /* in the table's names; the name the others know it by */
    uint32_t local;  /* its number in its unit */
    uint32_t flags;  /* cc::AstSymbolFlag*: what a caller asks */
    cc::AstSymbolKind kind;
    LinkPlace place;
    uint8_t visibility; /* obj::Stv* */
    uint8_t purity;     /* Attrs::pure */
};

struct LinkExportString {
    uint32_t first, count; /* the elements, from this byte of the table's */
    uint32_t element_size, kind;
};

class LinkExports
{
  public:
    /* c's, whose functions are optimized; `identity` tells the unit from every other */
    void collect(cc::Unit *c, uint64_t identity);
    void write(common::Buffer *out) const;
    /* null, or what is wrong */
    const char *read(const char *bytes, size_t size);
    void close();

    uint32_t symbol_count() const
    {
        return symbols.size();
    }
    const LinkExportSymbol &symbol(uint32_t i) const
    {
        return symbols[i];
    }
    std::string_view name(uint32_t i) const
    {
        return {names.data() + symbols[i].name, symbols[i].name_length};
    }
    /* whether symbol i is a function here to be taken, and what it costs inlined */
    bool has_function(uint32_t i) const;
    uint32_t cost(uint32_t i) const;
    /* the symbols function i names, appended */
    void references(uint32_t i, common::vector<uint32_t> *out) const;

  private:
    friend class LinkTaker;
    struct Collector;
    common::vector<LinkExportSymbol> symbols;
    common::vector<char> names;
    common::vector<LinkExportString> strings;
    common::vector<char> string_bytes;
    gen::PrebuiltFunctions *functions =
        nullptr; /* by the numbers of `symbols` */
};

/* function `symbol` of `from` */
struct LinkTake {
    const LinkExports *from;
    uint32_t symbol;
};

/* copies of these in c, to be inlined; in groups of one `from` */
void link_functions_take(cc::Unit *c, const common::vector<LinkTake> &takes);
/* c, whose exports these are, emits those with a nonzero byte in `given` for the others */
void link_symbols_give(cc::Unit *c, const LinkExports &exports,
                       const common::vector<uint8_t> &given);

/* notes which of c's symbols are among the names in_image (codegen_symbol_is_in_image) */
void link_symbols_locate(
    cc::Unit *c, const common::unordered_set<common::StringKey> &in_image);

} // namespace codegen

#endif
