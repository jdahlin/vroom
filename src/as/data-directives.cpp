/* data-directives.c: the directives that put bytes into a section: .byte/.short/.long/.quad and their
 * aliases, .octa, strings, floats, .base64, alignment, .comm, .space, .fill, .org, .incbin, .reloc,
 * .inst, LEB128.
 *
 * A value that is not a constant becomes a fixup through as_value_emit (resolved or turned into a
 * relocation by the object); .uleb128/.sleb128 of a label difference and .skip with a layout-dependent
 * count become variable items (variable-items.c) instead of bytes.  .incbin reads the file at assembly
 * time, relative to the context's directory (as_include_directory_set) unless the path is absolute.
 * as_data_relocation_type is thread-local state that carries an x86 sym@MOD relocation type from the
 * operand parser to as_value_emit.  Bad operands fail the assembly through as_error_report. */
#include "common/bytes.h"
#include "common/format.h"
#include "port/strings.h"
#include "common/int128.h"
#include <algorithm>
#include <array>
#include <string_view>
#include <bit>
#include "port/fd.h"
#include "as-internal.h"
#include "port/reserve.h"
#include <ctype.h>
#include "port/cpu.h"
#include <limits>
#include <math.h>

namespace as
{

/* ---------------------------------------------------------------- data */

static thread_local uint32_t
    data_relocation_type; /* x86 data with sym@MOD: the relocation type as_value_emit uses */

VPRIV int value_emit(as::Context *a, int size, as::Value *v)
{
    obj::ElfObj *o = a->object;
    obj::elf_data(o, a->fragment_current);
    if (obj::elf_sec(o, obj::elf_frag(o, a->fragment_current)->sec)->type ==
        obj::ShtNobits) { /* zeros only (MC) */
        as::value_fold(a, v);
        if (v->add || v->sub || v->c)
            return as::error_report(
                a, "cannot have non-zero initializers in a NOBITS section");
        obj::elf_fill(o, a->fragment_current, static_cast<uint64_t>(size), 0);
        return 0;
    }
    uint64_t off = obj::elf_frag(o, a->fragment_current)->size;
    uint8_t *p =
        obj::elf_grow(o, a->fragment_current, static_cast<size_t>(size));
    as::value_fold(a, v);
    if (!v->add && !v->sub) {
        int64_t x = v->c;
        if (size < 8) {
            int64_t lo = -(static_cast<int64_t>(1) << (8 * size - 1)),
                    hi = (static_cast<int64_t>(1) << (8 * size)) - 1;
            if (x < lo || x > hi)
                return as::error_report(a, "out of range literal value");
        }
        common::bytes_store(p, static_cast<uint64_t>(x), size);
        return 0;
    }
    memset(p, 0, static_cast<size_t>(size));
    uint32_t t = 0;
    if (size == 8) {
        t = RAarch64Abs64;
    } else if (size == 4) {
        t = RAarch64Abs32;
    } else if (size == 2) {
        t = RAarch64Abs16;
    } else {
        t = RVccAbs8;
    }
    if (as::data_relocation_type) {
        t = as::data_relocation_type;
    } else if (o->machine == obj::EmX8664) {
        if (size == 8) {
            t = RX866464;
        } else if (size == 4) {
            t = RX866432;
        } else if (size == 2) {
            t = RX866416;
        } else {
            t = RX86648;
        }
    }
    obj::elf_fixup(o, a->fragment_current, off, p, t, *v);
    return 0;
}

VPRIV int value_emit_relocation(as::Context *a, int size, as::Value *v,
                                uint32_t type)
{
    as::data_relocation_type = type;
    int r = as::value_emit(a, size, v);
    as::data_relocation_type = 0;
    return r;
}

/* .octa: 16-byte integer literals (only literals: 128-bit expressions do not exist here) */
VPRIV int directive_octa(as::Context *a, const char *p, const char *e)
{
    for (p = as::whitespace_skip(p, e); p < e;) {
        common::UInt128 x = 0;
        int neg = 0;
        if (*p == '-') {
            neg = 1;
            p++;
        }
        if (p + 1 < e && p[0] == '0' && (p[1] | 32) == 'x') {
            const char *s = p += 2;
            while (p < e &&
                   as::char_is_hex_digit(static_cast<unsigned char>(*p))) {
                x = x * 16 + static_cast<unsigned>(common::hex_digit_value(*p));
                p++;
            }
            if (p == s)
                return as::error_report(a, "invalid hexadecimal number");
        } else if (p < e && as::char_is_digit(static_cast<unsigned char>(*p))) {
            while (p < e && as::char_is_digit(static_cast<unsigned char>(*p)))
                x = x * 10 + static_cast<unsigned>(*p++ - '0');
        } else
            return as::error_report(a, "unexpected token in '.octa' directive");
        if (neg)
            x = -x;
        obj::elf_data(a->object, a->fragment_current);
        uint8_t *q = obj::elf_grow(a->object, a->fragment_current, 16);
        common::bytes_store(q, x, 16);
        p = as::whitespace_skip(p, e);
        if (p >= e)
            break;
        if (*p != ',')
            return as::error_report(a, "unexpected token in directive");
        p = as::whitespace_skip(p + 1, e);
    }
    return 0;
}

/* .reloc offset, R_AARCH64_<type>[, expr]: a relocation at a constant offset of the current section */
/* a .reloc fixup goes among its frag's fixups in offset order (MC) */
static void reloc_fixup_add(obj::ElfObj *o, uint32_t f, uint64_t off,
                            uint8_t *at, uint32_t type, as::Value v)
{
    obj::elf_fixup(o, f, off, at, type, v);
    auto *fx = reinterpret_cast<obj::ElfFix *>(o->fixes.base);
    obj::ElfFrag *fr = obj::elf_frag(o, f);
    uint32_t id = o->nfix - 1;
    if (fr->fix_head == id)
        return;
    uint32_t prev = 0, k = fr->fix_head;
    while (k != id && fx[k].off <= off) {
        prev = k;
        k = fx[k].next;
    }
    if (k == id)
        return;
    /* unlink the tail, insert before k */
    uint32_t t = k;
    while (fx[t].next != id)
        t = fx[t].next;
    fx[t].next = 0;
    fr->fix_tail = t;
    fx[id].next = k;
    if (k == fr->fix_head)
        fr->fix_head = id;
    else
        fx[prev].next = id;
}

VPRIV int directive_reloc(as::Context *a, const char *p, const char *e)
{
    static const struct {
        const char *n;
        uint32_t t;
    } types[] = {
        {.n = "R_AARCH64_ABS64", .t = RAarch64Abs64},
        {.n = "R_AARCH64_ABS32", .t = RAarch64Abs32},
        {.n = "R_AARCH64_ABS16", .t = RAarch64Abs16},
        {.n = "R_AARCH64_PREL64", .t = RAarch64Prel64},
        {.n = "R_AARCH64_PREL32", .t = RAarch64Prel32},
        {.n = "R_AARCH64_PREL16", .t = RAarch64Prel16},
        {.n = "R_AARCH64_NONE", .t = RAarch64None},
        {.n = "R_AARCH64_TLSDESC_CALL", .t = RAarch64TlsdescCall},
        {.n = "R_AARCH64_TLS_DTPREL64", .t = RAarch64TlsDtprel64},
        {.n = "BFD_RELOC_NONE", .t = RAarch64None},
        {.n = "BFD_RELOC_64", .t = RAarch64Abs64},
        {.n = "BFD_RELOC_32", .t = RAarch64Abs32},
        {.n = "BFD_RELOC_16", .t = RAarch64Abs16},
    };
    obj::ElfObj *o = a->object;
    as::Value ov;
    if (as::expression_value_parse(a, &p, e, &ov))
        return -1;
    as::value_fold(a, &ov);
    p = as::whitespace_skip(p, e);
    if (p >= e || *p != ',')
        return as::error_report(a, "expected comma");
    as::Text nm = as::text_first_word(p + 1, e);
    uint32_t type = static_cast<uint32_t>(-1), size = 0;
    for (auto entry : types)
        if (strlen(entry.n) == nm.length &&
            !memcmp(entry.n, nm.text, nm.length))
            type = entry.t;
    if (type == static_cast<uint32_t>(-1))
        return as::error_report(a, "unknown relocation name");
    if (type == RAarch64None || type == RAarch64TlsdescCall) {
        size = 0;
    } else if (type == RAarch64Abs64 || type == RAarch64Prel64 ||
               type == RAarch64TlsDtprel64) {
        size = 8;
    } else if (type == RAarch64Abs32 || type == RAarch64Prel32) {
        size = 4;
    } else {
        size = 2;
    }
    p = as::whitespace_skip(nm.text + nm.length, e);
    as::Value v = {.add = 0, .sub = 0, .c = 0};
    if (p < e && *p == ',') {
        p++;
        if (as::expression_value_parse(a, &p, e, &v))
            return -1;
    }
    uint32_t sec = obj::elf_frag(o, a->fragment_current)->sec;
    uint64_t off = 0;
    if (!ov.add && !ov.sub)
        off = static_cast<uint64_t>(ov.c);
    else {
        /* .reloc sym+c: an offset in sym's section (MC: the section of the offset) */
        obj::ElfSym *t = nullptr;
        if (ov.add && !ov.sub) {
            t = obj::elf_symp(o, ov.add);
        } else {
            t = nullptr;
        }
        if (!t || !(t->flags & obj::EsymDefined) || (t->flags & obj::EsymAbs))
            return as::error_report(a,
                                    ".reloc offset is not absolute or a label");
        if (!size) {
            as::reloc_fixup_add(o, t->frag,
                                t->value + static_cast<uint64_t>(ov.c), nullptr,
                                type, v);
            return 0;
        }
        sec = obj::elf_frag(o, t->frag)->sec;
        off = t->value + static_cast<uint64_t>(ov.c);
        for (uint32_t f = sec; f != t->frag; f = obj::elf_frag(o, f)->next)
            off += obj::elf_frag(o, f)->size;
    }
    /* the frag and bytes at section offset off */
    uint64_t at = 0;
    for (uint32_t f = sec; f; f = obj::elf_frag(o, f)->next) {
        obj::ElfFrag *fr = obj::elf_frag(o, f);
        if (off >= at && off + size <= at + fr->size + (size == 0)) {
            uint64_t k = off - at;
            if (!size) {
                as::reloc_fixup_add(o, f, k, nullptr, type, v);
                return 0;
            }
            for (obj::ElfChunk *ch = fr->head; ch; ch = ch->next) {
                if (k + size <= ch->used) {
                    /* llvm-mc keeps the bytes and adds the relocation; the field is not patched */
                    std::array<uint8_t, 8> keep;
                    memcpy(keep.data(), obj::elf_chunk_data(ch) + k, size);
                    as::reloc_fixup_add(o, f, off - at,
                                        obj::elf_chunk_data(ch) + k, type, v);
                    memcpy(obj::elf_chunk_data(ch) + k, keep.data(), size);
                    return 0;
                }
                if (k < ch->used)
                    break;
                k -= ch->used;
            }
            break;
        }
        at += fr->size;
    }
    return as::error_report(a,
                            ".reloc offset is not inside the section's data");
}

VPRIV int directive_data(as::Context *a, const char *p, const char *e, int size)
{
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    p = as::whitespace_skip(p, e);
    if (p >= e)
        return 0;
    for (;;) {
        as::Value v;
        if (as::expression_value_parse(a, &p, e, &v))
            return -1;
        p = as::whitespace_skip(p, e);
        if (a->object->machine == obj::EmX8664 && p < e && *p == '@') {
            /* sym@DTPOFF, @TPOFF, @GOTOFF, @GOTPCREL, @PLT (debug info of TLS, tables) */
            const char *m = ++p;
            while (p < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*p)))
                p++;
            as::Text w = {.text = m, .length = static_cast<uint32_t>(p - m)};
            if (as::text_equals(w, "DTPOFF")) {
                if (size == 8) {
                    as::data_relocation_type = RX8664Dtpoff64;
                } else {
                    as::data_relocation_type = RX8664Dtpoff32;
                }
            } else if (as::text_equals(w, "TPOFF")) {
                if (size == 8) {
                    as::data_relocation_type = RX8664Tpoff64;
                } else {
                    as::data_relocation_type = RX8664Tpoff32;
                }
            } else if (as::text_equals(w, "GOTOFF")) {
                as::data_relocation_type = RX8664Gotoff64;
            } else if (as::text_equals(w, "GOTPCREL")) {
                as::data_relocation_type = RX8664Gotpcrel;
            } else if (as::text_equals(w, "PLT")) {
                as::data_relocation_type = RX8664Plt32;
            } else {
                as::data_relocation_type = 0;
            }
            if (a->object->format == obj::ObjCoff) {
                /* (MC: only @IMGREL and @SECREL32 change a 4-byte field's relocation; the rest is ignored) */
                int k = 0;
                if (as::text_equals(w, "IMGREL")) {
                    k = 1;
                } else if (as::text_equals(w, "SECREL32")) {
                    k = 2;
                } else {
                    k = 0;
                }
                if (size == 8) {
                    as::data_relocation_type = RX866464;
                } else if (size == 2) {
                    as::data_relocation_type = RX866416;
                } else if (size == 1) {
                    as::data_relocation_type = RX86648;
                } else if (k == 1) {
                    as::data_relocation_type = RVccCoffImgrel32;
                } else if (k == 2) {
                    as::data_relocation_type = RVccCoffSecrel32;
                } else {
                    as::data_relocation_type = RX866432;
                }
                if (!k && !as::at_is_specifier(m, e))
                    as::data_relocation_type = 0;
            }
            if (!as::data_relocation_type)
                return as::error_report(a, "invalid variant '%.*s'",
                                        static_cast<int>(w.length), w.text);
            p = as::whitespace_skip(p, e);
            if (p < e && (*p == '+' || *p == '-')) {
                int64_t k = 0;
                if (as::expression_absolute_parse(a, &p, e, &k))
                    return -1;
                v.c += k;
            }
        }
        if (a->is_coff && a->object->machine == obj::EmAarch64 && p < e &&
            *p == '@') { /* sym@IMGREL */
            const char *m = ++p;
            while (p < e &&
                   as::char_is_identifier(static_cast<unsigned char>(*p)))
                p++;
            as::Text w = {.text = m, .length = static_cast<uint32_t>(p - m)};
            if (size != 4 || !as::text_equals(w, "IMGREL"))
                return as::error_report(a, "invalid variant '%.*s'",
                                        static_cast<int>(w.length), w.text);
            as::data_relocation_type = RVccCoffImgrel32;
            p = as::whitespace_skip(p, e);
            int64_t k = 0;
            if (p < e && (*p == '+' || *p == '-') &&
                as::expression_absolute_parse(a, &p, e, &k))
                return -1;
            v.c += k;
        }
        if (a->object->format == obj::ObjMachO && p < e && *p == '@') {
            /* sym@GOT-. (or a label here, as clang writes it): the distance to the symbol's GOT entry */
            constexpr std::string_view specifier = "@GOT-";
            if (size != 4 || static_cast<size_t>(e - p) <= specifier.size() ||
                memcmp(p, specifier.data(), specifier.size()) != 0)
                return as::error_report(a, "invalid variant of a symbol");
            p += specifier.size();
            as::Value place;
            if (as::expression_value_parse(a, &p, e, &place))
                return -1;
            const obj::ElfFrag *here =
                obj::elf_frag(a->object, a->fragment_current);
            const obj::ElfSym *label = obj::elf_symp(a->object, place.add);
            if (!place.add || place.sub || place.c ||
                label->frag != a->fragment_current ||
                label->value != here->size)
                return as::error_report(
                    a, "a GOT entry's distance is from its own place");
            as::data_relocation_type = RAarch64Gotpcrel32;
        }
        int r = as::value_emit(a, size, &v);
        as::data_relocation_type = 0;
        if (r)
            return -1;
        p = as::whitespace_skip(p, e);
        if (p >= e)
            return 0;
        if (*p != ',')
            return as::error_report(a, "unexpected token in directive");
        p++;
    }
}

VPRIV int string_parse(as::Context *a, const char **pp, const char *e,
                       char *out, size_t *n)
{
    const char *p = as::whitespace_skip(*pp, e);
    if (p >= e || *p != '"')
        return as::error_report(a, "expected string");
    p++;
    size_t k = 0;
    while (p < e && *p != '"') {
        char c = *p++;
        if (c == '\\' && p < e) {
            c = *p++;
            switch (c) {
            case 'n':
                c = '\n';
                break;
            case 't':
                c = '\t';
                break;
            case 'r':
                c = '\r';
                break;
            case 'b':
                c = '\b';
                break;
            case 'f':
                c = '\f';
                break;
            case '"':
                break;
            case '\\':
                break;
            case 'x': {
                int v = 0;
                while (p < e &&
                       as::char_is_hex_digit(static_cast<unsigned char>(*p))) {
                    v = v * 16 + common::hex_digit_value(*p);
                    p++;
                }
                c = static_cast<char>(v);
                break;
            }
            default:
                if (c >= '0' && c <= '7') {
                    int v = c - '0';
                    for (int i = 0; i < 2 && p < e && *p >= '0' && *p <= '7';
                         i++)
                        v = v * 8 + (*p++ - '0');
                    c = static_cast<char>(v);
                }
            }
        }
        out[k++] = c;
    }
    if (p >= e)
        return as::error_report(a, "unterminated string");
    *pp = p + 1;
    *n = k;
    return 0;
}

VPRIV int directive_ascii(as::Context *a, const char *p, const char *e, int z)
{
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    p = as::whitespace_skip(p, e);
    if (p >= e)
        return 0;
    for (;;) {
        char sbuf[4096],
            *buf = sbuf; /* the decoded string is no longer than its source */
        size_t n = 0;
        if (static_cast<size_t>(e - p) > sizeof sbuf &&
            !(buf = static_cast<char *>(malloc(static_cast<size_t>(e - p)))))
            return as::error_report(a, "out of memory");
        if (as::string_parse(a, &p, e, buf, &n)) {
            if (buf != sbuf)
                free(buf);
            return -1;
        }
        obj::elf_data(a->object, a->fragment_current);
        obj::elf_bytes(a->object, a->fragment_current, buf, n);
        if (buf != sbuf)
            free(buf);
        if (z)
            obj::elf_fill(a->object, a->fragment_current, 1, 0);
        p = as::whitespace_skip(p, e);
        if (p >= e)
            return 0;
        if (*p == ',')
            p++;
        else if (*p != '"')
            return as::error_report(a, "unexpected token in directive");
    }
}

/* .float/.single (size 4), .double (8): literals, as llvm-mc (inf, nan, signs) */
VPRIV int directive_float(as::Context *a, const char *p, const char *e,
                          int size)
{
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    p = as::whitespace_skip(p, e);
    if (p >= e)
        return 0;
    for (;;) {
        char buf[128];
        size_t k = 0;
        const char *q = p;
        while (q < e && *q != ',' && *q != ' ' && *q != '\t' &&
               k < sizeof buf - 1)
            buf[k++] = *q++;
        buf[k] = 0;
        char *end = nullptr;
        const char *s = buf;
        int neg = 0;
        if (*s == '-' || *s == '+')
            neg = *s++ == '-';
        double d = NAN;
        if (!strcasecmp(s, "inf") || !strcasecmp(s, "infinity"))
            d = std::numeric_limits<double>::infinity();
        else if (!strcasecmp(s, "nan"))
            d = std::numeric_limits<double>::quiet_NaN();
        else {
            d = strtod(s, &end);
            if (end == s || *end)
                return as::error_report(a, "invalid floating point literal");
        }
        uint64_t bits = 0;
        if (isnan(d)) /* llvm-mc: every mantissa bit set */
        {
            if (size == 4) {
                bits = 0x7fffffffu | static_cast<uint64_t>(neg) << 31;
            } else {
                bits = 0x7fffffffffffffffu | static_cast<uint64_t>(neg) << 63;
            }
        } else if (size == 4) { /* rounded once, from the text */
            float f = NAN;
            if (isinf(d) || isnan(d)) {
                f = static_cast<float>(d);
            } else {
                f = strtof(s, nullptr);
            }
            uint32_t b32 = 0;
            if (neg)
                f = -f;
            memcpy(&b32, &f, 4);
            bits = b32;
        } else {
            if (neg)
                d = -d;
            memcpy(&bits, &d, 8);
        }
        as::Value v = {.add = 0, .sub = 0, .c = static_cast<int64_t>(bits)};
        if (as::value_emit(a, size, &v))
            return -1;
        p = as::whitespace_skip(q, e);
        if (p >= e)
            return 0;
        if (*p != ',')
            return as::error_report(a, "unexpected token in directive");
        p = as::whitespace_skip(p + 1, e);
    }
}

/* .base64 "..." */
VPRIV int directive_base64(as::Context *a, const char *p, const char *e)
{
    char buf[4096];
    size_t n = 0;
    if (static_cast<size_t>(e - p) > sizeof buf)
        return as::error_report(a, "string too long");
    if (as::string_parse(a, &p, e, buf, &n))
        return -1;
    if (!n || n % 4)
        return as::error_report(a, "failed to base64 decode string data");
    std::array<uint8_t, 3072> out;
    size_t m = 0;
    for (size_t i = 0; i < n; i += 4) {
        uint32_t w = 0;
        int pad = 0;
        for (int j = 0; j < 4; j++) {
            char c = buf[i + static_cast<size_t>(j)];
            int v = 0;
            if (c >= 'A' && c <= 'Z') {
                v = c - 'A';
            } else if (c >= 'a' && c <= 'z') {
                v = c - 'a' + 26;
            } else if (c >= '0' && c <= '9') {
                v = c - '0' + 52;
            } else if (c == '+') {
                v = 62;
            } else if (c == '/') {
                v = 63;
            } else if (c == '=' && i + 4 == n && j >= 2) {
                v = (pad++, 0);
            } else {
                v = -1;
            }
            if (v < 0 || (pad && c != '='))
                return as::error_report(a,
                                        "failed to base64 decode string data");
            w = w << 6 | static_cast<uint32_t>(v);
        }
        out[m++] = static_cast<uint8_t>(w >> 16);
        if (pad < 2)
            out[m++] = static_cast<uint8_t>(w >> 8);
        if (pad < 1)
            out[m++] = static_cast<uint8_t>(w);
    }
    obj::elf_data(a->object, a->fragment_current);
    obj::elf_bytes(a->object, a->fragment_current, out.data(), m);
    return 0;
}

static int section_is_code(as::Context *a)
{
    return (obj::elf_sec(a->object,
                         obj::elf_frag(a->object, a->fragment_current)->sec)
                ->flags &
            (a->object->format == obj::ObjCoff
                 ? static_cast<uint32_t>(obj::CoffScnCode)
                 : static_cast<uint32_t>(obj::ShfExecinstr))) != 0;
}

/* .align/.p2align (p2 = 1) or .balign (p2 = 0); .balignw/.p2alignl..: a
 * fill of fsz bytes (little-endian pattern) */
VPRIV int directive_align(as::Context *a, const char *p, const char *e, int p2)
{
    return as::directive_align_width(a, p, e, p2, 1);
}
VPRIV int directive_align_width(as::Context *a, const char *p, const char *e,
                                int p2, int fsz)
{
    int64_t n = 0, fill = 0, max = 0;
    int hasfill = 0;
    if (as::expression_absolute_parse(a, &p, e, &n))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p = as::whitespace_skip(p + 1, e);
        if (p < e && *p != ',') {
            if (as::expression_absolute_parse(a, &p, e, &fill))
                return -1;
            hasfill = 1;
        }
        p = as::whitespace_skip(p, e);
        if (p < e && *p == ',') {
            p++;
            if (as::expression_absolute_parse(a, &p, e, &max))
                return -1;
        }
    }
    unsigned l2 = 0;
    if (p2) {
        if (n < 0 || n >= 32)
            return as::error_report(a, "invalid alignment value");
        l2 = static_cast<unsigned>(n);
    } else {
        if (n <= 0)
            n = 1;
        if (!std::has_single_bit(static_cast<uint64_t>(n)))
            return as::error_report(a, "alignment must be a power of 2");
        l2 = static_cast<unsigned>(std::countr_zero(static_cast<uint64_t>(n)));
    }
    if (fsz == 1) {
        if (obj::elf_frag(a->object, a->fragment_current)->split &&
            obj::elf_sec(a->object,
                         obj::elf_frag(a->object, a->fragment_current)->sec)
                    ->type != obj::ShtNobits) {
            /* its frag's start is not known yet (after .prefalign/.uleb128): a variable item */
            obj::ElfSec *sc = obj::elf_sec(
                a->object, obj::elf_frag(a->object, a->fragment_current)->sec);
            sc->align = std::max(l2, sc->align);
            int code = !hasfill && as::section_is_code(a);
            as::VariableItem *v =
                as::variable_item_add(a, as::AsVariableItemAlign);
            v->log2_alignment = static_cast<uint8_t>(l2);
            v->code = static_cast<uint8_t>(code);
            v->fill = static_cast<uint8_t>(fill);
            v->max = static_cast<uint64_t>(max);
            return 0;
        }
        obj::elf_align(a->object, a->fragment_current, l2,
                       !hasfill && as::section_is_code(a),
                       static_cast<uint8_t>(fill), static_cast<uint64_t>(max));
        return 0;
    }
    obj::ElfFrag *f = obj::elf_frag(a->object, a->fragment_current);
    uint64_t al = static_cast<uint64_t>(1) << l2,
             pad = (al - (f->size & (al - 1))) & (al - 1);
    obj::ElfSec *sc = obj::elf_sec(a->object, f->sec);
    if (!hasfill || sc->type == obj::ShtNobits) {
        obj::elf_align(a->object, a->fragment_current, l2,
                       !hasfill && as::section_is_code(a), 0,
                       static_cast<uint64_t>(max));
        return 0;
    }
    /* the pattern repeated over the whole pad (GNU as; llvm-mc lays out the
	 * whole pad but writes only whole values when the pad is not a multiple) */
    sc->align = std::max(l2, sc->align);
    if (f->sub)
        f->has_align |= 1u << l2;
    if (pad && (!max || pad <= static_cast<uint64_t>(max))) {
        uint8_t *q = obj::elf_grow(a->object, a->fragment_current, pad);
        for (uint64_t i = 0; i < pad; i++)
            q[i] = static_cast<uint8_t>(static_cast<uint64_t>(fill) >>
                                        8 * (i % static_cast<uint64_t>(fsz)));
    }
    return 0;
}

/* .comm name, size[, align] (SHN_COMMON, or .bss when the name is local) and .lcomm */
VPRIV int directive_comm(as::Context *a, const char *p, const char *e,
                         int local)
{
    as::Text nm{};
    int64_t size = 0, al = 0;
    if (as::name_parse(a, &p, e, &nm))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p >= e || *p != ',')
        return as::error_report(a, "expected a comma");
    p++;
    if (as::expression_absolute_parse(a, &p, e, &size))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p++;
        if (as::expression_absolute_parse(a, &p, e, &al))
            return -1;
    }
    if (size < 0)
        return as::error_report(a,
                                "invalid '.comm' or '.lcomm' directive size");
    int coff = a->object->format == obj::ObjCoff;
    if (coff &&
        !local) { /* COFF: .comm's alignment is a power of two's exponent */
        if (al < 0)
            return as::error_report(a, "invalid '.comm' or '.lcomm' directive "
                                       "alignment, can't be less than zero");
        if (al > 31)
            return as::error_report(a, "alignment too large");
        al = static_cast<int64_t>(1) << al;
    }
    if (al < 0 || std::popcount(static_cast<uint64_t>(al)) > 1)
        return as::error_report(a, "alignment must be a power of 2");
    uint32_t y = as::symbol_intern(a, nm.text, nm.length);
    obj::ElfSym *s = obj::elf_symp(a->object, y);
    if (s->flags & obj::EsymDefined)
        return as::error_report(a, "invalid symbol redefinition");
    obj::elf_reg(a->object, y);
    s->type = obj::SttObject;
    s->size = static_cast<uint64_t>(size);
    if (local || ((s->flags & obj::EsymBindset) && s->bind == obj::StbLocal)) {
        uint32_t f = as::section_standard_find(a, ".bss");
        if (al > 1)
            obj::elf_align(a->object, f,
                           static_cast<unsigned>(
                               std::countr_zero(static_cast<uint64_t>(al))),
                           0, 0, 0);
        obj::elf_define(a->object, y, f, obj::elf_frag(a->object, f)->size);
        obj::elf_data(a->object, f);
        obj::elf_fill(a->object, f, static_cast<uint64_t>(size), 0);
        return 0;
    }
    s->common = 1;
    uint64_t selected = 0;
    if (al) {
        selected = static_cast<uint64_t>(al);
    } else {
        selected = 1;
    }
    s->value = selected;
    if (coff && al > 1)
        obj::coff_align_common(
            a->object, y,
            static_cast<unsigned>(std::countr_zero(
                static_cast<uint64_t>(al)))); /* -aligncomm (MinGW) */
    return 0;
}

/* .uleb128/.sleb128 expr, ...: constants (label differences resolved by then) */
VPRIV int directive_leb128(as::Context *a, const char *p, const char *e,
                           int sgn)
{
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    for (;;) {
        int64_t v = 0;
        as::Value x;
        if (as::expression_value_parse(a, &p, e, &x))
            return -1;
        as::value_fold(a, &x);
        if (x.add ||
            x.sub) { /* a label difference not known yet: a variable item */
            if (x.add && !x.sub)
                return as::error_report(a, "expected absolute expression");
            int kind = 0;
            if (sgn) {
                kind = as::AsVariableItemSleb;
            } else {
                kind = as::AsVariableItemUleb;
            }
            as::VariableItem *vi = as::variable_item_add(a, kind);
            vi->value = x;
        } else {
            v = x.c;
            obj::elf_data(
                a->object,
                a->fragment_current); /* MC: a relaxable LEB gets no mapping symbol */
            std::array<uint8_t, 16> t;
            as::ByteSpan b = {.p = t.data(), .n = 0};
            if (sgn)
                as::leb128_signed_append(&b, v);
            else
                as::leb128_unsigned_append(&b, static_cast<uint64_t>(v));
            memcpy(obj::elf_grow(a->object, a->fragment_current, b.n), t.data(),
                   b.n);
        }
        p = as::whitespace_skip(p, e);
        if (p >= e)
            return 0;
        if (*p != ',')
            return as::error_report(a, "unexpected token in directive");
        p++;
    }
}

VPRIV int directive_space(as::Context *a, const char *p, const char *e)
{
    int64_t n = 0, fill = 0;
    {
        /* a count only the layout knows (the kernel's ALTERNATIVE: -((b-a)-(d-c) > 0) * ...) */
        const char *q = p;
        as::Value v;
        if (as::expression_value_parse(a, &q, e, &v))
            return -1;
        if (!as::value_is_absolute(a, &v)) {
            if (!as::value_is_deferrable(a, &v))
                return as::error_report(a, "expected absolute expression");
            q = as::whitespace_skip(q, e);
            if (q < e && *q == ',') {
                q++;
                if (as::expression_absolute_parse(a, &q, e, &fill))
                    return -1;
            }
            obj::elf_data(a->object, a->fragment_current);
            as::VariableItem *it =
                as::variable_item_add(a, as::AsVariableItemSkip);
            it->value = v;
            it->fill = static_cast<uint8_t>(fill);
            return 0;
        }
    }
    if (as::expression_absolute_parse(a, &p, e, &n))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p++;
        if (as::expression_absolute_parse(a, &p, e, &fill))
            return -1;
    }
    if (n < 0)
        return as::error_report(a, "invalid number of bytes");
    obj::elf_data(a->object, a->fragment_current);
    obj::elf_fill(a->object, a->fragment_current, static_cast<uint64_t>(n),
                  static_cast<uint8_t>(fill));
    return 0;
}

VPRIV int directive_fill(as::Context *a, const char *p, const char *e)
{
    int64_t n = 0, size = 1, val = 0;
    {
        /* .fill end - ., 1, 0xcc: a count the layout settles (the IDT entry stubs), as .skip */
        const char *q = p;
        as::Value v;
        if (as::expression_value_parse(a, &q, e, &v))
            return -1;
        if (!as::value_is_absolute(a, &v)) {
            int64_t fsz = 1, fv = 0;
            q = as::whitespace_skip(q, e);
            if (q < e && *q == ',') {
                q++;
                if (as::expression_absolute_parse(a, &q, e, &fsz))
                    return -1;
                q = as::whitespace_skip(q, e);
                if (q < e && *q == ',') {
                    q++;
                    if (as::expression_absolute_parse(a, &q, e, &fv))
                        return -1;
                }
            }
            if (fsz != 1 || !as::value_is_deferrable(a, &v))
                return as::error_report(a, "expected absolute expression");
            obj::elf_data(a->object, a->fragment_current);
            as::VariableItem *it =
                as::variable_item_add(a, as::AsVariableItemSkip);
            it->value = v;
            it->fill = static_cast<uint8_t>(fv);
            return 0;
        }
    }
    if (as::expression_absolute_parse(a, &p, e, &n))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p++;
        if (as::expression_absolute_parse(a, &p, e, &size))
            return -1;
        p = as::whitespace_skip(p, e);
        if (p < e && *p == ',') {
            p++;
            if (as::expression_absolute_parse(a, &p, e, &val))
                return -1;
        }
    }
    size = std::min<int64_t>(size, 8);
    /* MC: .fill makes no mapping symbol (.space does) */
    for (int64_t i = 0; i < n; i++) {
        uint8_t *q = obj::elf_grow(a->object, a->fragment_current,
                                   static_cast<size_t>(size));
        common::bytes_store(q, static_cast<uint64_t>(val),
                            static_cast<int>(size));
    }
    return 0;
}

VPRIV int directive_org(as::Context *a, const char *p, const char *e)
{
    as::Value v;
    int64_t fill = 0;
    if (as::expression_value_parse(a, &p, e, &v))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p++;
        if (as::expression_absolute_parse(a, &p, e, &fill))
            return -1;
    }
    obj::ElfFrag *f = obj::elf_frag(a->object, a->fragment_current);
    int64_t target = 0;
    if (v.add && !v.sub) {
        obj::ElfSym *y = obj::elf_symp(a->object, v.add);
        if (!(y->flags & obj::EsymDefined) || y->frag != a->fragment_current)
            return as::error_report(a, "unsupported .org target");
        target = static_cast<int64_t>(y->value) + v.c;
    } else if (!v.add && !v.sub) {
        if (f->sub)
            return as::error_report(
                a, "unsupported absolute .org in a subsection");
        target = v.c;
    } else
        return as::error_report(a,
                                "expected assembly-time absolute expression");
    if (target < static_cast<int64_t>(f->size))
        return as::error_report(a, "attempt to move .org backwards");
    obj::elf_fill(a->object, a->fragment_current,
                  static_cast<uint64_t>(target) - f->size,
                  static_cast<uint8_t>(fill));
    return 0;
}

VPRIV int directive_incbin(as::Context *a, const char *p, const char *e)
{
    std::array<char, 1024> path;
    size_t n = 0;
    if (static_cast<size_t>(e - p) >= sizeof path)
        return as::error_report(a, "path too long");
    if (as::string_parse(a, &p, e, path.data(), &n))
        return -1;
    path[n] = 0;
    int64_t skip = 0, count = -1;
    p = as::whitespace_skip(p, e);
    if (p < e && *p == ',') {
        p++;
        if (as::expression_absolute_parse(a, &p, e, &skip))
            return -1;
        p = as::whitespace_skip(p, e);
        if (p < e && *p == ',') {
            p++;
            if (as::expression_absolute_parse(a, &p, e, &count))
                return -1;
        }
    }
    int fd = 0;
    if (a->incbin_directory && path[0] != '/') {
        std::array<char, 2048> full;
        snprintf(full.data(), sizeof full, "%s/%s", a->incbin_directory,
                 path.data());
        fd = port::file_open_read(full.data());
    } else
        fd = port::file_open_read(path.data());
    if (fd < 0)
        return as::error_report(a, "Could not find incbin file '%s'",
                                path.data());
    port::FileStat st{};
    port::file_stat(fd, &st);
    auto sz = static_cast<size_t>(st.st_size);
    if (static_cast<uint64_t>(skip) > sz)
        skip = static_cast<int64_t>(sz);
    size_t len = sz - static_cast<size_t>(skip);
    if (count >= 0 && static_cast<size_t>(count) < len)
        len = static_cast<size_t>(count);
    obj::elf_data(a->object, a->fragment_current);
    if (len && !a->omits_included_bytes) {
        uint8_t *dst = obj::elf_grow(a->object, a->fragment_current, len);
        size_t got = 0;
        /* a section's bytes may be mapped only where touched: pread would
           fail with EFAULT on a new page (port/reserve.h) */
        port::vaddress_touch(dst, len);
        while (got < len) {
            ptrdiff_t k = port::file_pread_bytes(
                fd, dst + got, len - got, skip + static_cast<off_t>(got));
            if (k <= 0)
                break;
            got += static_cast<size_t>(k);
        }
        if (got < len) {
            port::file_close(fd);
            return as::error_report(a, "Could not read incbin file '%s'",
                                    path.data());
        }
    }
    port::file_close(fd);
    return 0;
}

VPRIV int directive_inst(as::Context *a, const char *p, const char *e)
{
    for (;;) {
        as::Value v;
        if (as::expression_value_parse(a, &p, e, &v))
            return -1;
        as::value_fold(a, &v);
        if (!as::value_is_absolute(a, &v))
            return as::error_report(a, "expected constant expression in .inst");
        if (a->dwarf_row_is_pending)
            as::dwarf_line_row_append(a);
        obj::elf_insn(a->object, a->fragment_current,
                      static_cast<uint32_t>(v.c));
        p = as::whitespace_skip(p, e);
        if (p >= e)
            return 0;
        if (*p != ',')
            return as::error_report(a, "unexpected token in .inst");
        p++;
    }
}

} // namespace as
