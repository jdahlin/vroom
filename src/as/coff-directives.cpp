/* coff-directives.c: the directives of a COFF object (x86_64-w64-mingw32), as LLVM MC's COFFAsmParser
 * and X86AsmParser take them: .def/.scl/.type/.endef, .section with COFF flags and COMDAT selection,
 * .linkonce, .secrel32, .secidx, .rva, .symidx, .weak (a weak external), .file "name", and the .seh_*
 * family, whose unwind information the object layer builds (platform/win/unwind.cpp: each directive
 * defines a temporary label here and passes it on).  ELF's own directives (.size, .hidden, .ident,
 * .previous, ...) are unknown for COFF, as in MC.  (.cfi_* is the common code's: call-frame-information.c
 * writes MC's COFF form of .eh_frame.)
 *
 * as_directive_dispatch calls as_directive_coff first for a COFF object (a->object->format); it returns
 * 1 when it took the directive (its result in *rc), 0 to let the common directives run.  The state is
 * the open .def (a->coff_symbol_definition), reset by as_begin. */
module;

#include <string_view>
#include <limits>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module as;

import :internal;

extern "C++" {

namespace as
{

static as::Text coff_word(const char *p, const char *e)
{
    const char *s = p;
    while (p < e && (as::char_is_identifier(static_cast<unsigned char>(*p)) ||
                     *p == '@'))
        p++;
    return VCC_LITERAL(as::Text, s, (uint32_t)(p - s));
}

static int coff_end_check(as::Context *a, const char *p, const char *e)
{
    p = as::whitespace_skip(p, e);
    if (p < e) {
        return as::error_report(a, "unexpected token in directive");
    }
    return 0;
}

/* a symbol name (MC's parseIdentifier: no '-'; quoted names too) */
static int coff_identifier(as::Context *a, const char **pp, const char *e,
                           as::Text *out)
{
    const char *p = as::whitespace_skip(*pp, e);
    if (p < e && *p == '"')
        return as::name_parse(a, pp, e, out);
    as::Text t = as::coff_word(p, e);
    if (!t.length || as::char_is_digit(static_cast<unsigned char>(*p)))
        return as::error_report(a, "expected identifier in directive");
    *out = t;
    *pp = p + t.length;
    return 0;
}

/* ---------------------------------------------------------------- .section */

static int coff_section_flags(as::Context *a, const char *s, const char *e,
                              uint32_t *out)
{
    constexpr int Alloc = 1, Code = 2, Load = 4, Init = 8, Shared = 16,
                  Noload = 32, Noread = 64, Nowrite = 128, Discard = 256,
                  Info = 512;
    unsigned f = 0;
    int ro_removed = 0;
    for (; s < e; s++) {
        switch (*s) {
        case 'a':
            break;
        case 'b':
            f |= Alloc;
            if (f & Init)
                return as::error_report(
                    a, "conflicting section flags 'b' and 'd'.");
            f &= ~static_cast<unsigned>(Load);
            break;
        case 'd':
            f |= Init;
            if (f & Alloc)
                return as::error_report(
                    a, "conflicting section flags 'b' and 'd'.");
            f &= ~static_cast<unsigned>(Nowrite);
            if (!(f & Noload))
                f |= Load;
            break;
        case 'n':
            f |= Noload;
            f &= ~static_cast<unsigned>(Load);
            break;
        case 'D':
            f |= Discard;
            break;
        case 'r':
            ro_removed = 0;
            f |= Nowrite;
            if (!(f & Code))
                f |= Init;
            if (!(f & Noload))
                f |= Load;
            break;
        case 's':
            f |= Shared | Init;
            f &= ~static_cast<unsigned>(Nowrite);
            if (!(f & Noload))
                f |= Load;
            break;
        case 'w':
            f &= ~static_cast<unsigned>(Nowrite);
            ro_removed = 1;
            break;
        case 'x':
            f |= Code;
            if (!(f & Noload))
                f |= Load;
            if (!ro_removed)
                f |= Nowrite;
            break;
        case 'y':
            f |= Noread | Nowrite;
            break;
        case 'i':
            f |= Info;
            break;
        default:
            return as::error_report(a, "unknown flag");
        }
    }
    if (!f)
        f = Init;
    uint32_t c = 0;
    if (f & Code)
        c |= obj::CoffScnCode | obj::CoffScnExecute;
    if (f & Init)
        c |= obj::CoffScnInitData;
    if ((f & Alloc) && !(f & Load))
        c |= obj::CoffScnUninitData;
    if (f & Noload)
        c |= obj::CoffScnLnkRemove;
    if (f & Discard)
        c |= obj::CoffScnDiscardable;
    if (!(f & Noread))
        c |= obj::CoffScnRead;
    if (!(f & Nowrite))
        c |= obj::CoffScnWrite;
    if (f & Shared)
        c |= obj::CoffScnShared;
    if (f & Info)
        c |= obj::CoffScnLnkInfo;
    *out = c;
    return 0;
}

static int coff_selection(as::Text t)
{
    static const auto names = std::to_array<const char *const>(
        {"one_only", "discard", "same_size", "same_contents", "associative",
         "largest", "newest"});
    for (int i = 0; i < 7; i++)
        if (as::text_equals(t, names[static_cast<size_t>(i)]))
            return i + 1; /* IMAGE_COMDAT_SELECT_NODUPLICATES.. */
    return 0;
}

/* .section name[, "flags"[, selection, comdat-symbol]]; push: .pushsection */
static int coff_section(as::Context *a, const char *p, const char *e, int push)
{
    as::Text name{};
    const char *q = as::whitespace_skip(p, e);
    if (q >= e ||
        (*q != '"' && !as::char_is_identifier(static_cast<unsigned char>(*q)) &&
         *q != '@'))
        return as::error_report(a, "expected identifier in directive");
    if (as::name_parse(a, &p, e, &name))
        return -1;
    uint32_t chars =
                 obj::CoffScnInitData | obj::CoffScnRead | obj::CoffScnWrite,
             comdat = 0;
    int selection = 0;
    int64_t unique_id = -1;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p = as::whitespace_skip(p + 1, e);
        if (p >= e || *p != '"')
            return as::error_report(a, "expected string in directive");
        const char *s = ++p;
        while (p < e && *p != '"')
            p++;
        if (p >= e)
            return as::error_report(a, "unterminated string");
        if (as::coff_section_flags(a, s, p, &chars))
            return -1;
        if (name.length >= 6 && !memcmp(name.text, ".debug", 6))
            chars |= obj::CoffScnDiscardable; /* (MC: implicitly) */
        p = as::whitespace_skip(p + 1, e);
    }
    if (p < e && *p == ',') {
        p = as::whitespace_skip(p + 1, e);
        as::Text g{};
        as::Text t = as::coff_word(p, e);
        if (as::text_equals(t, "unique"))
            goto unique;
        if (!t.length ||
            !as::char_is_identifier_start(static_cast<unsigned char>(*p)))
            return as::error_report(a, "expected comdat type such as 'discard' "
                                       "or 'largest' after protection bits");
        selection = as::coff_selection(t);
        if (!selection)
            return as::error_report(a, "unrecognized COMDAT type '%.*s'",
                                    static_cast<int>(t.length), t.text);
        chars |= obj::CoffScnLnkComdat;
        p = as::whitespace_skip(p + t.length, e);
        if (p >= e || *p != ',')
            return as::error_report(a, "expected comma in directive");
        p++;
        if (as::whitespace_skip(p, e) >= e || as::name_parse(a, &p, e, &g))
            return as::error_report(a, "expected identifier in directive");
        comdat = as::symbol_intern(a, g.text, g.length);
        p = as::whitespace_skip(p, e);
        if (p < e && *p == ',') {
            p = as::whitespace_skip(p + 1, e);
            if (!as::text_equals(as::coff_word(p, e), "unique"))
                return as::error_report(a, "expected 'unique'");
        unique:
            p = as::whitespace_skip(p + 6, e);
            if (p >= e || *p != ',')
                return as::error_report(a, "expected comma");
            p++;
            if (as::expression_absolute_parse(a, &p, e, &unique_id))
                return -1;
            if (unique_id < 0 || unique_id >= static_cast<int64_t>(UINT32_MAX))
                return as::error_report(a, "unique id must be positive");
        }
    }
    if (as::coff_end_check(a, p, e))
        return -1;
    if (push) {
        if (a->section_stack_count >= AS_SECTION_STACK_MAX)
            return as::error_report(a, "section stack overflow");
        a->section_stack[a->section_stack_count].cur = a->fragment_current;
        a->section_stack[a->section_stack_count].prev = a->fragment_previous;
        a->section_stack_count++;
    }
    uint32_t s = 0;
    if (unique_id >= 0) {
        s = obj::coff_section_unique(a->object, name.text, name.length, chars,
                                     comdat, selection,
                                     static_cast<uint32_t>(unique_id));
    } else {
        s = obj::coff_section(a->object, name.text, name.length, chars, comdat,
                              selection);
    }
    if (comdat)
        obj::elf_reg(a->object, comdat);
    as::fragment_switch(a, s);
    return 0;
}

static int coff_linkonce(as::Context *a, const char *p, const char *e)
{
    int selection = obj::CoffSelectAny;
    p = as::whitespace_skip(p, e);
    if (p < e && as::char_is_identifier_start(static_cast<unsigned char>(*p))) {
        as::Text t = as::coff_word(p, e);
        selection = as::coff_selection(t);
        if (!selection)
            return as::error_report(a, "unrecognized COMDAT type '%.*s'",
                                    static_cast<int>(t.length), t.text);
        p += t.length;
    }
    obj::ElfSec *se = obj::elf_sec(
        a->object, obj::elf_frag(a->object, a->fragment_current)->sec);
    if (selection == obj::CoffSelectAssociative)
        return as::error_report(
            a, "cannot make section associative with .linkonce");
    if (se->flags & obj::CoffScnLnkComdat)
        return as::error_report(a, "section '%s' is already linkonce",
                                se->name);
    if (as::coff_end_check(a, p, e))
        return -1;
    se->comdat = static_cast<uint8_t>(selection);
    se->flags |= obj::CoffScnLnkComdat;
    return 0;
}

/* ---------------------------------------------------------------- .def .scl .type .endef */

static int coff_symbol_definition(as::Context *a, char what, const char *p,
                                  const char *e)
{
    obj::ElfObj *o = a->object;
    if (what == 'd') {
        as::Text n{};
        if (as::coff_identifier(a, &p, e, &n))
            return -1;
        uint32_t y = as::symbol_intern(a, n.text, n.length),
                 open = a->coff_symbol_definition;
        a->coff_symbol_definition = y;
        if (open)
            return as::error_report(a, "starting a new symbol definition "
                                       "without completing the previous one");
        return 0;
    }
    if (what == 'e') {
        if (!a->coff_symbol_definition)
            return as::error_report(
                a, "ending symbol definition without starting one");
        a->coff_symbol_definition = 0;
        return 0;
    }
    int64_t v = 0;
    if (as::expression_absolute_parse(a, &p, e, &v))
        return -1;
    if (as::coff_end_check(a, p, e))
        return -1;
    uint32_t y = a->coff_symbol_definition;
    if (what == 's') {
        if (!y)
            return as::error_report(
                a, "storage class specified outside of symbol definition");
        if (v & ~static_cast<int64_t>(0xff))
            return as::error_report(a,
                                    "storage class value '%lld' out of range",
                                    static_cast<long long>(v));
        obj::elf_reg(o, y);
        obj::elf_symp(o, y)->coff_class = static_cast<uint8_t>(v);
        return 0;
    }
    if (!y)
        return as::error_report(
            a, "symbol type specified outside of a symbol definition");
    if (v & ~static_cast<int64_t>(0xffff))
        return as::error_report(a, "type value '%lld' out of range",
                                static_cast<long long>(v));
    obj::elf_reg(o, y);
    obj::elf_symp(o, y)->coff_type = static_cast<uint16_t>(v);
    return 0;
}

/* ---------------------------------------------------------------- symbol references */

/* .secrel32 sym[+off], .secidx sym, .symidx sym: one symbol, a relocation of kind type */
static int coff_symbol_reference(as::Context *a, const char *p, const char *e,
                                 int size, uint32_t type, int offset_allowed)
{
    as::Text n{};
    if (as::coff_identifier(a, &p, e, &n))
        return -1;
    int64_t off = 0;
    p = as::whitespace_skip(p, e);
    if (offset_allowed && p < e && *p == '+') {
        if (as::expression_absolute_parse(a, &p, e, &off))
            return -1;
        if (off < 0 || off > static_cast<int64_t>(UINT32_MAX))
            return as::error_report(
                a, "invalid '.secrel32' directive offset, can't be less than "
                   "zero or greater than std::numeric_limits<uint32_t>::max()");
    }
    if (as::coff_end_check(a, p, e))
        return -1;
    as::Value v = {
        .add = as::symbol_intern(a, n.text, n.length), .sub = 0, .c = off};
    obj::elf_reg(a->object, v.add);
    return as::value_emit_relocation(a, size, &v, type);
}

/* .rva sym[(+|-)off], ...: image-relative (ADDR32NB) */
static int coff_rva(as::Context *a, const char *p, const char *e)
{
    for (;;) {
        as::Text n{};
        if (as::coff_identifier(a, &p, e, &n))
            return -1;
        int64_t off = 0;
        p = as::whitespace_skip(p, e);
        if (p < e && (*p == '+' || *p == '-')) {
            if (as::expression_absolute_parse(a, &p, e, &off))
                return -1;
            if (off < INT32_MIN || off > INT32_MAX)
                return as::error_report(
                    a, "invalid '.rva' directive offset, can't be less than "
                       "-2147483648 or greater than 2147483647");
        }
        as::Value v = {
            .add = as::symbol_intern(a, n.text, n.length), .sub = 0, .c = off};
        obj::elf_reg(a->object, v.add);
        if (as::value_emit_relocation(a, 4, &v, RVccCoffImgrel32))
            return -1;
        p = as::whitespace_skip(p, e);
        if (p >= e)
            return 0;
        if (*p != ',')
            return as::error_report(a, "unexpected token in directive");
        p++;
    }
}

/* .weak / .weak_anti_dep name, ...: a weak external */
static int coff_weak(as::Context *a, const char *p, const char *e,
                     int characteristics)
{
    for (;;) {
        as::Text n{};
        if (as::name_parse(a, &p, e, &n))
            return -1;
        uint32_t y = as::symbol_intern(a, n.text, n.length);
        obj::elf_reg(a->object, y);
        obj::elf_bind(a->object, y, obj::StbWeak);
        obj::elf_symp(a->object, y)->coff_weak =
            static_cast<uint8_t>(characteristics);
        p = as::whitespace_skip(p, e);
        if (p >= e)
            return 0;
        if (*p != ',')
            return as::error_report(a, "unexpected token in directive");
        p++;
    }
}

/* ---------------------------------------------------------------- .seh_* */

/* %reg or its number: a general register (xmm = 0) or an XMM register */
static int coff_seh_register(as::Context *a, const char **pp, const char *e,
                             int xmm, unsigned *reg)
{
    static const auto gpr = std::to_array<const char *const>(
        {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"});
    const char *p = as::whitespace_skip(*pp, e);
    if (p < e && as::char_is_digit(static_cast<unsigned char>(*p))) {
        int64_t v = 0;
        if (as::expression_absolute_parse(a, &p, e, &v))
            return -1;
        if (v < 0 || v > 31)
            return as::error_report(
                a, "incorrect register number for use with this directive");
        *reg = static_cast<unsigned>(v);
        *pp = p;
        return 0;
    }
    if (p < e && *p == '%')
        p++;
    as::Text t = as::coff_word(p, e);
    std::array<char, 8> n = {0};
    for (uint32_t i = 0; i < t.length && i < 7; i++)
        n[i] = static_cast<char>(
            as::char_to_lower(static_cast<unsigned char>(t.text[i])));
    int r = -1,
        cls =
            -1; /* cls 0 a 64-bit GPR, 1 an XMM register, 2 another register */
    for (int i = 0; i < 8; i++)
        if (!strcmp(n.data(), gpr[static_cast<size_t>(i)]))
            r = i, cls = 0;
    if (n[0] == 'r' && as::char_is_digit(static_cast<unsigned char>(n[1]))) {
        int k = atoi(n.data() + 1);
        size_t dl = strspn(n.data() + 1, "0123456789");
        if (k >= 8 && k <= 31)
            r = k, cls = n[1 + dl] ? 2 : 0;
    }
    if (!strncmp(n.data(), "xmm", 3) &&
        as::char_is_digit(static_cast<unsigned char>(n[3]))) {
        int k = atoi(n.data() + 3);
        if (k <= 31)
            r = k, cls = 1;
    }
    if (cls < 0 && t.length && t.length < 6)
        cls = 2; /* eax, ymm0, ...: a register of another class */
    if (r < 0 && cls != 2)
        return as::error_report(a, "invalid register name");
    if (cls != xmm)
        return as::error_report(
            a, "register is not supported for use with this directive");
    *reg = static_cast<unsigned>(r);
    *pp = p + t.length;
    return 0;
}

static int coff_seh_result(as::Context *a, const char *message)
{
    if (message) {
        return as::error_report(a, "%s", message);
    }
    return 0;
}

/* arm64: .seh_* of one instruction, as LLVM spells them, to its unwind code
   ("ARM64 exception handling", "Unwind codes": #X, #Z its fields); 1 if d is
   one, with *rc */
static int coff_seh_arm64(as::Context *a, as::Text d, const char *p,
                          const char *e, int *rc)
{
    /* what a directive takes and its code: `bits` bits of the offset below
       the register's, less one unit when pre-indexed */
    struct Save {
        const char *name;
        char file; /* x, d, or 0: fp and lr */
        uint8_t first, last;
        uint16_t opcode;
        uint8_t bits;
        bool is_indexed;
    };
    static constexpr std::array<Save, 11> saves = {{
        {.name = "save_fplr",
         .file = 0,
         .first = 0,
         .last = 0,
         .opcode = 0x40,
         .bits = 6,
         .is_indexed = false},
        {.name = "save_fplr_x",
         .file = 0,
         .first = 0,
         .last = 0,
         .opcode = 0x80,
         .bits = 6,
         .is_indexed = true},
        {.name = "save_regp",
         .file = 'x',
         .first = 19,
         .last = 28,
         .opcode = 0xc800,
         .bits = 6,
         .is_indexed = false},
        {.name = "save_regp_x",
         .file = 'x',
         .first = 19,
         .last = 28,
         .opcode = 0xcc00,
         .bits = 6,
         .is_indexed = true},
        {.name = "save_reg",
         .file = 'x',
         .first = 19,
         .last = 30,
         .opcode = 0xd000,
         .bits = 6,
         .is_indexed = false},
        {.name = "save_reg_x",
         .file = 'x',
         .first = 19,
         .last = 30,
         .opcode = 0xd400,
         .bits = 5,
         .is_indexed = true},
        {.name = "save_lrpair",
         .file = 'x',
         .first = 19,
         .last = 27,
         .opcode = 0xd600,
         .bits = 6,
         .is_indexed = false},
        {.name = "save_fregp",
         .file = 'd',
         .first = 8,
         .last = 14,
         .opcode = 0xd800,
         .bits = 6,
         .is_indexed = false},
        {.name = "save_fregp_x",
         .file = 'd',
         .first = 8,
         .last = 14,
         .opcode = 0xda00,
         .bits = 6,
         .is_indexed = true},
        {.name = "save_freg",
         .file = 'd',
         .first = 8,
         .last = 15,
         .opcode = 0xdc00,
         .bits = 6,
         .is_indexed = false},
        {.name = "save_freg_x",
         .file = 'd',
         .first = 8,
         .last = 15,
         .opcode = 0xde00,
         .bits = 5,
         .is_indexed = true},
    }};
    std::array<uint8_t, 4> bytes{};
    uint32_t length = 1;
    const Save *save = nullptr;
    for (const Save &one : saves)
        if (as::text_equals(d, one.name))
            save = &one;
    *rc = -1;
    if (save) {
        int64_t reg = save->first, offset = 0;
        if (save->file) {
            p = as::whitespace_skip(p, e);
            as::Text name = as::coff_word(p, e);
            reg = -1;
            if (as::text_equals(name, "lr")) {
                reg = 30;
            } else if (name.length >= 2 && name.length <= 3 &&
                       name.text[0] == save->file) {
                reg = 0;
                for (uint32_t i = 1; i < name.length; i++)
                    reg = reg * 10 + (name.text[i] - '0');
            }
            if (reg < save->first || reg > save->last) {
                as::error_report(a, "invalid register name");
                return 1;
            }
            p = as::whitespace_skip(p + name.length, e);
            if (p >= e || *p != ',') {
                as::error_report(a, "you must specify an offset on the stack");
                return 1;
            }
            p++;
        }
        if (as::expression_absolute_parse(a, &p, e, &offset) ||
            as::coff_end_check(a, p, e))
            return 1;
        int64_t field = offset / 8;
        if (save->is_indexed)
            field--;
        if (offset % 8 || field < 0 || field >> save->bits) {
            as::error_report(a, "invalid save offset");
            return 1;
        }
        int64_t number = reg - save->first;
        if (as::text_equals(d, "save_lrpair")) {
            if (number % 2) {
                as::error_report(a, "invalid register name");
                return 1;
            }
            number /= 2;
        }
        const auto code =
            static_cast<uint32_t>(save->opcode | number << save->bits | field);
        if (save->file) {
            length = 2;
            bytes[0] = static_cast<uint8_t>(code >> 8);
        }
        bytes[length - 1] = static_cast<uint8_t>(code);
    } else if (as::text_equals(d, "stackalloc")) {
        int64_t size = 0;
        if (as::expression_absolute_parse(a, &p, e, &size) ||
            as::coff_end_check(a, p, e))
            return 1;
        const int64_t units = size / 16;
        if (size <= 0 || size % 16 || units >> 24) {
            as::error_report(a, "invalid stack allocation size");
            return 1;
        }
        if (units < 32) { /* alloc_s */
            bytes[0] = static_cast<uint8_t>(units);
        } else if (units < 2048) { /* alloc_m */
            length = 2;
            bytes[0] = static_cast<uint8_t>(0xc0 | units >> 8);
            bytes[1] = static_cast<uint8_t>(units);
        } else { /* alloc_l */
            length = 4;
            bytes[0] = 0xe0;
            bytes[1] = static_cast<uint8_t>(units >> 16);
            bytes[2] = static_cast<uint8_t>(units >> 8);
            bytes[3] = static_cast<uint8_t>(units);
        }
    } else if (as::text_equals(d, "add_fp")) {
        int64_t offset = 0;
        if (as::expression_absolute_parse(a, &p, e, &offset) ||
            as::coff_end_check(a, p, e))
            return 1;
        if (offset < 0 || offset % 8 || offset / 8 > 255) {
            as::error_report(a, "invalid frame pointer offset");
            return 1;
        }
        length = 2;
        bytes[0] = 0xe2;
        bytes[1] = static_cast<uint8_t>(offset / 8);
    } else {
        if (as::text_equals(d, "set_fp"))
            bytes[0] = 0xe1;
        else if (as::text_equals(d, "nop"))
            bytes[0] = 0xe3;
        else if (as::text_equals(d, "save_next"))
            bytes[0] = 0xe6;
        else if (as::text_equals(d, "pac_sign_lr"))
            bytes[0] = 0xfc;
        else
            return 0;
        if (as::coff_end_check(a, p, e))
            return 1;
    }
    *rc = as::coff_seh_result(
        a, obj::coff_seh_arm64_code(a->object, bytes.data(), length));
    return 1;
}

/* d: the directive after ".seh_" */
static int coff_seh(as::Context *a, as::Text d, const char *p, const char *e)
{
    obj::ElfObj *o = a->object;
    const char *bad = nullptr;
    const std::string_view directive(d.text, d.length);
    int arm64_result = 0;
    if (o->machine == obj::EmAarch64 &&
        as::coff_seh_arm64(a, d, p, e, &arm64_result))
        return arm64_result;
    if (directive == "proc") {
        as::Text n{};
        if (as::coff_identifier(a, &p, e, &n))
            return -1;
        if (as::coff_end_check(a, p, e))
            return -1;
        uint32_t y = as::symbol_intern(a, n.text, n.length);
        if (obj::coff_seh_open(o))
            return as::error_report(
                a, "Starting a function before ending the previous one!");
        return as::coff_seh_result(
            a, obj::coff_seh_proc(o, y, as::label_temporary_define(a)));
    }
    if (directive == "handler") {
        as::Text n{};
        int unwind = 0, except = 0;
        if (as::coff_identifier(a, &p, e, &n))
            return -1;
        p = as::whitespace_skip(p, e);
        if (p >= e || *p != ',')
            return as::error_report(
                a, "you must specify one or both of @unwind or @except");
        for (int k = 0; k < 2; k++) {
            p = as::whitespace_skip(p + 1, e);
            if (p >= e || (*p != '@' && *p != '%'))
                return as::error_report(
                    a, "a handler attribute must begin with '@' or '%%'");
            as::Text t = as::coff_word(p + 1, e);
            if (as::text_equals(t, "unwind"))
                unwind = 1;
            else if (as::text_equals(t, "except"))
                except = 1;
            else
                return as::error_report(a, "expected @unwind or @except");
            p = as::whitespace_skip(p + 1 + t.length, e);
            if (p >= e || *p != ',')
                break;
        }
        if (as::coff_end_check(a, p, e))
            return -1;
        return as::coff_seh_result(
            a, obj::coff_seh_handler(o, as::symbol_intern(a, n.text, n.length),
                                     unwind, except));
    }
    if ((directive == "endproc" || directive == "endprologue" ||
         directive == "handlerdata" || directive == "startepilogue" ||
         directive == "endepilogue" || directive == "endfunclet" ||
         directive == "unwindv2start" || directive == "splitchained") &&
        as::coff_end_check(a, p, e))
        return -1;
    if ((bad = obj::coff_seh_check(o)))
        return as::error_report(a, "%s", bad);
    if (directive == "endproc") {
        uint32_t s = 0;
        if ((bad = obj::coff_seh_end(o, as::label_temporary_define(a), &s)))
            return as::error_report(a, "%s", bad);
        as::fragment_switch(a, s);
        return 0;
    }
    if (directive == "handlerdata") {
        uint32_t s = 0;
        if ((bad = obj::coff_seh_handler_data(o, &s)))
            return as::error_report(a, "%s", bad);
        as::fragment_switch(a, s);
        return 0;
    }
    if (directive == "endprologue")
        return as::coff_seh_result(
            a, obj::coff_seh_end_prologue(o, as::label_temporary_define(a)));
    if (directive == "startepilogue" || directive == "endepilogue")
        return as::coff_seh_result(
            a, obj::coff_seh_epilogue(o, directive == "startepilogue",
                                      as::label_temporary_define(a)));
    if (directive == "endfunclet" || directive == "unwindv2start")
        return 0; /* (nothing in version 1 for x86-64) */
    if (directive == "unwindversion") {
        int64_t v = 0;
        if (as::expression_absolute_parse(a, &p, e, &v) ||
            as::coff_end_check(a, p, e))
            return -1;
        if (v == 1)
            return 0;
        if (v == 2)
            return as::error_report(a, "unsupported: .seh_unwindversion 2 (vcc "
                                       "writes UNWIND_INFO version 1)");
        return as::error_report(
            a, "Unsupported version specified in .seh_unwindversion");
    }
    if (directive == "splitchained")
        return as::error_report(
            a, "unsupported: .seh_splitchained (chained unwind information)");
    if (directive == "stackalloc") {
        int64_t v = 0;
        if (as::expression_absolute_parse(a, &p, e, &v) ||
            as::coff_end_check(a, p, e))
            return -1;
        return as::coff_seh_result(
            a, obj::coff_seh_alloc(
                   o, as::label_temporary_define(a),
                   static_cast<uint64_t>(static_cast<uint32_t>(v))));
    }
    if (directive == "pushframe") {
        int code = 0;
        p = as::whitespace_skip(p, e);
        if (p < e && *p == '@') {
            as::Text t = as::coff_word(p + 1, e);
            if (!as::text_equals(t, "code"))
                return as::error_report(a, "expected @code");
            code = 1;
            p += 1 + t.length;
        }
        if (as::coff_end_check(a, p, e))
            return -1;
        return as::coff_seh_result(
            a,
            obj::coff_seh_push_frame(o, as::label_temporary_define(a), code));
    }
    int xmm = directive == "savexmm";
    if (directive == "pushreg" || directive == "setframe" ||
        directive == "savereg" || xmm) {
        unsigned reg = 0;
        int64_t off = 0;
        if (as::coff_seh_register(a, &p, e, xmm, &reg))
            return -1;
        if (directive != "pushreg") {
            p = as::whitespace_skip(p, e);
            if (p >= e || *p != ',')
                return as::error_report(
                    a, directive == "setframe"
                           ? "you must specify a stack pointer offset"
                           : "you must specify an offset on the stack");
            p++;
            if (as::expression_absolute_parse(a, &p, e, &off))
                return -1;
        }
        if (as::coff_end_check(a, p, e))
            return -1;
        if (!xmm && reg >= 16) /* (APX r16-r31: UNWIND_INFO version 3, MC) */
            return as::error_report(
                a, ".seh_%.*s with an extended register requires unwind v3",
                static_cast<int>(d.length), d.text);
        uint32_t label = as::label_temporary_define(a);
        if (directive == "pushreg")
            return as::coff_seh_result(a,
                                       obj::coff_seh_push_reg(o, label, reg));
        if (directive == "setframe")
            return as::coff_seh_result(
                a, obj::coff_seh_set_frame(
                       o, label, reg,
                       static_cast<uint64_t>(static_cast<uint32_t>(off))));
        if (directive == "savereg")
            return as::coff_seh_result(
                a, obj::coff_seh_save_reg(
                       o, label, reg,
                       static_cast<uint64_t>(static_cast<uint32_t>(off))));
        return as::coff_seh_result(
            a, obj::coff_seh_save_xmm(
                   o, label, reg,
                   static_cast<uint64_t>(static_cast<uint32_t>(off))));
    }
    return as::error_report(a, "unknown directive");
}

/* ---------------------------------------------------------------- dispatch */

int directive_coff(as::Context *a, as::Text w, const char *p, const char *e,
                   int *rc)
{
    const char *d = w.text + 1;
    size_t n = w.length - 1;
    const std::string_view directive(d, n);
    if (n > 4 && !memcmp(d, "seh_", 4)) {
        *rc = as::coff_seh(a, VCC_LITERAL(as::Text, d + 4, (uint32_t)(n - 4)),
                           p, e);
        return 1;
    }
    if (directive == "def") {
        *rc = as::coff_symbol_definition(a, 'd', p, e);
        return 1;
    }
    if (directive == "scl") {
        *rc = as::coff_symbol_definition(a, 's', p, e);
        return 1;
    }
    if (directive == "type") {
        *rc = as::coff_symbol_definition(a, 't', p, e);
        return 1;
    }
    if (directive == "endef") {
        *rc = as::coff_symbol_definition(a, 'e', p, e);
        return 1;
    }
    if (directive == "section") {
        *rc = as::coff_section(a, p, e, 0);
        return 1;
    }
    if (directive == "pushsection") {
        *rc = as::coff_section(a, p, e, 1);
        return 1;
    }
    if (directive == "linkonce") {
        *rc = as::coff_linkonce(a, p, e);
        return 1;
    }
    if (directive == "secrel32") {
        *rc = as::coff_symbol_reference(a, p, e, 4, RVccCoffSecrel32, 1);
        return 1;
    }
    if (directive == "secidx") {
        *rc = as::coff_symbol_reference(a, p, e, 2, RVccCoffSection, 0);
        return 1;
    }
    if (directive == "symidx") {
        *rc = as::coff_symbol_reference(a, p, e, 4, RVccCoffSymidx, 0);
        return 1;
    }
    if (directive == "rva") {
        *rc = as::coff_rva(a, p, e);
        return 1;
    }
    if (directive == "weak") {
        *rc = as::coff_weak(a, p, e, 3);
        return 1;
    } /* IMAGE_WEAK_EXTERN_SEARCH_ALIAS */
    if (directive == "weak_anti_dep") {
        *rc = as::coff_weak(a, p, e, 4);
        return 1;
    } /* IMAGE_WEAK_EXTERN_ANTI_DEPENDENCY */
    if (directive == "file") {
        const char *q = as::whitespace_skip(p, e);
        if (q < e &&
            *q ==
                '"') { /* .file "name": a .file symbol (.file N "name" is DWARF's) */
            std::array<char, 4096> buf;
            size_t k = 0;
            if (static_cast<size_t>(e - q) > sizeof buf) {
                *rc = as::error_report(a, "string too long");
                return 1;
            }
            if (as::string_parse(a, &q, e, buf.data(), &k)) {
                *rc = -1;
                return 1;
            }
            obj::coff_file_name(a->object, buf.data(),
                                static_cast<uint32_t>(k));
            *rc = 0;
            return 1;
        }
        return 0;
    }
    /* ELF's directives: unknown in MC's COFF parser */
    if (directive == "size" || directive == "hidden" ||
        directive == "protected" || directive == "internal" ||
        directive == "local" || directive == "symver" ||
        directive == "weakref" || directive == "ident" ||
        directive == "subsection" || directive == "previous" ||
        directive == "rodata" || directive == "tlsdesccall" ||
        directive == "variant_pcs" ||
        ((directive == "inst" || directive == "ltorg" || directive == "pool") &&
         a->object->machine == obj::EmX8664)) {
        *rc = as::error_report(a, "unknown directive");
        return 1;
    }
    return 0;
}

} // namespace as

} // extern "C++"
