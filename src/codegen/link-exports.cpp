/*
 * link-exports.cpp: functions taken across the units of a link (codegen/link-exports.h).
 */
module;

#include <algorithm>
#include <array>
#include <string_view>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

namespace
{

/* the largest function offered: twice what the inliner takes at any call (vir/build-attempt.cpp's
   INLINE_COST_OPTIMIZED_MAX), for a call that saves much of it.  Twice this again gave Stockfish the same code, from
   larger objects */
constexpr uint32_t EXPORT_COST_MAX = 90;
/* the flags of a symbol that a unit which only refers to it reads */
constexpr uint32_t CALLER_FLAGS =
    cc::AstSymbolFlagNoreturn | cc::AstSymbolFlagNothrow |
    cc::AstSymbolFlagThread | cc::AstSymbolFlagAlwaysInline;
constexpr uint32_t NONE = UINT32_MAX;

/* the references of f renumbered: map.symbol and map.string give the new numbers, NONE where there is none.  false:
   one has none, or f names what is its own unit's alone (a label, an asm statement) */
template <class Map> bool references_renumber(vir::Function *f, Map &map)
{
    for (uint32_t i = 0; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];
        switch (in.op) {
        case vir::Op::Asm:
        case vir::Op::Asmgoto:
        case vir::Op::Labeladdr:
            return false;
        case vir::Op::Symaddr:
        case vir::Op::Tlsaddr: {
            const uint32_t kind = reference_kind(in.a);
            uint32_t to = 0;
            if (kind == CodegenReferenceName)
                break; /* (the compiler's own numbers) */
            if (kind == CodegenReferenceString)
                to = map.string(reference_index(in.a));
            else if (kind == CodegenReferenceSymbol ||
                     kind == CodegenReferenceTlsLe ||
                     kind == CodegenReferenceTlsIe ||
                     kind == CodegenReferenceTlsGd)
                to = map.symbol(reference_index(in.a));
            else
                return false;
            if (to == NONE)
                return false;
            in.a = reference_make(kind, to);
            break;
        }
        case vir::Op::Landingpad: {
            uint32_t *clauses = &f->extra[in.a];
            for (uint32_t k = 0; k < clauses[1]; k++) {
                uint32_t &word = clauses[2 + k];
                if (!word || (word & vir::LANDINGPAD_FILTER))
                    continue;
                if (reference_kind(word - 1) != CodegenReferenceSymbol)
                    return false;
                const uint32_t to = map.symbol(word - 1);
                if (to == NONE)
                    return false;
                word = to + 1;
            }
            break;
        }
        default:
            break;
        }
    }
    return true;
}

/* the name s has in an object */
std::string_view object_name(const cc::Unit *c, const SymbolInfo &y)
{
    if (y.attributes->asmname)
        return c->strs[y.attributes->asmname - 1].s;
    if (!y.name)
        return {};
    return {y.name, y.name_length};
}

/* names no other unit sees */
bool is_internal(const SymbolInfo &y)
{
    return y.local ||
           (y.storage == cc::AstStorageClass::Static &&
            !(y.flags & (cc::AstSymbolFlagWeak | cc::AstSymbolFlagLinkonce)));
}

common::StringKey key_of(std::string_view name)
{
    return common::string_key(name.data(), static_cast<uint32_t>(name.size()));
}

} // namespace

/* ---- a unit's own exports ---- */

struct LinkExports::Collector {
    LinkExports &out;
    cc::Unit *c;
    uint64_t identity;
    /* by the unit's numbers: the table's, plus 1 */
    common::Owned<common::vector<uint32_t>> symbol_places, string_places;
    common::Owned<common::vector<uint32_t>>
        waiting; /* symbols of the table whose functions are not looked at */
    common::Owned<common::unordered_map<common::StringKey, uint32_t>> by_name;

    uint32_t symbol(uint32_t s);
    uint32_t string(uint32_t s);
    bool is_alias_target(const SymbolInfo &y) const;
    bool is_offered(uint32_t s) const;
    void function(uint32_t place);
};

uint32_t LinkExports::Collector::symbol(uint32_t s)
{
    if (s >= codegen_symbol_count(c) || codegen_symbol_canonical(c, s) != s)
        return NONE;
    if (symbol_places[s])
        return symbol_places[s] - 1;
    const SymbolInfo y = SymbolInfo::of(c, s, false);
    if (y.kind != cc::AstSymbolKind::Function &&
        y.kind != cc::AstSymbolKind::Variable)
        return NONE;
    LinkPlace place = LinkPlace::Outside;
    const bool defined = symbol_defined_here(y) || y.attributes->alias;
    if (is_internal(y)) {
        /* (what an alias or an asm says its name to keeps it) */
        if (y.attributes->alias || y.attributes->used || is_alias_target(y))
            return NONE;
        place = LinkPlace::Static;
    } else if (defined && (y.flags & cc::AstSymbolFlagLinkonce)) {
        place = LinkPlace::Copied;
    }
    const uint32_t first = out.names.size();
    const std::string_view name = object_name(c, y);
    /* (two symbols of one name would be one where they are taken) */
    if (place != LinkPlace::Static &&
        (name.empty() || !by_name.try_emplace(key_of(name), s).second))
        return NONE;
    for (char letter : name)
        out.names.push_back(letter);
    if (place == LinkPlace::Static) {
        std::array<char, 64> suffix{};
        /* (the number: two functions may each have a static of one name) */
        snprintf(suffix.data(), suffix.size(), ".vroom.%u.%016llx", s,
                 static_cast<unsigned long long>(identity));
        for (const char *p = suffix.data(); *p; p++)
            out.names.push_back(*p);
    }
    const uint32_t length = out.names.size() - first;
    uint32_t flags = y.flags & CALLER_FLAGS;
    if (!defined)
        flags |= y.flags & cc::AstSymbolFlagWeak;
    out.symbols.push_back(
        {.name = first,
         .name_length = length,
         .local = s,
         .flags = flags,
         .kind = y.kind,
         .place = place,
         .visibility = static_cast<uint8_t>(codegen_symbol_visibility(c, s)),
         .purity = y.attributes->pure});
    symbol_places[s] = out.symbols.size();
    waiting.push_back(out.symbols.size() - 1);
    return out.symbols.size() - 1;
}

bool LinkExports::Collector::is_alias_target(const SymbolInfo &y) const
{
    const std::string_view name = object_name(c, y);
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        const uint32_t alias =
            codegen_symbol_attributes(c, c->toplevel[i])->alias;
        if (alias && name == c->strs[alias - 1].s)
            return true;
    }
    return false;
}

uint32_t LinkExports::Collector::string(uint32_t s)
{
    if (s >= c->nstr)
        return NONE;
    if (!string_places[s]) {
        const cc::Cstr &text = c->strs[s];
        out.strings.push_back({.first = out.string_bytes.size(),
                               .count = text.n,
                               .element_size = text.esz,
                               .kind = text.kind});
        const uint32_t size = text.n * text.esz;
        if (size)
            memcpy(out.string_bytes.extend(size), text.s, size);
        string_places[s] = out.strings.size();
    }
    return string_places[s] - 1;
}

/* whether other units may inline s: small, and its definition the one they would call.  (One of a class or a template
   is in each unit that calls it) */
bool LinkExports::Collector::is_offered(uint32_t s) const
{
    const vir::Function *f = c->prebuilt_functions->find(s);
    if (!f)
        return false;
    const SymbolInfo y = SymbolInfo::of(c, s, false);
    const cc::Attrs &a = *y.attributes;
    if (y.kind != cc::AstSymbolKind::Function || !symbol_defined_here(y) ||
        (y.flags & (cc::AstSymbolFlagWeak | cc::AstSymbolFlagLinkonce |
                    cc::AstSymbolFlagNoinline)) ||
        a.alias || a.x86_target || a.section || a.noinline || a.interrupt ||
        a.preserve != cc::AstPreserve{} || codegen_function_is_naked(c, s) ||
        (f->flags & vir::VirFunctionFlagVariadic) ||
        c->prebuilt_functions->label_count(s) ||
        c->prebuilt_functions->stays(s))
        return false;
    return (y.flags & cc::AstSymbolFlagAlwaysInline) ||
           c->prebuilt_functions->optimized_cost(s) <= EXPORT_COST_MAX;
}

void LinkExports::Collector::function(uint32_t place)
{
    const uint32_t s = out.symbols[place].local;
    if (!is_offered(s))
        return;
    const gen::PrebuiltFunctions &from = *c->prebuilt_functions;
    vir::Function f{};
    if (!from.load(s, &f) || !references_renumber(&f, *this))
        return;
    /* (a copy has the places of the call it is in, as every inlined function) */
    f.location_count = 0;
    f.debug_value_count = 0;
    f.personality = 0;
    gen::NamedBlocks named;
    named.unprotected = from.unprotected(s);
    out.functions->add(place, &f, named);
    out.functions->optimized_cost_set(place, from.optimized_cost(s));
    out.functions->optimized_time_set(place, from.optimized_time(s));
    if (from.inline_written(s))
        out.functions->inline_written_note(place);
}

void LinkExports::collect(cc::Unit *c, uint64_t identity)
{
    const gen::PrebuiltFunctions *own = c->prebuilt_functions;
    if (!own || !own->reduces() || c->o->opt < 1 || !c->o->optimize.inlining)
        return;
    functions = gen::PrebuiltFunctions::create(own->target());
    Collector collector{.out = *this, .c = c, .identity = identity};
    collector.symbol_places.resize(codegen_symbol_count(c));
    collector.string_places.resize(c->nstr);
    for (uint32_t s = 1; s < own->symbol_span(); s++) {
        if (!own->find(s) || is_internal(SymbolInfo::of(c, s, false)) ||
            !collector.is_offered(s))
            continue;
        collector.symbol(s);
        /* and what they call here */
        while (!collector.waiting.empty()) {
            const uint32_t place = collector.waiting.back();
            collector.waiting.pop_back();
            collector.function(place);
        }
    }
}

void LinkExports::write(common::Buffer *out) const
{
    common::RecordWriter stream{.out = out};
    uint8_t has_functions = functions != nullptr;
    stream(has_functions);
    if (!has_functions)
        return;
    stream.elements(symbols);
    stream.elements(names);
    stream.elements(strings);
    stream.elements(string_bytes);
    functions->write(stream);
}

const char *LinkExports::read(const char *bytes, size_t size)
{
    common::RecordReader stream{.at = bytes, .left = size};
    uint8_t has_functions = 0;
    stream(has_functions);
    if (stream.ok && !has_functions)
        return nullptr;
    stream.elements(symbols);
    stream.elements(names);
    stream.elements(strings);
    stream.elements(string_bytes);
    if (!stream.ok)
        return "a damaged object of -flto";
    functions = gen::PrebuiltFunctions::create(vir::Target::X8664linux);
    return functions->read(stream);
}

void LinkExports::close()
{
    gen::PrebuiltFunctions::destroy(functions);
    functions = nullptr;
    symbols.release();
    names.release();
    strings.release();
    string_bytes.release();
}

bool LinkExports::has_function(uint32_t i) const
{
    return functions->find(i) != nullptr;
}

uint32_t LinkExports::cost(uint32_t i) const
{
    if (symbols[i].flags & cc::AstSymbolFlagAlwaysInline)
        return 0;
    return functions->optimized_cost(i);
}

void LinkExports::references(uint32_t i, common::vector<uint32_t> *out) const
{
    const vir::Function &f = *functions->find(i);
    for (uint32_t k = 0; k < f.insn_count; k++) {
        const vir::Insn &in = f.insns[k];
        if (in.op == vir::Op::Symaddr || in.op == vir::Op::Tlsaddr) {
            const uint32_t kind = reference_kind(in.a);
            if (kind != CodegenReferenceName && kind != CodegenReferenceString)
                out->push_back(reference_index(in.a));
        } else if (in.op == vir::Op::Landingpad) {
            const uint32_t *clauses = &f.extra[in.a];
            for (uint32_t c = 0; c < clauses[1]; c++)
                if (clauses[2 + c] &&
                    !(clauses[2 + c] & vir::LANDINGPAD_FILTER))
                    out->push_back(clauses[2 + c] - 1);
        }
    }
}

/* ---- another unit's ---- */

class LinkTaker
{
  public:
    explicit LinkTaker(cc::Unit *unit);
    ~LinkTaker()
    {
        by_name.release();
        symbol_places.release();
        string_places.release();
    }
    void take(const LinkTake &taken);
    uint32_t symbol(uint32_t i);
    uint32_t string(uint32_t i);

  private:
    cc::Unit *c;
    const LinkExports *from = nullptr;
    common::unordered_map<common::StringKey, uint32_t> by_name;
    /* by `from`'s numbers: c's, plus 1 */
    common::vector<uint32_t> symbol_places, string_places;
};

LinkTaker::LinkTaker(cc::Unit *unit) : c(unit), by_name{}
{
    for (uint32_t s = 1; s < c->nsym; s++) {
        const SymbolInfo y = SymbolInfo::of(c, s, false);
        if (y.kind != cc::AstSymbolKind::Function &&
            y.kind != cc::AstSymbolKind::Variable)
            continue;
        const std::string_view name = object_name(c, y);
        if (!name.empty() && codegen_symbol_canonical(c, s) == s)
            by_name.try_emplace(key_of(name), s);
    }
}

uint32_t LinkTaker::symbol(uint32_t i)
{
    if (symbol_places[i])
        return symbol_places[i] - 1;
    const LinkExportSymbol &y = from->symbol(i);
    const std::string_view name = from->name(i);
    if (const auto known = by_name.find(key_of(name)); known != by_name.end()) {
        const SymbolInfo own = SymbolInfo::of(c, known->second, false);
        /* (a static of this unit's hides the other: an object cannot name both) */
        if (is_internal(own) || own.kind != y.kind)
            return NONE;
        symbol_places[i] = known->second + 1;
        return known->second;
    }
    cc::AstQualifiedType type = cc::ast_builder_type_function(
        c, cc::ast_builder_type_basic(cc::AstTypeKind::Void));
    /* (of a size that is not known) */
    if (y.kind == cc::AstSymbolKind::Variable)
        type = cc::ast_builder_type_array(
            c, cc::ast_builder_type_basic(cc::AstTypeKind::Char), 0, false);
    const uint32_t s = cc::ast_builder_symbol(
        c, y.kind, name.data(), name.size(), type, cc::AstStorageClass::Extern,
        y.flags | cc::AstSymbolFlagReferenced | cc::AstSymbolFlagUsed |
            cc::AstSymbolFlagGlobal,
        0);
    if (y.place == LinkPlace::Static || y.visibility == obj::StvHidden)
        cc::ast_builder_symbol_visibility(c, s, "hidden", 6);
    else if (y.visibility == obj::StvProtected)
        cc::ast_builder_symbol_visibility(c, s, "protected", 9);
    if (y.purity)
        cc::ast_builder_symbol_purity(c, s, y.purity == 2);
    by_name.try_emplace(key_of(name), s);
    symbol_places[i] = s + 1;
    return s;
}

uint32_t LinkTaker::string(uint32_t i)
{
    if (!string_places[i]) {
        const LinkExportString &text = from->strings[i];
        string_places[i] =
            cc::ast_builder_string_data(
                c, from->string_bytes.data() + text.first, text.count,
                static_cast<uint8_t>(text.element_size),
                static_cast<uint8_t>(text.kind)) +
            1;
    }
    return string_places[i] - 1;
}

void LinkTaker::take(const LinkTake &taken)
{
    if (from != taken.from) {
        from = taken.from;
        symbol_places.clear();
        symbol_places.resize(from->symbols.size());
        string_places.clear();
        string_places.resize(from->strings.size());
    }
    const gen::PrebuiltFunctions &functions = *from->functions;
    vir::Function f{};
    const uint32_t s = symbol(taken.symbol);
    if (s == NONE)
        return;
    if (c->prebuilt_functions && c->prebuilt_functions->find(s))
        return;
    if (!functions.load(taken.symbol, &f) || !references_renumber(&f, *this))
        return;
    f.symbol = s;
    if (f.flags & vir::VirFunctionFlagEh) {
        cc::ast_builder_exceptions_ready(c, true);
        f.personality = c->eh_personality_sym;
    }
    gen::NamedBlocks named;
    named.unprotected = functions.unprotected(taken.symbol);
    gen::PrebuiltFunctions *own =
        codegen_prebuilt_functions(c, functions.target());
    own->add(s, &f, named);
    own->optimized_cost_set(s, functions.optimized_cost(taken.symbol));
    own->optimized_time_set(s, functions.optimized_time(taken.symbol));
    if (functions.inline_written(taken.symbol))
        own->inline_written_note(s);
    if (from->symbol(taken.symbol).flags & cc::AstSymbolFlagAlwaysInline) {
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagAlwaysInline);
        own->always_inline_note();
    }
}

void link_functions_take(cc::Unit *c, const common::vector<LinkTake> &takes)
{
    if (takes.empty())
        return;
    LinkTaker taker(c);
    for (const LinkTake &taken : takes)
        taker.take(taken);
}

void link_symbols_locate(
    cc::Unit *c, const common::unordered_set<common::StringKey> &in_image)
{
    c->in_image.resize(c->nsym);
    for (uint32_t s = 1; s < c->nsym; s++) {
        const SymbolInfo y = SymbolInfo::of(c, s, false);
        if ((y.kind != cc::AstSymbolKind::Function &&
             y.kind != cc::AstSymbolKind::Variable) ||
            is_internal(y))
            continue;
        const std::string_view name = object_name(c, y);
        c->in_image[s] = !name.empty() && in_image.contains(key_of(name));
    }
}

void link_symbols_give(cc::Unit *c, const LinkExports &exports,
                       const common::vector<uint8_t> &given)
{
    for (uint32_t i = 0; i < given.size(); i++) {
        const LinkExportSymbol &y = exports.symbol(i);
        if (!given[i] || y.place == LinkPlace::Outside)
            continue;
        const std::string_view name = exports.name(i);
        if (y.place == LinkPlace::Static)
            cc::ast_builder_symbol_globalize(c, y.local, name.data(),
                                             name.size());
        else
            cc::ast_builder_symbol_emit_always(c, y.local);
    }
}

} // namespace codegen

} // extern "C++"
