/* section.c: .section and .pushsection (as_directive_section), the standard sections by name, switching
 * the current frag, and the parsing of section and symbol names (quoted or plain).  .text, .data, .bss,
 * .popsection and .previous are dispatched in as.c and use the helpers here.
 *
 * A section is a frag chain in the ElfObj; the context's cur is the frag appended to and prev the one
 * .previous returns to, with a bounded stack for .pushsection (AS_SECTION_STACK_MAX).  A frag that
 * .prefalign split goes on in its continuation, so a frag taken from cur or prev goes through
 * as_fragment_latest first.  .section flags and types are checked against ELF's
 * (SHF_MERGE needs an entry size, SHF_GROUP a group) and fail the assembly when wrong. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module as;

import :internal;

extern "C++" {

namespace as
{

/* ---------------------------------------------------------------- sections */

static int text_has_prefix(as::Text n, const char *pre)
{
    size_t k = strlen(pre);
    return n.length >= k && !memcmp(n.text, pre, k) &&
           (n.length == k || n.text[k] == '.');
}

uint32_t fragment_latest(
    as::Context *a,
    uint32_t frag) /* a frag split by .prefalign goes on in its continuation */
{
    obj::ElfFrag *first = obj::elf_frag(a->object, frag);
    if (!first->cont)
        return frag;
    /* Splits append to the active continuation. Resume at the previous
	 * endpoint when a section or saved fragment is entered again. */
    if (first->last_cont) {
        frag = first->last_cont;
    } else {
        frag = first->cont;
    }
    while (obj::elf_frag(a->object, frag)->cont)
        frag = obj::elf_frag(a->object, frag)->cont;
    first->last_cont = frag;
    return frag;
}

void fragment_switch(as::Context *a, uint32_t frag)
{
    frag = as::fragment_latest(a, frag);
    if (frag != a->fragment_current) {
        a->fragment_previous = a->fragment_current;
        a->dwarf_row_is_pending = 0;
    } /* MC drops a pending .loc */
    a->fragment_current = frag;
}

uint32_t section_standard_find(as::Context *a, const char *name)
{
    as::Text n = {.text = name, .length = static_cast<uint32_t>(strlen(name))};
    if (a->object->format == obj::ObjCoff) {
        uint32_t c = 0;
        if (as::text_equals(n, ".text")) {
            c = obj::CoffScnCode | obj::CoffScnExecute | obj::CoffScnRead;
        } else if (as::text_equals(n, ".bss")) {
            c = obj::CoffScnUninitData | obj::CoffScnRead | obj::CoffScnWrite;
        } else {
            c = obj::CoffScnInitData | obj::CoffScnRead | obj::CoffScnWrite;
        }
        return obj::coff_section(a->object, n.text, n.length, c, 0, 0);
    }
    uint32_t type = obj::ShtProgbits;
    uint64_t flags = 0;
    if (as::text_equals(n, ".text"))
        flags = obj::ShfAlloc | obj::ShfExecinstr;
    else if (as::text_equals(n, ".data"))
        flags = obj::ShfAlloc | obj::ShfWrite;
    else if (as::text_equals(n, ".bss")) {
        flags = obj::ShfAlloc | obj::ShfWrite;
        type = obj::ShtNobits;
    } else if (as::text_equals(n, ".rodata"))
        flags = obj::ShfAlloc;
    return obj::elf_section(a->object, n.text, n.length, type, flags, 0, 0);
}

int name_parse(as::Context *a, const char **pp, const char *e, as::Text *out)
{
    const char *p = as::whitespace_skip(*pp, e);
    if (p < e && *p == '"') {
        const char *s = ++p;
        while (p < e && *p != '"')
            p++;
        if (p >= e)
            return as::error_report(a, "unterminated string");
        *out = VCC_LITERAL(as::Text, s, (uint32_t)(p - s));
        *pp = p + 1;
        return 0;
    }
    const char *s = p;
    while (p < e && (as::char_is_identifier(static_cast<unsigned char>(*p)) ||
                     *p == '-' || ((*p == '@') && as::names_have_at(a))))
        p++;
    if (p == s)
        return as::error_report(a, "expected identifier");
    *out = VCC_LITERAL(as::Text, s, (uint32_t)(p - s));
    *pp = p;
    return 0;
}

/* .section name [, "flags" [, @type [, entsize]]] ; push = .pushsection */
int directive_section(as::Context *a, const char *p, const char *e, int push)
{
    as::Text name{};
    if (as::name_parse(a, &p, e, &name))
        return -1;
    uint32_t type = 0;
    uint64_t flags = 0;
    uint32_t entsize = 0, group = 0, linksec = 0, linksym = 0, unique = 0;
    int have_flags = 0, comdat = 0;
    int64_t sub = 0;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p = as::whitespace_skip(p + 1, e);
        if (push && p < e && *p != '"') { /* .pushsection name, subsection */
            if (as::expression_absolute_parse(a, &p, e, &sub))
                return -1;
            p = as::whitespace_skip(p, e);
            if (p < e && *p == ',')
                p = as::whitespace_skip(p + 1, e);
        }
        if (p < e && *p == '"') {
            have_flags = 1;
            for (p++; p < e && *p != '"'; p++) {
                switch (*p) {
                case 'a':
                    flags |= obj::ShfAlloc;
                    break;
                case 'w':
                    flags |= obj::ShfWrite;
                    break;
                case 'x':
                    flags |= obj::ShfExecinstr;
                    break;
                case 'M':
                    flags |= obj::ShfMerge;
                    break;
                case 'S':
                    flags |= obj::ShfStrings;
                    break;
                case 'T':
                    flags |= obj::ShfTls;
                    break;
                case 'o':
                    flags |= obj::ShfLinkOrder;
                    break;
                case 'e':
                    flags |= obj::ShfExclude;
                    break;
                case 'R':
                    flags |= 0x200000;
                    break; /* SHF_GNU_RETAIN */
                case 'G':
                    flags |= obj::ShfGroup;
                    break;
                default:
                    return as::error_report(a, "unknown flag '%c' in .section",
                                            *p);
                }
            }
            p++;
            p = as::whitespace_skip(p, e);
            if (p < e && *p == ',') {
                p = as::whitespace_skip(p + 1, e);
                if (p < e && (*p == '@' || *p == '%')) {
                    p++;
                    const char *s = p;
                    while (p < e && as::char_is_identifier(
                                        static_cast<unsigned char>(*p)))
                        p++;
                    as::Text t = {.text = s,
                                  .length = static_cast<uint32_t>(p - s)};
                    if (as::text_equals(t, "progbits"))
                        type = obj::ShtProgbits;
                    else if (as::text_equals(t, "nobits"))
                        type = obj::ShtNobits;
                    else if (as::text_equals(t, "note"))
                        type = obj::ShtNote;
                    else if (as::text_equals(t, "init_array"))
                        type = obj::ShtInitArray;
                    else if (as::text_equals(t, "fini_array"))
                        type = obj::ShtFiniArray;
                    else if (as::text_equals(t, "preinit_array"))
                        type = obj::ShtPreinitArray;
                    else if (as::text_equals(t, "unwind") &&
                             a->object->machine == obj::EmX8664)
                        type = obj::ShtX8664Unwind;
                    else
                        return as::error_report(a, "unknown section type");
                    p = as::whitespace_skip(p, e);
                    if ((flags & obj::ShfMerge) && p < e && *p == ',') {
                        p++;
                        int64_t es = 0;
                        if (as::expression_absolute_parse(a, &p, e, &es))
                            return -1;
                        entsize = static_cast<uint32_t>(es);
                        p = as::whitespace_skip(p, e);
                    }
                    if ((flags & obj::ShfLinkOrder) && p < e && *p == ',') {
                        /* ,sym: the section it follows is sym's */
                        p++;
                        as::Text ls{};
                        if (as::name_parse(a, &p, e, &ls))
                            return -1;
                        uint32_t ly =
                            obj::elf_sym_lookup(a->object, ls.text, ls.length);
                        if (ly &&
                            (obj::elf_symp(a->object, ly)->flags &
                             obj::EsymDefined) &&
                            !(obj::elf_symp(a->object, ly)->flags &
                              obj::EsymAbs))
                            linksec = obj::elf_frag(
                                          a->object,
                                          obj::elf_symp(a->object, ly)->frag)
                                          ->sec,
                            linksym = ly;
                        p = as::whitespace_skip(p, e);
                    }
                    if ((flags & obj::ShfGroup) && p < e && *p == ',') {
                        p++;
                        as::Text g{};
                        if (as::name_parse(a, &p, e, &g))
                            return -1;
                        group = as::symbol_intern(a, g.text, g.length);
                        p = as::whitespace_skip(p, e);
                        if (p < e && *p == ',') {
                            p = as::whitespace_skip(p + 1, e);
                            as::Text c{};
                            if (as::name_parse(a, &p, e, &c) ||
                                !as::text_equals(c, "comdat"))
                                return as::error_report(a, "expected 'comdat'");
                            comdat = 1;
                            p = as::whitespace_skip(p, e);
                        }
                    }
                    /* ,unique,N: a section of its own for each N */
                    if (p < e && *p == ',') {
                        p = as::whitespace_skip(p + 1, e);
                        as::Text u{};
                        if (as::name_parse(a, &p, e, &u) ||
                            !as::text_equals(u, "unique"))
                            return as::error_report(a, "expected 'unique'");
                        p = as::whitespace_skip(p, e);
                        if (p >= e || *p != ',')
                            return as::error_report(a, "expected comma");
                        p++;
                        int64_t id = 0;
                        if (as::expression_absolute_parse(a, &p, e, &id))
                            return -1;
                        if (id < 0)
                            return as::error_report(
                                a, "unique id must be positive");
                        if (id >= static_cast<int64_t>(UINT32_MAX))
                            return as::error_report(a,
                                                    "unique id is too large");
                        unique = static_cast<uint32_t>(id) + 1;
                        p = as::whitespace_skip(p, e);
                        if (p < e)
                            return as::error_report(
                                a, "expected end of directive");
                    }
                }
            }
        }
    }
    if (p < e && *p != ',')
        return as::error_report(a, "unexpected token in directive");
    if ((flags & obj::ShfMerge) && !entsize)
        return as::error_report(a, "entry size not specified");
    if (!type) {
        if (name.length >= 5 && !memcmp(name.text, ".note", 5))
            type = obj::ShtNote;
        else if (as::text_has_prefix(name, ".init_array"))
            type = obj::ShtInitArray;
        else if (as::text_has_prefix(name, ".bss") ||
                 as::text_has_prefix(name, ".tbss"))
            type = obj::ShtNobits;
        else if (as::text_has_prefix(name, ".fini_array"))
            type = obj::ShtFiniArray;
        else if (as::text_has_prefix(name, ".preinit_array"))
            type = obj::ShtPreinitArray;
        else
            type = obj::ShtProgbits;
    }
    if (!have_flags) {
        if (as::text_has_prefix(name, ".rodata") ||
            as::text_equals(name, ".rodata1"))
            flags = obj::ShfAlloc;
        else if (as::text_equals(name, ".fini") ||
                 as::text_equals(name, ".init") ||
                 as::text_has_prefix(name, ".text"))
            flags = obj::ShfAlloc | obj::ShfExecinstr;
        else if (as::text_has_prefix(name, ".data") ||
                 as::text_equals(name, ".data1") ||
                 as::text_has_prefix(name, ".bss") ||
                 as::text_has_prefix(name, ".init_array") ||
                 as::text_has_prefix(name, ".fini_array") ||
                 as::text_has_prefix(name, ".preinit_array"))
            flags = obj::ShfAlloc | obj::ShfWrite;
        else if (as::text_has_prefix(name, ".tdata") ||
                 as::text_has_prefix(name, ".tbss"))
            flags = obj::ShfAlloc | obj::ShfWrite | obj::ShfTls;
    }
    if (push) {
        if (a->section_stack_count >= AS_SECTION_STACK_MAX)
            return as::error_report(a, "section stack overflow");
        a->section_stack[a->section_stack_count].cur = a->fragment_current;
        a->section_stack[a->section_stack_count].prev = a->fragment_previous;
        a->section_stack_count++;
    }
    if ((flags & obj::ShfGroup) && !group)
        return as::error_report(a, "expected group name");
    uint32_t s =
        obj::elf_section_lo(a->object, name.text, name.length, type, flags,
                            entsize, group, linksec, linksym, unique);
    if (group) {
        obj::elf_reg(a->object, group);
        obj::elf_sec(a->object, s)->comdat = static_cast<uint8_t>(comdat);
    }
    { /* MC: a code section is at least 4-aligned once switched to */
        obj::ElfSec *se = obj::elf_sec(a->object, s);
        if ((se->flags & obj::ShfExecinstr) && se->align < 2 &&
            a->object->machine != obj::EmX8664)
            se->align = 2;
        if (a->gen_dwarf && (se->flags & (obj::ShfAlloc | obj::ShfExecinstr)) ==
                                (obj::ShfAlloc | obj::ShfExecinstr))
            as::gen_dwarf_section(a, s); /* (MC: ELF's .section only) */
    }
    as::fragment_switch(
        a, obj::elf_subsection(a->object, s, static_cast<int32_t>(sub)));
    return 0;
}

} // namespace as

} // extern "C++"
