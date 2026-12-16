/* as.c: the statement loop of the assembler (GNU as syntax, LLVM MC's semantics): a stack of frames
 * (the input, macro and .rept expansions), the statement scanner, directive dispatch, the
 * instruction hand-off, and the lifecycle (as_new, as_begin, as_snippet_assemble, as_end).
 * Everything else is in the files beside it, one job each; as_SRC in the Makefile lists them. */
#include "common/indexed-table.h"
#include "port/strings.h"
#include <array>
#include <bit>
#include "port/memory.h"
#include "common/attributes.h"
#include "common/literal.h"
#include "as-internal.h"
#include <ctype.h>
#include <stdbool.h>
#include "common/span.h"

namespace as
{

VPRIV as::Text text_duplicate(as::Context *a, const char *s, size_t n)
{
    char *p = static_cast<char *>(as::region_alloc(&a->definitions, n + 1));
    memcpy(p, s, n);
    p[n] = 0;
    return VCC_LITERAL(as::Text, p, (uint32_t)n);
}

VPRIV uint32_t line_current(as::Context *a)
{
    for (int i = a->frame_count - 1; i >= 0; i--)
        if (a->frames[i].kind == as::AsFrameFile)
            return a->frames[i].statement_line;
    return a->end_line;
}

VPRIV int error_report(as::Context *a, const char *fmt, ...)
{
    if (a->failed)
        return -1;
    a->failed = 1;
    char *m = a->messages + a->message_length;
    size_t sz = sizeof a->messages - a->message_length;
    /* inside a macro or .rept: its body's line, as llvm-mc's <instantiation> buffer */
    bool inst =
        a->frame_count && a->frames[a->frame_count - 1].kind != as::AsFrameFile;
    int k = snprintf(m, sz, "%s%s:%u: error: ", a->message_length ? "\n" : "",
                     inst ? "<instantiation>" : a->file_name,
                     inst ? a->frames[a->frame_count - 1].statement_line
                          : as::line_current(a));
    va_list ap;
    va_start(ap, fmt);
    if (static_cast<size_t>(k) < sz)
        vsnprintf(m + k, sz - static_cast<size_t>(k), fmt, ap);
    va_end(ap);
    return -1;
}

/* ---------------------------------------------------------------- frames and statements */

VPRIV int frame_push(as::Context *a, const char *p, size_t n, int kind,
                     size_t mark)
{
    if (a->frame_count >= AS_FRAMES_MAX)
        return as::error_report(a, "macros nested too deeply");
    as::Frame *f = &a->frames[a->frame_count++];
    f->cursor = p;
    f->end = p + n;
    f->kind = static_cast<uint8_t>(kind);
    f->at_line_start = 1;
    f->condition_count = static_cast<uint32_t>(a->condition_count);
    f->region_mark = mark;
    f->line = f->statement_line = 1;
    if (a->frame_count > 1) {
        f->caller_line = a->frames[a->frame_count - 2].statement_line;
    } else {
        f->caller_line = 0;
    }
    return 0;
}

VPRIV void frame_pop(as::Context *a)
{
    as::Frame *f = &a->frames[--a->frame_count];
    if (f->kind != as::AsFrameFile)
        vregion_truncate(&a->expansion_text, f->region_mark);
    else
        a->end_line = f->line;
}

/* bytes as_statement_next must look at: newline, ';', comments, strings */
// NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
static constexpr auto statement_stop_table =
    common::indexed_table<uint8_t, 256>(
        {{'\n', 1}, {';', 1}, {'/', 1}, {'"', 1}});

/* first byte of [p, e) in sstop (or e) */
static inline const char *statement_stop_find(const char *p, const char *e)
{
#ifdef __aarch64__
    const uint8x16_t nl = vdupq_n_u8('\n'), sc = vdupq_n_u8(';'),
                     sl = vdupq_n_u8('/'), qt = vdupq_n_u8('"');
    while (e - p >= 16) {
        uint8x16_t v = vld1q_u8((const uint8_t *)p);
        uint8x16_t m = vorrq_u8(vorrq_u8(vceqq_u8(v, nl), vceqq_u8(v, sc)),
                                vorrq_u8(vceqq_u8(v, sl), vceqq_u8(v, qt)));
        uint64_t bits = vget_lane_u64(
            vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(m), 4)), 0);
        if (bits)
            return p + (std::countr_zero(static_cast<uint64_t>(bits)) >> 2);
        p += 16;
    }
#endif
    while (p < e && !as::statement_stop_table[static_cast<uint8_t>(*p)])
        p++;
    return p;
}

/* x86-64 text: '#' starts a comment too */
static inline const char *statement_stop_find_x64(const char *p, const char *e)
{
    while (p < e && !as::statement_stop_table[static_cast<uint8_t>(*p)] &&
           *p != '#')
        p++;
    return p;
}

/* The general case: copy the statement into a->statement_buffer without comments. */
static VNOINLINE size_t statement_next_copy(as::Context *a, as::Frame *f)
{
    const char *p = f->cursor, *e = f->end;
    char *o = reinterpret_cast<char *>(a->statement_buffer.base);
    size_t n = 0, cap = a->statement_buffer.cap - 1;
    for (;;) {
        if (p >= e)
            break;
        char c = *p;
        if (c == '\n') {
            p++;
            f->line++;
            f->at_line_start = 1;
            break;
        }
        if (f->at_line_start) {
            if (c == ' ' || c == '\t' || c == '\r') {
                p++;
                if (n < cap)
                    o[n++] = c;
                continue;
            }
            f->at_line_start = 0;
            if (c == '#') { /* cpp line marker (# N "file") / line comment */
                const char *q = p + 1;
                while (q < e && (*q == ' ' || *q == '\t'))
                    q++;
                if (f->kind == as::AsFrameFile && q < e &&
                    as::char_is_digit(static_cast<unsigned char>(*q))) {
                    uint32_t ln = 0;
                    while (q < e &&
                           as::char_is_digit(static_cast<unsigned char>(*q)))
                        ln = ln * 10 + static_cast<uint32_t>(*q++ - '0');
                    while (q < e && (*q == ' ' || *q == '\t'))
                        q++;
                    /* as MC: a marker names its file; "# 256-bit forms" is a
                       comment */
                    if (q == e || *q != '"')
                        ln = 0;
                    else {
                        const char *r = ++q;
                        while (q < e && *q != '"' && *q != '\n')
                            q++;
                        a->file_name = a->cpp_file =
                            as::text_duplicate(a, r, static_cast<size_t>(q - r))
                                .text;
                    }
                    if (ln)
                        a->cpp_line_delta +=
                            static_cast<int64_t>(f->line) - (ln - 1),
                            f->line =
                                ln - 1; /* the marker's newline makes it ln */
                }
                while (p < e && *p != '\n')
                    p++;
                continue;
            }
        }
        if (c == '#' &&
            a->object->machine ==
                obj::EmX8664) { /* x86: a comment to the end of the line */
            while (p < e && *p != '\n')
                p++;
            continue;
        }
        if (!as::statement_stop_table[static_cast<uint8_t>(
                c)]) { /* plain run: copy it whole */
            const char *q;
            if (a->object->machine == obj::EmX8664) {
                q = as::statement_stop_find_x64(p + 1, e);
            } else {
                q = as::statement_stop_find(p + 1, e);
            }
            auto k = static_cast<size_t>(q - p);
            if (k > cap - n)
                k = cap - n;
            memcpy(o + n, p, k);
            n += k;
            p = q;
            continue;
        }
        if (c == ';') {
            p++;
            break;
        }
        if (c == '/' && p + 1 < e && p[1] == '/') {
            while (p < e && *p != '\n')
                p++;
            continue;
        }
        if (c == '/' && p + 1 < e && p[1] == '*') {
            p += 2;
            while (p + 1 < e && !(p[0] == '*' && p[1] == '/')) {
                if (*p == '\n')
                    f->line++;
                p++;
            }
            p += 2;
            if (n < cap)
                o[n++] = ' ';
            continue;
        }
        if (c == '"') {
            if (n < cap)
                o[n++] = c;
            p++;
            while (p < e && *p != '"' && *p != '\n') {
                if (*p == '\\' && p + 1 < e) {
                    if (n < cap)
                        o[n++] = *p;
                    p++;
                }
                if (n < cap)
                    o[n++] = *p;
                p++;
            }
            if (p < e && *p == '"') {
                if (n < cap)
                    o[n++] = '"';
                p++;
            }
            continue;
        }
        if (n < cap)
            o[n++] = c;
        p++;
    }
    f->cursor = p;
    o[n] = 0;
    return n;
}

/* The next statement of f, without comments: *s points at it, either in
 * the frame text (no comment or string in it, the common case) or in
 * a->statement_buffer.  Returns its length; sets *raw to where it started in the frame
 * text.  The text is not NUL-terminated. */
static inline VALWAYS_INLINE size_t statement_next_here(as::Context *a,
                                                        as::Frame *f,
                                                        const char **raw,
                                                        const char **s)
{
    const char *p = f->cursor, *e = f->end;
    *raw = p;
    f->statement_line = f->line;
    const char *q = p;
    int bol = f->at_line_start;
    if (a->object->machine == obj::EmX8664)
        goto slow; /* ('#' comments: the copying scanner) */
    if (bol) {
        while (q < e && (*q == ' ' || *q == '\t' || *q == '\r'))
            q++;
        if (q < e && *q != '\n')
            bol = 0;
        if (q < e && *q == '#')
            goto slow;
    }
    q = as::statement_stop_find(q, e);
    if (q < e) {
        if (*q == '\n') {
            f->line++;
            bol = 1;
        } else if (*q != ';')
            goto slow;
        f->cursor = q + 1;
    } else
        f->cursor = q;
    f->at_line_start = static_cast<uint8_t>(bol);
    *s = p;
    return static_cast<size_t>(q - p);
slow:
    *s = reinterpret_cast<const char *>(a->statement_buffer.base);
    return as::statement_next_copy(a, f);
}

/* for the other files of the module */
VPRIV size_t statement_next(as::Context *a, as::Frame *f, const char **raw,
                            const char **s)
{
    return statement_next_here(a, f, raw, s);
}

/* ---------------------------------------------------------------- statements */

static int label_define(as::Context *a, const char *s, size_t n)
{
    if (as::char_is_digit(static_cast<unsigned char>(s[0]))) {
        uint32_t num = 0;
        for (auto entry : common::vspan(s, n))
            num = num * 10 + static_cast<uint32_t>(entry - '0');
        as::NumericLabel *nl = as::numeric_label_find(a, num);
        uint32_t y;
        if (nl->forward) {
            y = nl->forward;
        } else {
            y = as::symbol_temporary(a);
        }
        nl->forward = 0;
        nl->current = y;
        obj::elf_define(a->object, y, a->fragment_current,
                        obj::elf_frag(a->object, a->fragment_current)->size);
        if (a->gen_dwarf) [[unlikely]]
            as::gen_dwarf_label(a, s, n); /* (no DW_TAG_label: a temporary) */
        return 0;
    }
    uint32_t y = as::symbol_intern(a, s, n);
    obj::ElfSym *ys = obj::elf_symp(a->object, y);
    if (ys->flags & obj::EsymDefined)
        return as::error_report(a, "invalid symbol redefinition");
    obj::elf_define(a->object, y, a->fragment_current,
                    obj::elf_frag(a->object, a->fragment_current)->size);
    if (a->gen_dwarf) [[unlikely]]
        as::gen_dwarf_label(a, s, n);
    return 0;
}

/* name = expr / .set name, expr */
static int symbol_assign(as::Context *a, as::Text n, const char *p,
                         const char *e)
{
    if (n.length == 1 && n.text[0] == '.') /* . = expr: .org expr */
        return as::directive_org(a, p, e);
    uint32_t y = as::symbol_intern(a, n.text, n.length);
    as::Value v;
    if (a->object->machine == obj::EmX8664) {
        /* name = %reg: the register by another name (crypto code), not a symbol */
        const char *q = as::whitespace_skip(p, e), *r;
        const char *t = e;
        while (t > q && (t[-1] == ' ' || t[-1] == '\t'))
            t--;
        const char *ar = nullptr;
        if (q < t &&
            as::char_is_identifier_start(static_cast<unsigned char>(*q)) &&
            a->register_alias_count) { /* X_ = X0: an alias of an alias */
            for (r = q; r < t &&
                        as::char_is_identifier(static_cast<unsigned char>(*r));
                 r++)
                ;
            if (r == t)
                ar = as::register_alias_find(
                    a, obj::elf_sym_lookup(a->object, q,
                                           static_cast<uint32_t>(t - q)));
        }
        if (ar || (q < t && *q == '%')) {
            if (!ar)
                for (r = q + 1;
                     r < t &&
                     (as::char_is_identifier(static_cast<unsigned char>(*r)) ||
                      as::char_is_digit(static_cast<unsigned char>(*r)));
                     r++)
                    ;
            else
                q = ar - 1, r = ar + strlen(ar);
            if (r == (ar ? r : t) && r - q - 1 < 8) {
                if (a->register_alias_count == a->register_alias_capacity) {
                    uint32_t nc;
                    if (a->register_alias_capacity) {
                        nc = a->register_alias_capacity * 2;
                    } else {
                        nc = 32;
                    }
                    void *nb = as::region_alloc(
                        &a->definitions, sizeof *a->register_aliases * nc);
                    if (a->register_alias_count)
                        memcpy(nb, a->register_aliases,
                               sizeof *a->register_aliases *
                                   a->register_alias_count);
                    a->register_aliases =
                        static_cast<decltype(a->register_aliases)>(nb),
                    a->register_alias_capacity = nc;
                }
                a->register_aliases[a->register_alias_count].sym = y;
                memset(a->register_aliases[a->register_alias_count].reg, 0, 8);
                memcpy(a->register_aliases[a->register_alias_count].reg, q + 1,
                       static_cast<size_t>(r - q - 1));
                a->register_alias_count++;
                return 0;
            }
        }
        for (
            auto &register_aliase : common::vspan(
                a->register_aliases,
                a->register_alias_count)) /* (redefined as a value: no longer an alias) */
            if (register_aliase.sym == y)
                register_aliase.reg[0] = 0;
    }
    if (as::expression_value_parse(a, &p, e, &v))
        return -1;
    obj::elf_reg(a->object, y);
    obj::elf_reg(a->object, v.add);
    obj::elf_reg(a->object, v.sub);
    as::value_fold(a, &v);
    obj::ElfSym *s = obj::elf_symp(a->object, y);
    if ((s->flags & obj::EsymDefined) && !(s->flags & obj::EsymAbs) &&
        !(s->flags & obj::EsymNosymtab))
        return as::error_report(a, "redefinition of '%.*s'",
                                static_cast<int>(n.length), n.text);
    as::Variable *vr;
    if (a->variable_count) {
        vr = as::variable_slot_find(a, y, 0);
    } else {
        vr = nullptr;
    }
    if (vr)
        vr->value.add = static_cast<uint32_t>(-1); /* dead */
    if (!v.add && !v.sub) {
        s->flags &= ~obj::EsymDefined;
        obj::elf_define_abs(a->object, y, static_cast<uint64_t>(v.c));
        return 0;
    }
    if (v.add && !v.sub) {
        obj::ElfSym *t = obj::elf_symp(a->object, v.add);
        if ((t->flags & obj::EsymDefined) && !(t->flags & obj::EsymSection)) {
            s->flags &= ~(obj::EsymDefined | obj::EsymAbs);
            obj::elf_define(a->object, y, t->frag,
                            t->value + static_cast<uint64_t>(v.c));
            if (t->alias) {
                s->alias = t->alias;
            } else {
                s->alias = v.add;
            }
            return 0;
        }
    }
    /* a variable: references see the expression, aliases resolve at the end */
    s->flags &= ~(obj::EsymDefined | obj::EsymAbs);
    vr = as::variable_slot_find(a, y, 1);
    vr->value = v;
    return 0;
}

/* Keep the directive handlers out of the per-instruction statement loop. */
static VNOINLINE int directive_dispatch(as::Context *a, as::Text w,
                                        const char *p, const char *e)
{
    const char *d = w.text + 1;
    size_t n = w.length - 1;
#define AS_DIRECTIVE_IS(x) (n == sizeof(x) - 1 && !memcmp(d, x, sizeof(x) - 1))
    if (a->is_coff) [[unlikely]] {
        int rc;
        if (as::directive_coff(a, w, p, e, &rc))
            return rc;
    }
    if (a->object->machine == obj::EmX8664) {
        if (AS_DIRECTIVE_IS("code64"))
            return 0;
        if (AS_DIRECTIVE_IS("att_syntax")) {
            a->x64_intel_syntax = false;
            return 0;
        }
        if (AS_DIRECTIVE_IS("intel_syntax")) {
            const char *q = as::whitespace_skip(p, e);

            if (e - q < 8 || memcmp(q, "noprefix", 8))
                return as::error_report(
                    a, "only .intel_syntax noprefix is supported");
            a->x64_intel_syntax = true;
            return 0;
        }
    }
    switch (d[0]) {
    case 'a':
        if (AS_DIRECTIVE_IS("altmacro")) {
            a->altmacro_mode = 1;
            return 0;
        }
        if (AS_DIRECTIVE_IS("addrsig")) {
            a->object->has_addrsig = 1;
            return 0;
        }
        if (AS_DIRECTIVE_IS("addrsig_sym")) {
            as::Text nm;
            if (as::name_parse(a, &p, e, &nm))
                return -1;
            if (a->addrsig_symbol_count == a->addrsig_symbol_capacity) {
                uint32_t nc;
                if (a->addrsig_symbol_capacity) {
                    nc = a->addrsig_symbol_capacity * 2;
                } else {
                    nc = 64;
                }
                auto *t = static_cast<uint32_t *>(
                    as::region_alloc(&a->definitions, sizeof(uint32_t) * nc));
                if (a->addrsig_symbol_count)
                    memcpy(t, a->addrsig_symbols,
                           sizeof *t * a->addrsig_symbol_count);
                a->addrsig_symbols = t;
                a->addrsig_symbol_capacity = nc;
            }
            a->addrsig_symbols[a->addrsig_symbol_count++] =
                as::symbol_intern(a, nm.text, nm.length);
            return 0;
        }
        if (AS_DIRECTIVE_IS("p2align") ||
            (AS_DIRECTIVE_IS("align") && a->object->machine != obj::EmX8664))
            return as::directive_align(a, p, e, 1);
        if (AS_DIRECTIVE_IS("align"))
            return as::directive_align(a, p, e,
                                       0); /* (x86: a byte count, as .balign) */
        if (AS_DIRECTIVE_IS("ascii"))
            return as::directive_ascii(a, p, e, 0);
        if (AS_DIRECTIVE_IS("asciz"))
            return as::directive_ascii(a, p, e, 1);
        if (AS_DIRECTIVE_IS("arch") || AS_DIRECTIVE_IS("arch_extension"))
            return 0;
        break;
    case 'b':
        if (AS_DIRECTIVE_IS("byte"))
            return as::directive_data(a, p, e, 1);
        if (AS_DIRECTIVE_IS("balign"))
            return as::directive_align(a, p, e, 0);
        if (AS_DIRECTIVE_IS("balignw"))
            return as::directive_align_width(a, p, e, 0, 2);
        if (AS_DIRECTIVE_IS("balignl"))
            return as::directive_align_width(a, p, e, 0, 4);
        if (AS_DIRECTIVE_IS("base64"))
            return as::directive_base64(a, p, e);
        if (AS_DIRECTIVE_IS("bss")) {
            as::fragment_switch(a, as::section_standard_find(a, ".bss"));
            return 0;
        }
        break;
    case 'c':
        if (n > 4 && !memcmp(d, "cfi_", 4))
            return as::directive_cfi(a, VCC_LITERAL(as::Text, d, (uint32_t)n),
                                     p, e);
        if (AS_DIRECTIVE_IS("comm"))
            return as::directive_comm(a, p, e, 0);
        if (AS_DIRECTIVE_IS("cpu"))
            return 0;
        break;
    case 'd':
        if (AS_DIRECTIVE_IS("data")) {
            as::fragment_switch(a, as::section_standard_find(a, ".data"));
            return 0;
        }
        if (AS_DIRECTIVE_IS("double") || AS_DIRECTIVE_IS("dc.d"))
            return as::directive_float(a, p, e, 8);
        if (AS_DIRECTIVE_IS("dc.s"))
            return as::directive_float(a, p, e, 4);
        if (AS_DIRECTIVE_IS("dc.b"))
            return as::directive_data(a, p, e, 1);
        if (AS_DIRECTIVE_IS("dc") || AS_DIRECTIVE_IS("dc.w"))
            return as::directive_data(a, p, e, 2);
        if (AS_DIRECTIVE_IS("dc.l"))
            return as::directive_data(a, p, e, 4);
        if (AS_DIRECTIVE_IS("dc.a"))
            return as::directive_data(a, p, e, 8);
        break;
    case 'e':
        if (AS_DIRECTIVE_IS("equ"))
            goto set;
        if (AS_DIRECTIVE_IS("end")) {
            a->end_seen = 1;
            return 0;
        }
        if (AS_DIRECTIVE_IS("error")) {
            as::Text t = as::text_trim(p, e);
            return as::error_report(a, "%.*s", static_cast<int>(t.length),
                                    t.text);
        }
        if (AS_DIRECTIVE_IS("exitm"))
            return as::directive_exitm(a);
        if (AS_DIRECTIVE_IS("extern"))
            return 0;
        if (AS_DIRECTIVE_IS("endm") || AS_DIRECTIVE_IS("endmacro"))
            return as::error_report(
                a, "unexpected '%.*s' in file, no current macro definition",
                static_cast<int>(w.length), w.text);
        if (AS_DIRECTIVE_IS("endr"))
            return as::error_report(
                a, "unexpected '.endr' directive, no current .rept");
        if (AS_DIRECTIVE_IS("equiv")) {
            as::Text nm;
            if (as::name_parse(a, &p, e, &nm))
                return -1;
            uint32_t y = obj::elf_sym_lookup(a->object, nm.text, nm.length);
            if (y && (obj::elf_symp(a->object, y)->flags & obj::EsymDefined))
                return as::error_report(a, "redefinition of '%.*s'",
                                        static_cast<int>(nm.length), nm.text);
            p = as::whitespace_skip(p, e);
            if (p < e && *p == ',')
                p++;
            return as::symbol_assign(a, nm, p, e);
        }
        break;
    case 'f':
        if (AS_DIRECTIVE_IS("fill"))
            return as::directive_fill(a, p, e);
        if (AS_DIRECTIVE_IS("float"))
            return as::directive_float(a, p, e, 4);
        if (AS_DIRECTIVE_IS(
                "file")) { /* .file "name": an STT_FILE symbol; .file N ...: DWARF */
            p = as::whitespace_skip(p, e);
            if (p < e && as::char_is_digit(static_cast<unsigned char>(*p)))
                return as::directive_file(a, p, e);
            if (p < e && *p == '"') {
                const char *q = ++p;
                while (q < e && *q != '"')
                    q++;
                uint32_t y = obj::elf_sym_anon(
                    a->object,
                    as::text_duplicate(a, p, static_cast<size_t>(q - p)).text,
                    static_cast<uint32_t>(q - p));
                obj::ElfSym *f = obj::elf_symp(a->object, y);
                f->type = obj::SttFile;
                obj::elf_define_abs(a->object, y, 0);
                obj::elf_reg(a->object, y);
            }
            return 0;
        }
        break;
    case 'g':
        if (AS_DIRECTIVE_IS("globl") || AS_DIRECTIVE_IS("global"))
            return as::directive_symbol_attribute(a, p, e, 'g');

        break;
    case 'h':
        if (AS_DIRECTIVE_IS("hword") || AS_DIRECTIVE_IS("half"))
            return as::directive_data(a, p, e, 2);
        if (AS_DIRECTIVE_IS("hidden"))
            return as::directive_symbol_attribute(a, p, e, 'h');
        break;
    case 'i':
        if (AS_DIRECTIVE_IS("inst"))
            return as::directive_inst(a, p, e);
        if (AS_DIRECTIVE_IS("int"))
            return as::directive_data(a, p, e, 4);
        if (AS_DIRECTIVE_IS("incbin"))
            return as::directive_incbin(a, p, e);
        if (AS_DIRECTIVE_IS("irp"))
            return as::directive_irp(a, p, e, 0);
        if (AS_DIRECTIVE_IS("irpc"))
            return as::directive_irp(a, p, e, 1);
        if (AS_DIRECTIVE_IS("internal"))
            return as::directive_symbol_attribute(a, p, e, 'i');
        if (AS_DIRECTIVE_IS("ident")) {
            std::array<char, 4096> buf;
            size_t k;
            if (static_cast<size_t>(e - p) > sizeof buf)
                return as::error_report(a, "string too long");
            if (as::string_parse(a, &p, e, buf.data(), &k))
                return -1;
            /* MC's emitIdent: into .comment at once, a NUL before the first */
            uint32_t s =
                obj::elf_section(a->object, ".comment", 8, obj::ShtProgbits,
                                 obj::ShfMerge | obj::ShfStrings, 1, 0);
            obj::elf_data(a->object, s);
            if (!a->ident_count++)
                obj::elf_fill(a->object, s, 1, 0);
            obj::elf_bytes(a->object, s, buf.data(), k);
            obj::elf_fill(a->object, s, 1, 0);
            return 0;
        }
        break;
    case 'l':
        if (AS_DIRECTIVE_IS("loc"))
            return as::directive_loc(a, p, e);
        if (AS_DIRECTIVE_IS("loc_mark_labels"))
            return 0;
        if (AS_DIRECTIVE_IS("lcomm"))
            return as::directive_comm(a, p, e, 1);
        if (AS_DIRECTIVE_IS("long"))
            return as::directive_data(a, p, e, 4);
        if (AS_DIRECTIVE_IS("local"))
            return as::directive_symbol_attribute(a, p, e, 'l');
        if (AS_DIRECTIVE_IS("ltorg") || AS_DIRECTIVE_IS("pool"))
            return as::a64_as_pools_ltorg(a);
        break;
    case 'm':
        if (AS_DIRECTIVE_IS("macro"))
            return as::directive_macro(a, p, e);
        break;
    case 'n':
        if (AS_DIRECTIVE_IS("noaltmacro")) {
            a->altmacro_mode = 0;
            return 0;
        }
        break;
    case 'o':
        if (AS_DIRECTIVE_IS("org"))
            return as::directive_org(a, p, e);
        if (AS_DIRECTIVE_IS("octa"))
            return as::directive_octa(a, p, e);
        break;
    case 'p':
        if (AS_DIRECTIVE_IS("pushsection"))
            return as::directive_section(a, p, e, 1);
        if (AS_DIRECTIVE_IS("popsection")) {
            if (!a->section_stack_count)
                return as::error_report(
                    a, ".popsection without corresponding .pushsection");
            a->section_stack_count--;
            if (a->fragment_current !=
                a->section_stack[a->section_stack_count].cur)
                a->dwarf_row_is_pending = 0;
            a->fragment_current = as::fragment_latest(
                a, a->section_stack[a->section_stack_count].cur);
            a->fragment_previous = as::fragment_latest(
                a, a->section_stack[a->section_stack_count].prev);
            return 0;
        }
        if (AS_DIRECTIVE_IS("prefalign"))
            return as::directive_prefalign(a, p, e);
        if (AS_DIRECTIVE_IS("previous")) {
            a->fragment_previous = as::fragment_latest(a, a->fragment_previous);
            uint32_t t = a->fragment_current;
            if (a->fragment_previous != t)
                a->dwarf_row_is_pending = 0;
            a->fragment_current = a->fragment_previous;
            a->fragment_previous = t;
            return 0;
        }
        if (AS_DIRECTIVE_IS("p2align"))
            return as::directive_align(a, p, e, 1);
        if (AS_DIRECTIVE_IS("p2alignw"))
            return as::directive_align_width(a, p, e, 1, 2);
        if (AS_DIRECTIVE_IS("p2alignl"))
            return as::directive_align_width(a, p, e, 1, 4);
        if (AS_DIRECTIVE_IS("protected"))
            return as::directive_symbol_attribute(a, p, e, 'p');
        if (AS_DIRECTIVE_IS("purgem"))
            return as::directive_purgem(a, p, e);
        if (AS_DIRECTIVE_IS("print")) {
            std::array<char, 4096> buf;
            size_t k;
            if (static_cast<size_t>(e - p) > sizeof buf)
                return as::error_report(a, "string too long");
            if (as::string_parse(a, &p, e, buf.data(), &k))
                return -1;
            printf("%.*s\n", static_cast<int>(k),
                   buf.data()); /* llvm-mc: to stdout */
            return 0;
        }
        break;
    case 'q':
        if (AS_DIRECTIVE_IS("quad"))
            return as::directive_data(a, p, e, 8);
        break;
    case 'r':
        if (AS_DIRECTIVE_IS("rept") || AS_DIRECTIVE_IS("rep"))
            return as::directive_rept(a, p, e);
        if (AS_DIRECTIVE_IS("reloc"))
            return as::directive_reloc(a, p, e);
        if (AS_DIRECTIVE_IS("rodata")) {
            as::fragment_switch(a, as::section_standard_find(a, ".rodata"));
            return 0;
        }
        break;
    case 's':
        if (AS_DIRECTIVE_IS("section"))
            return as::directive_section(a, p, e, 0);
        if (AS_DIRECTIVE_IS("set"))
            goto set;
        if (AS_DIRECTIVE_IS("size"))
            return as::directive_size(a, p, e);
        if (AS_DIRECTIVE_IS("symver"))
            return as::directive_symver(a, p, e);
        if (AS_DIRECTIVE_IS("sleb128"))
            return as::directive_leb128(a, p, e, 1);
        if (AS_DIRECTIVE_IS("short"))
            return as::directive_data(a, p, e, 2);
        if (AS_DIRECTIVE_IS("single"))
            return as::directive_float(a, p, e, 4);
        if (AS_DIRECTIVE_IS("space") || AS_DIRECTIVE_IS("skip"))
            return as::directive_space(a, p, e);
        if (AS_DIRECTIVE_IS("string"))
            return as::directive_ascii(a, p, e, 1);
        if (AS_DIRECTIVE_IS("subsection")) {
            int64_t sub = 0;
            if (as::whitespace_skip(p, e) < e &&
                as::expression_absolute_parse(a, &p, e, &sub))
                return -1;
            as::fragment_switch(
                a, obj::elf_subsection(
                       a->object,
                       obj::elf_frag(a->object, a->fragment_current)->sec,
                       static_cast<int32_t>(sub)));
            return 0;
        }
        break;
    case 't':
        if (AS_DIRECTIVE_IS(
                "tlsdesccall")) { /* R_AARCH64_TLSDESC_CALL on the next instruction */
            as::Value v;
            if (as::expression_value_parse(a, &p, e, &v))
                return -1;
            obj::elf_fixup(a->object, a->fragment_current,
                           obj::elf_frag(a->object, a->fragment_current)->size,
                           nullptr, RAarch64TlsdescCall, v);
            if (v.add)
                obj::elf_symp(a->object, v.add)->type = obj::SttTls;
            return 0;
        }
        if (AS_DIRECTIVE_IS("text")) {
            as::fragment_switch(a, as::section_standard_find(a, ".text"));
            return 0;
        }
        if (AS_DIRECTIVE_IS("type"))
            return as::directive_type(a, p, e);
        break;
    case 'u':
        if (AS_DIRECTIVE_IS("uleb128"))
            return as::directive_leb128(a, p, e, 0);
        if (AS_DIRECTIVE_IS("unreq")) {
            as::Text nm = as::text_first_word(p, e);
            for (uint32_t i = a->alias_count; i-- > 0;)
                if (a->aliases[i].name.length == nm.length &&
                    !strncasecmp(a->aliases[i].name.text, nm.text, nm.length)) {
                    a->aliases[i] = a->aliases[--a->alias_count];
                    as::alias_rehash(a);
                    return 0;
                }
            return 0;
        }
        break;
    case 'v':
        if (AS_DIRECTIVE_IS("value") && a->object->machine == obj::EmX8664)
            return as::directive_data(a, p, e, 2);
        if (AS_DIRECTIVE_IS("variant_pcs")) { /* STO_AARCH64_VARIANT_PCS */
            as::Text nm;
            if (as::name_parse(a, &p, e, &nm))
                return -1;
            uint32_t y = as::symbol_intern(a, nm.text, nm.length);
            obj::elf_symp(a->object, y)->vis |= 0x80;
            obj::elf_reg(a->object, y);
            return 0;
        }
        break;
    case 'w':
        if (AS_DIRECTIVE_IS("weakref")) { /* .weakref alias, target */
            as::Text al, tg;
            if (as::name_parse(a, &p, e, &al))
                return -1;
            p = as::whitespace_skip(p, e);
            if (p >= e || *p != ',')
                return as::error_report(a, "expected a comma");
            p++;
            if (as::name_parse(a, &p, e, &tg))
                return -1;
            uint32_t ya = as::symbol_intern(a, al.text, al.length),
                     yt = as::symbol_intern(a, tg.text, tg.length);
            if (a->symver_count == a->symver_capacity) {
                uint32_t nc;
                if (a->symver_capacity) {
                    nc = a->symver_capacity * 2;
                } else {
                    nc = 16;
                }
                void *t =
                    as::region_alloc(&a->definitions, sizeof *a->symvers * nc);
                if (a->symver_count)
                    memcpy(t, a->symvers, sizeof *a->symvers * a->symver_count);
                a->symvers = static_cast<decltype(a->symvers)>(t);
                a->symver_capacity = nc;
            }
            a->symvers[a->symver_count].orig = ya;
            a->symvers[a->symver_count].ver = yt;
            a->symvers[a->symver_count].rm = 2;
            a->symver_count++;
            return 0;
        }
        if (AS_DIRECTIVE_IS("word")) {
            int size_2;
            if (a->object->machine == obj::EmX8664) {
                size_2 = 2;
            } else {
                size_2 = 4;
            }
            return as::directive_data(a, p, e, size_2);
        } /* (x86: 2 bytes, as GNU as) */
        if (AS_DIRECTIVE_IS("weak"))
            return as::directive_symbol_attribute(a, p, e, 'w');
        if (AS_DIRECTIVE_IS("warning")) {
            as::Text t = as::text_trim(p, e);
            std::array<char, 4096> buf;
            size_t k = 0;
            const char *q = t.text;
            if (t.length && *q == '"' &&
                static_cast<size_t>(e - q) <= sizeof buf &&
                !as::string_parse(a, &q, e, buf.data(), &k))
                fprintf(stderr, "%s: warning: %.*s\n",
                        a->file_name ? a->file_name : "<stdin>",
                        static_cast<int>(k), buf.data());
            else
                fprintf(
                    stderr,
                    "%s: warning: .warning directive invoked in source file\n",
                    a->file_name ? a->file_name : "<stdin>");
            return 0;
        }
        break;
    case 'x':
        if (AS_DIRECTIVE_IS("xword"))
            return as::directive_data(a, p, e, 8);
        break;
    case 'z':
        if (AS_DIRECTIVE_IS("zero"))
            return as::directive_space(a, p, e);
        break;
    case '2':
        if (AS_DIRECTIVE_IS("2byte"))
            return as::directive_data(a, p, e, 2);
        break;
    case '4':
        if (AS_DIRECTIVE_IS("4byte"))
            return as::directive_data(a, p, e, 4);
        break;
    case '8':
        if (AS_DIRECTIVE_IS("8byte"))
            return as::directive_data(a, p, e, 8);
        break;
    }
    return as::error_report(a, "unknown directive '%.*s'",
                            static_cast<int>(w.length), w.text);
set:;
    as::Text nm;
    if (as::name_parse(a, &p, e, &nm))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p >= e || *p != ',')
        return as::error_report(a, "expected comma");
    return as::symbol_assign(a, nm, p + 1, e);
#undef IS
}

static int statement_assemble(as::Context *a, const char *p, const char *e)
{
    p = as::whitespace_skip(p, e);
    if (p >= e)
        return 0;
    as::Text w = as::text_first_word(p, e);
    if (a->is_coff) [[unlikely]] /* @feat.00 = 0 */
        while (w.text + w.length < e &&
               (w.text[w.length] == '@' ||
                as::char_is_identifier(
                    static_cast<unsigned char>(w.text[w.length]))))
            w.length++;
    int rc, lab = 0;
    if (w.text[0] == '.' &&
        as::directive_conditional(a, w, w.text + w.length, e, &rc))
        return rc;
    if (as::condition_is_ignored(a))
        return 0;
    /* x86: {vex} and {evex} before a mnemonic choose its encoding */
    if (*p == '{' && a->object->machine == obj::EmX8664) {
        int encoding = 0;

        if (e - p >= 5 && !memcmp(p, "{vex}", 5))
            encoding = 1;
        else if (e - p >= 6 && !memcmp(p, "{evex}", 6))
            encoding = 2;
        if (encoding) {
            a->x64_encoding = encoding;
            int r = statement_assemble(a, p + 4 + encoding, e);
            a->x64_encoding = 0;
            return r;
        }
    }
    /* a quoted label: "name": (names with bytes outside ASCII, as clang writes them) */
    while (p < e && *p == '"') {
        const char *t = p;
        as::Text qn;

        if (as::name_parse(a, &t, e, &qn))
            return -1;
        t = as::whitespace_skip(t, e);
        if (t >= e || *t != ':')
            break;
        if (as::label_define(a, qn.text, qn.length))
            return -1;
        p = as::whitespace_skip(t + 1, e);
        if (p >= e)
            return 0;
        w = as::text_first_word(p, e);
        lab = 1;
    }
    /* labels */
    const char *q;
    for (;;) {
        q = as::whitespace_skip(w.text + w.length, e);
        if (!w.length)
            break;
        if (q < e && *q == ':') {
            int numeric = 1;
            for (auto entry : common::vspan(w.text, w.length))
                if (!as::char_is_digit(static_cast<unsigned char>(entry)))
                    numeric = 0;
            if (!numeric &&
                as::char_is_digit(static_cast<unsigned char>(w.text[0])))
                break;
            if (as::label_define(a, w.text, w.length))
                return -1;
            p = as::whitespace_skip(q + 1, e);
            if (p >= e)
                return 0;
            w = as::text_first_word(p, e);
            lab = 1;
            continue;
        }
        break;
    }
    if (!w.length)
        return as::error_report(a, "unexpected token at start of statement");
    if (lab && w.text[0] == '.' &&
        as::directive_conditional(a, w, w.text + w.length, e, &rc))
        return rc; /* "2: .if ..." */
    if (q < e && *q == '=' && !(q + 1 < e && q[1] == '='))
        return as::symbol_assign(a, w, q + 1, e);
    if (q + 4 <= e && !memcmp(q, ".req", 4) &&
        (q + 4 == e ||
         !as::char_is_identifier(static_cast<unsigned char>(q[4])))) {
        as::Text reg = as::text_trim(q + 4, e);
        if (a->alias_count == a->alias_capacity) {
            uint32_t nc;
            if (a->alias_capacity) {
                nc = a->alias_capacity * 2;
            } else {
                nc = 64;
            }
            auto *t = static_cast<as::RegisterAlias *>(as::region_alloc(
                &a->definitions, sizeof(as::RegisterAlias) * nc));
            if (a->alias_count)
                memcpy(t, a->aliases, sizeof *t * a->alias_count);
            a->aliases = t;
            a->alias_capacity = nc;
        }
        a->aliases[a->alias_count].name =
            as::text_duplicate(a, w.text, w.length);
        a->aliases[a->alias_count].register_name =
            as::text_duplicate(a, reg.text, reg.length);
        uint32_t h = as::alias_hash(w.text, w.length);
        a->aliases[a->alias_count].older = a->alias_buckets[h];
        a->alias_buckets[h] = a->alias_count + 1;
        a->alias_count++;
        return 0;
    }
    as::Macro *m;
    if (a->macro_count) {
        m = as::macro_find(a, w.text, w.length);
    } else {
        m = nullptr;
    }
    if (m)
        return as::macro_invoke(a, m, w.text + w.length, e);
    if (w.text[0] == '.')
        return as::directive_dispatch(a, w, w.text + w.length, e);
    int generated = (a->gen_dwarf) && as::gen_dwarf_instruction(a);
    if (a->dwarf_row_is_pending)
        as::dwarf_row_emit(a);
    if (a->object->machine == obj::EmX8664) {
        int r = as::x64_as_instruction_assemble(a, w.text, e, w.length);
        if (generated && !r)
            as::gen_dwarf_prefix(a, w, e);
        return r;
    }
    return as::a64_as_instruction_assemble(a, w.text, e, w.length);
}

/* ---------------------------------------------------------------- driver */

as::Context *as_new()
{
    auto *a =
        static_cast<as::Context *>(as::region_reserve(sizeof(as::Context)));
    a->expansion_text.base = static_cast<uint8_t *>(
        as::region_reserve(static_cast<size_t>(1) << 32));
    a->expansion_text.cap = static_cast<size_t>(1) << 32;
    a->definitions.base = static_cast<uint8_t *>(
        as::region_reserve(static_cast<size_t>(1) << 30));
    a->definitions.cap = static_cast<size_t>(1) << 30;
    common::region_asan_start(
        &a->expansion_text); /* (used: 0, a fresh mapping) */
    common::region_asan_start(&a->definitions);
    a->statement_buffer.base = static_cast<uint8_t *>(
        as::region_reserve(static_cast<size_t>(1) << 24));
    a->statement_buffer.cap = static_cast<size_t>(1) << 24;
    return a;
}

void statistics_get(const as::Context *a, uint64_t *stmts, uint64_t *bytes)
{
    *stmts = a->statement_count;
    *bytes = a->statement_bytes;
}

void as_free(as::Context *a)
{
    vregion_unpoison(&a->expansion_text);
    vregion_unpoison(&a->definitions);
    port::memory_unmap(a->expansion_text.base, a->expansion_text.cap);
    port::memory_unmap(a->definitions.base, a->definitions.cap);
    port::memory_unmap(a->statement_buffer.base, a->statement_buffer.cap);
    port::memory_unmap(a, sizeof *a);
}

void include_directory_set(as::Context *a, const char *dir)
{
    a->incbin_directory = dir;
}
void dwarf_version_set(as::Context *a, int version)
{
    a->dwarf_version_option = version;
}
void debug_directory_set(as::Context *a, const char *dir)
{
    a->debug_directory = dir;
}
void dwarf_producer_set(as::Context *a, const char *producer)
{
    a->dwarf_producer = producer;
}

/*
 * A persistent assembler bound to one ElfObj for a whole TU: as_begin()
 * resets both, as_snippet_assemble() runs statements in the current section
 * (macros, .set variables, numeric labels and the section stack persist
 * across snippets, as in one source file), as_end() flushes literal pools
 * and resolves variables.  The text of every snippet must stay valid until
 * as_end() (macro bodies point into it).  as_run() is the three in one.
 */
void as_begin(as::Context *a, obj::ElfObj *o, const char *name)
{
    a->object = o;
    a->frame_count = 0;
    a->condition_count = 0;
    a->section_stack_count = 0;
    a->failed = 0;
    a->messages[0] = 0;
    a->message_length = a->error_count = 0;
    vregion_truncate(&a->expansion_text, 0);
    vregion_truncate(&a->definitions, 0);
    a->macro_instance_count = 0;
    a->alias_count = 0;
    a->alias_capacity = 0;
    a->aliases = nullptr;
    memset(a->alias_buckets, 0, sizeof a->alias_buckets);
    a->file_name = name;
    a->ident_count = 0;
    a->end_seen = 0;
    a->altmacro_mode = 0;
    /* x86-64 state of a previous source (.intel_syntax, a prefix left pending) is not this one's */
    a->x64_intel_syntax = false;
    a->register_alias_count = a->register_alias_capacity =
        0; /* (their table was in the definitions region, truncated above) */
    a->register_aliases = nullptr;
    a->x64_vex_derived = 0;
    a->x64_vex_derived_256 = false;
    a->x64_lock_prefix = 0;
    a->x64_operand_size = 0;
    a->x64_high_byte = 0;
    a->end_line = 0;
    a->cfi_instruction_count = a->cfi_instruction_capacity =
        a->frame_description_count = a->frame_description_capacity = 0;
    a->in_frame_description = 0;
    a->cfi_eh_frame_selected = 0;
    a->symver_count = a->symver_capacity = 0;
    a->addrsig_symbol_count = a->addrsig_symbol_capacity = 0;
    a->dwarf_file_count = a->dwarf_file_capacity = a->dwarf_directory_count =
        a->dwarf_directory_capacity = a->dwarf_row_count =
            a->dwarf_row_capacity = 0;
    a->variable_item_count = a->variable_item_capacity = 0;
    a->dwarf_row_is_pending = a->dwarf_table_is_due = 0;
    a->variable_rank = nullptr;
    a->is_coff = o->format == obj::ObjCoff;
    if (a->dwarf_version_option) {
        a->dwarf_version = a->dwarf_version_option;
    } else if (o->format == obj::ObjCoff) {
        a->dwarf_version = 4;
    } else {
        a->dwarf_version = 5;
    }
    if (a->debug_directory) {
        a->gen_dwarf = 2;
    } else {
        a->gen_dwarf = 0;
    }
    a->gen_file = 0;
    a->cpp_file = nullptr;
    a->cpp_line_delta = 0;
    a->gen_section_count = a->gen_section_capacity = a->gen_label_count =
        a->gen_label_capacity = a->gen_name_count = a->gen_name_capacity = 0;
    memset(&a->dwarf_row_pending, 0, sizeof a->dwarf_row_pending);
    a->dwarf_row_pending.flags = 1;
    a->macro_mask = 255;
    a->macro_count = 0;
    a->macro_table = static_cast<as::Macro **>(as::region_alloc(
        &a->definitions, sizeof(as::Macro *) * (a->macro_mask + 1)));
    memset(a->macro_table, 0, sizeof(as::Macro *) * (a->macro_mask + 1));
    a->literal_pool_count = 0;
    a->literal_pool_capacity = 0;
    a->literal_pools = nullptr;
    a->variable_mask = 63;
    a->variable_count = 0;
    a->variables = static_cast<as::Variable *>(as::region_alloc(
        &a->definitions, sizeof(as::Variable) * (a->variable_mask + 1)));
    memset(a->variables, 0, sizeof(as::Variable) * (a->variable_mask + 1));
    a->numeric_label_mask = 255;
    a->numeric_label_count = 0;
    a->numeric_labels = static_cast<as::NumericLabel *>(
        as::region_alloc(&a->definitions, sizeof(as::NumericLabel) *
                                              (a->numeric_label_mask + 1)));
    memset(a->numeric_labels, 0,
           sizeof(as::NumericLabel) * (a->numeric_label_mask + 1));
    obj::elf_reset(o);
    uint32_t text_sec = as::section_standard_find(a, ".text");
    obj::elf_sec(o, text_sec)->align = 2;
    if (o->format ==
        obj::
            ObjCoff) { /* MC's initSections: .text, .data, .bss, all 4-aligned */
        obj::elf_sec(o, as::section_standard_find(a, ".data"))->align = 2;
        obj::elf_sec(o, as::section_standard_find(a, ".bss"))->align = 2;
    }
    a->coff_symbol_definition = 0;
    a->fragment_current = a->fragment_previous = text_sec;
}

int snippet_assemble(as::Context *a, const char *text, size_t len)
{
    obj::ElfObj *o = a->object;
    if (a->failed)
        return -1;
    if (a->gen_dwarf == 2)
        as::gen_dwarf_start(a, text, len);
    as::frame_push(a, text, len, as::AsFrameFile, 0);
    while (a->frame_count && !a->failed) {
        as::Frame *f = &a->frames[a->frame_count - 1];
        if (f->cursor >= f->end) {
            as::frame_pop(a);
            continue;
        }
        const char *raw, *s;
        size_t n = as::statement_next_here(a, f, &raw, &s);
        a->statement_count++;
        a->statement_bytes += n + 1;
        if (as::statement_assemble(a, s, s + n)) {
            size_t k = strlen(a->messages);
            int selected;
            if (n > 200) {
                selected = 200;
            } else {
                selected = static_cast<int>(n);
            }
            k += static_cast<size_t>(
                snprintf(a->messages + k, sizeof a->messages - k,
                         "\n  in: %.*s", static_cast<int>(selected), s));
            /* the instantiations it is in, innermost first (llvm-mc's notes) */
            for (int i = a->frame_count - 1;
                 i > 0 && a->frames[i].kind != as::AsFrameFile &&
                 k < sizeof a->messages;
                 i--)
                k += static_cast<size_t>(
                    snprintf(a->messages + k, sizeof a->messages - k,
                             "\n%s:%u: note: while in macro instantiation",
                             a->frames[i - 1].kind == as::AsFrameFile
                                 ? a->file_name
                                 : "<instantiation>",
                             a->frames[i].caller_line));
            /* as llvm-mc: report it and go on with the next statement (at most 20) */
            a->message_length = static_cast<uint32_t>(strlen(a->messages));
            if (++a->error_count >= 20 ||
                a->message_length + 600 > sizeof a->messages)
                break;
            a->failed = 0;
            continue;
        }
        if (o->has_err) {
            as::error_report(a, "%s", o->err);
            break;
        }
        if (a->end_seen)
            break; /* .end: the rest of the input is ignored */
    }
    a->frame_count = 0;
    if (a->error_count)
        a->failed = 1;
    if (a->failed) {
        return -1;
    }
    return 0;
}

int as_end(as::Context *a)
{
    obj::ElfObj *o = a->object;
    if (a->condition_count &&
        (!a->failed ||
         a->error_count)) { /* (after statement errors too, as llvm-mc) */
        a->failed = 0;
        as::error_report(a, "unmatched .ifs or .elses");
    }
    if (!a->failed && a->literal_pool_count)
        as::a64_as_pools_flush(a);
    if (!a->failed) {
        /* undefined numeric forward references */
        for (uint32_t i = 0; i <= a->numeric_label_mask; i++)
            if (a->numeric_labels[i].forward &&
                !(obj::elf_symp(o, a->numeric_labels[i].forward)->flags &
                  obj::EsymDefined)) {
                as::error_report(a, "directional label undefined");
                break;
            }
    }
    if (!a->failed && a->variable_count) {
        for (uint32_t i = 0; i <= a->variable_mask; i++) {
            as::Variable *vr = &a->variables[i];
            if (!vr->symbol || vr->value.add == static_cast<uint32_t>(-1))
                continue;
            obj::ElfSym *s = obj::elf_symp(o, vr->symbol);
            if (s->flags & obj::EsymTemp)
                continue;
            as::Value v = vr->value;
            as::value_fold(a, &v);
            if (v.add && !v.sub &&
                (obj::elf_symp(o, v.add)->flags & obj::EsymDefined)) {
                obj::ElfSym *t = obj::elf_symp(o, v.add);
                obj::elf_define(o, vr->symbol, t->frag,
                                t->value + static_cast<uint64_t>(v.c));
                if (t->alias) {
                    s->alias = t->alias;
                } else {
                    s->alias = v.add;
                }
            } else if (!v.add && !v.sub)
                obj::elf_define_abs(o, vr->symbol, static_cast<uint64_t>(v.c));
            else if (v.add && !v.sub && !v.c) {
                /* x = undefined, MC's variable: uses of x are of the other
                   symbol; a local one nothing refers to is not written
                   (clang's aliases of members never defined) */
                s->alias = v.add;
                /* (a use already made, `.quad x; .set x, y`, is of y) */
                auto *fixes = static_cast<obj::ElfFix *>(
                    static_cast<void *>(o->fixes.base));
                ELF_EACH_FIXUP_IN_LAYOUT(o, fixes, fi)
                {
                    if (fixes[fi].v.add == vr->symbol)
                        fixes[fi].v.add = v.add;
                    if (fixes[fi].v.sub == vr->symbol)
                        fixes[fi].v.sub = v.add;
                }
                if (s->bind == obj::StbLocal) {
                    s->flags &= ~static_cast<uint32_t>(obj::EsymUsed);
                    s->flags |= obj::EsymNosymtab;
                }
            } else {
                as::error_report(a, "unsupported variable '%s'", s->name);
                break;
            }
        }
    }
    if (!a->failed && a->variable_item_count)
        as::variable_items_finish(a);
    if (!a->failed && a->frame_description_count)
        as::cfi_frame_emit(a);
    if (!a->failed && a->gen_dwarf)
        as::gen_dwarf_finish(a);
    if (!a->failed && a->dwarf_table_is_due)
        as::dwarf_line_finish(a);
    if (!a->failed && a->symver_count)
        as::symver_finish(a);
    if (!a->failed && a->addrsig_symbol_count) {
        o->addrsig =
            a->addrsig_symbols; /* in a->defs: lives until the next run, after the object is written */
        o->naddrsig = a->addrsig_symbol_count;
    }
    if (a->failed) {
        return -1;
    }
    return 0;
}

const char *message_get(const as::Context *a)
{
    return a->messages;
}
uint32_t fragment_current(const as::Context *a)
{
    return a->fragment_current;
}
int is_failed(const as::Context *a)
{
    return a->failed;
}

/* a symbol as an operand names it (".L" names are temporary) */
uint32_t symbol_by_name(as::Context *a, const char *name, size_t len)
{
    return as::symbol_intern(a, name, len);
}

/* sym + c as an operand expression: .set variables substituted, folded */
obj::ElfVal symbol_value(as::Context *a, uint32_t y, int64_t c)
{
    if (a->variable_count) {
        as::Variable *vr = as::variable_slot_find(a, y, 0);
        if (vr && vr->value.add != static_cast<uint32_t>(-1)) {
            as::Value v = vr->value;
            as::value_fold(a, &v);
            v.c += c;
            return v;
        }
    }
    if (y && (obj::elf_symp(a->object, y)->flags & obj::EsymAbs))
        return VCC_LITERAL(obj::ElfVal, 0, 0,
                           (int64_t)obj::elf_symp(a->object, y)->value + c);
    return VCC_LITERAL(obj::ElfVal, y, 0, c);
}

/* "y:" at the current position */
int label_define_symbol(as::Context *a, uint32_t y)
{
    obj::ElfSym *ys = obj::elf_symp(a->object, y);
    if (ys->flags & obj::EsymDefined)
        return as::error_report(a, "invalid symbol redefinition");
    obj::elf_define(a->object, y, a->fragment_current,
                    obj::elf_frag(a->object, a->fragment_current)->size);
    return 0;
}

int run(as::Context *a, obj::ElfObj *o, const char *text, size_t len,
        const char *name, const char **msg)
{
    as::as_begin(a, o, name);
    if ((as::snippet_assemble(a, text, len) | as::as_end(a)) != 0) {
        *msg = a->messages;
        return -1;
    }
    return 0;
}

} // namespace as
