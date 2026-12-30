/*
 * layout-check.cpp: what C makes of each type, as _Static_asserts that another
 * compiler can check (--vcc-layout-checks).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include "common/print.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* x86-64: functions clang 23 declares itself (TARGET_HEADER_BUILTIN): naming one other than in a
   call is an error there ("builtin functions must be directly called"), so no claim about its type */
static bool x86_header_builtin(Context *c, uint32_t name)
{
    static constexpr auto names = std::to_array<std::string_view>(
        {"__rdtsc", "_m_prefetch", "_m_prefetchw", "_mm_clflush", "_mm_getcsr",
         "_mm_lfence", "_mm_mfence", "_mm_pause", "_mm_prefetch", "_mm_setcsr",
         "_mm_sfence"});

    if (!target_is_x86_64(c))
        return false;
    for (std::string_view entry : names)
        if (identifier_text(name) == entry)
            return true;
    return false;
}

static const char *tag_keyword(AstTypeKind kind)
{
    if (kind == AstTypeKind::Struct)
        return "struct ";
    if (kind == AstTypeKind::Union)
        return "union ";
    return "enum ";
}

static void size_check(common::Buffer *o, std::string_view name, uint64_t size,
                       uint32_t alignment)
{
    common::print(o, "_Static_assert(sizeof(", name, ") == ", size,
                  " && _Alignof(", name, ") == ", alignment, ", \"vcc\");\n");
}

static void layout_check_fields(Context *c, common::Buffer *o,
                                std::string_view record, uint32_t tag,
                                uint64_t base)
{
    for (const Field &f : c->types.tags[tag].fields_range()) {
        if (f.bitfield)
            continue;
        const uint64_t offset = base + f.off / 8;
        if (f.name)
            common::print(o, "_Static_assert(__builtin_offsetof(", record, ", ",
                          identifier_text(f.name), ") == ", offset,
                          ", \"vcc\");\n");
        else if (type_is_record(c, f.ty))
            layout_check_fields(c, o, record, type_at(c, f.ty)->aux, offset);
    }
}

/* the tags that are found by their name, or by their typedef's */
static void layout_check_tags(Context *c, common::Buffer *o)
{
    std::array<char, 512> name_bytes;
    for (uint32_t i = 0; i < c->types.ntag; i++) {
        const Tag &tag = c->types.tags[i];
        const AstTypeKind kind = c->types.ty[tag.ty].kind;

        if (!(tag.flags & AstRecordFlagComplete))
            continue;
        common::Buffer name = {};
        common::buffer_inline(&name, name_bytes.data(), name_bytes.size());
        if (tag.name) {
            const uint32_t s = tag_lookup(c, tag.name);
            if (!s || static_cast<uint32_t>(c->syms[s].val) != i)
                continue;
            common::print(&name, tag_keyword(kind), identifier_text(tag.name));
        } else if (tag.typedef_name) {
            const uint32_t s = symbol_lookup(c, tag.typedef_name);
            if (!s || c->syms[s].kind != AstSymbolKind::Typedef ||
                ast_type_index(c->syms[s].ty) != tag.ty)
                continue;
            common::print(&name, identifier_text(tag.typedef_name));
        } else {
            continue;
        }
        const std::string_view text = {name.p, name.n};
        size_check(o, text, tag.size, tag.align);
        if (kind != AstTypeKind::Enum) {
            layout_check_fields(c, o, text, i, 0);
        } else if (const char *integer = type_integer_name(
                       type_kind(c, c->types.ty[tag.ty].base))) {
            common::print(o, "_Static_assert(__builtin_types_compatible_p(",
                          text, ", ", integer, "), \"vcc\");\n");
        }
        common::buffer_release(&name);
    }
}

static void layout_check_toplevel(Context *c, common::Buffer *o)
{
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        const Sym &s = c->syms[c->toplevel[i]];

        if (!s.name || symbol_lookup(c, s.name) != c->toplevel[i])
            continue;
        const std::string_view name = identifier_text(s.name);
        if (s.kind == AstSymbolKind::Typedef) {
            if (type_complete(c, s.ty) && !type_is_function(c, s.ty))
                size_check(o, name, type_size(c, s.ty),
                           type_alignment(c, s.ty));
            continue;
        }
        if (s.kind != AstSymbolKind::Variable &&
            s.kind != AstSymbolKind::Function)
            continue;
        if (s.kind == AstSymbolKind::Variable && type_complete(c, s.ty))
            common::print(o, "_Static_assert(sizeof(", name,
                          ") == ", type_size(c, s.ty), ", \"vcc\");\n");
        if (s.kind == AstSymbolKind::Function && x86_header_builtin(c, s.name))
            continue;
        std::array<char, 4096> type_bytes;
        common::Buffer type = {};
        bool ok = true;
        common::buffer_fixed(&type, type_bytes.data(), type_bytes.size());
        type_spell(c, s.ty, "", &type, &ok);
        if (ok)
            common::print(o,
                          "_Static_assert(__builtin_types_compatible_p("
                          "__typeof__(",
                          name, "), ", type.p, "), \"vcc\");\n");
    }
}

/* the enumerators' values and types */
static void layout_check_enumerators(Context *c, common::Buffer *o)
{
    for (uint32_t i = 1; i < c->nsym; i++) {
        const Sym &s = c->syms[i];

        if (s.kind != AstSymbolKind::Enumerator || s.depth != 0 ||
            symbol_lookup(c, s.name) != i)
            continue;
        AstQualifiedType type = s.ty;
        if (type_kind(c, type) == AstTypeKind::Enum)
            type = type_at(c, type)->base;
        const char *integer = type_integer_name(type_kind(c, type));
        if (!integer)
            continue;
        const std::string_view name = identifier_text(s.name);
        common::print(o, "_Static_assert((", name,
                      ") == ", static_cast<int64_t>(s.val),
                      "LL && __builtin_types_compatible_p(__typeof__(", name,
                      "), ", integer, "), \"vcc\");\n");
    }
}

void layout_check(Context *c)
{
    common::Buffer o = {};

    common::print(&o, "\n/* vcc layout checks */\n");
    layout_check_tags(c, &o);
    layout_check_toplevel(c, &o);
    layout_check_enumerators(c, &o);
    if (!port::file_write_all(c->o->outfd, o.p, o.n))
        common::job_fail_errno("write error");
    common::buffer_release(&o);
}

} // namespace cc

} // extern "C++"
