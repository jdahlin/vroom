/* call-frame-information.c: the .cfi_* directives and the .eh_frame section built from them, as MC's
 * FrameEmitterImpl writes it (CIEs shared by FDEs with the same signal/simple/RA/B-key, entries padded
 * with DW_CFA_nop).
 *
 * The directives only record instructions and frame descriptions in the context; the section is
 * written once, by as_cfi_frame_emit from as_end, after variable items are relaxed, because FDE
 * ranges are label differences that need the final layout.  Errors (an unfinished .cfi_startproc,
 * CFI across sections, more than 8 distinct CIEs, .debug_frame with COFF or with .eh_frame) fail the assembly.  DWARF register
 * numbers follow the object's machine (arm64 or x86-64).
 *
 * The directives: https://sourceware.org/binutils/docs/as/CFI-directives.html
 * The CIE and FDE fields and the DW_CFA_ instructions: DWARF5 6.4.1, 6.4.2 and 7.24
 *   (https://dwarfstd.org/doc/DWARF5.pdf)
 * .eh_frame's differences from .debug_frame (CIE_id 0, the FDE's CIE_pointer relative, the 'z'
 *   augmentation, DW_EH_PE_ pointers): Linux Standard Base Core, "Exception Frames",
 *   https://refspecs.linuxfoundation.org/LSB_5.0.0/LSB-Core-generic/LSB-Core-generic/ehframechpt.html
 * DWARF register numbers: x86-64 psABI https://gitlab.com/x86-psABIs/x86-64-ABI ; arm64
 *   https://github.com/ARM-software/abi-aa/blob/main/aadwarf64/aadwarf64.rst */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include "common/literal.h"
#include "common/fail.h"

module as;

import :internal;

extern "C++" {

namespace as
{

/* ---------------------------------------------------------------- CFI */

/* a DWARF register: x0-x30/w0-w30, sp/wsp, fp, lr, v/b/h/s/d/q 0-31 (64+), or a number */
/* x86-64's DWARF register numbers (the SysV psABI's)
   DWARF register numbers: x86-64 psABI, figure "DWARF Register Number Mapping" */
static int cfi_register_x64_parse(const char *s, size_t n)
{
    static std::array<const char *const, 17> nm = {
        "rax", "rdx", "rcx", "rbx", "rsi", "rdi", "rbp", "rsp", "r8",
        "r9",  "r10", "r11", "r12", "r13", "r14", "r15", "rip"};
    std::array<char, 8> b;

    if (n >= sizeof b)
        return -1;
    for (size_t i = 0; i < n; i++)
        b[i] = static_cast<char>(
            as::char_to_lower(static_cast<unsigned char>(s[i])));
    b[n] = 0;
    for (int i = 0; i < 17; i++)
        if (!strcmp(b.data(), nm[static_cast<size_t>(i)]))
            return i;
    if (!strncmp(b.data(), "xmm", 3) &&
        as::char_is_digit(static_cast<unsigned char>(b[3])) &&
        atoi(b.data() + 3) < 16)
        return 17 + atoi(b.data() + 3);
    return -1;
}

/* DWARF register numbers: x86-64 psABI; arm64: aadwarf64 4.1 */
static int cfi_register_parse(as::Context *a, const char **pp, const char *e,
                              uint32_t *r)
{
    const char *p = as::whitespace_skip(*pp, e), *s = p;
    if (a->object->machine == obj::EmX8664 && p < e && *p == '%') {
        int k = 0;
        s = ++p;
        while (p < e &&
               (as::char_is_identifier(static_cast<unsigned char>(*p)) ||
                as::char_is_digit(static_cast<unsigned char>(*p))))
            p++;
        if ((k = as::cfi_register_x64_parse(s, static_cast<size_t>(p - s))) < 0)
            return as::error_report(a, "invalid register name");
        *pp = p;
        *r = static_cast<uint32_t>(k);
        return 0;
    }
    while (p < e && as::char_is_identifier(static_cast<unsigned char>(*p)))
        p++;
    auto n = static_cast<size_t>(p - s);
    if (!n)
        return as::error_report(a, "expected register");
    *pp = p;
    /* x86-64: a register's name may come without its % */
    if (a->object->machine == obj::EmX8664 &&
        !as::char_is_digit(static_cast<unsigned char>(s[0]))) {
        int k = as::cfi_register_x64_parse(s, n);

        if (k < 0)
            return as::error_report(a, "invalid register name");
        *r = static_cast<uint32_t>(k);
        return 0;
    }
    if (as::char_is_digit(static_cast<unsigned char>(s[0]))) {
        uint32_t v = 0;
        for (auto entry : common::vspan(s, n)) {
            if (!as::char_is_digit(static_cast<unsigned char>(entry)))
                return as::error_report(a, "invalid register number");
            v = v * 10 + static_cast<uint32_t>(entry - '0');
        }
        *r = v;
        return 0;
    }
    if ((n == 2 && !strncasecmp(s, "sp", 2)) ||
        (n == 3 && !strncasecmp(s, "wsp", 3))) {
        *r = 31;
        return 0;
    }
    if (n == 2 && !strncasecmp(s, "fp", 2)) {
        *r = 29;
        return 0;
    }
    if (n == 2 && !strncasecmp(s, "lr", 2)) {
        *r = 30;
        return 0;
    }
    char c = static_cast<char>(s[0] | 0x20);
    if (n >= 2 && n <= 3 && strchr("xwvbhsdq", c) &&
        as::char_is_digit(static_cast<unsigned char>(s[1])) &&
        (n == 2 || as::char_is_digit(static_cast<unsigned char>(s[2])))) {
        auto v = static_cast<uint32_t>(s[1] - '0');
        if (n == 3)
            v = v * 10 + static_cast<uint32_t>(s[2] - '0');
        if ((c == 'x' || c == 'w') ? v > 30 : v > 31)
            return as::error_report(a, "invalid register name");
        if ((c == 'x' || c == 'w')) {
            *r = v;
        } else {
            *r = 64 + v;
        }
        return 0;
    }
    return as::error_report(a, "invalid register name");
}

static as::CfiInstruction *cfi_instruction_push(as::Context *a, uint8_t op)
{
    as::CfiInstruction *c = &a->cfi_instructions.emplace_back();
    c->operation = op;
    c->label = as::label_temporary_define(a);
    a->frame_descriptions.back().instruction_count++;
    return c;
}

/* an encoding .cfi_personality and .cfi_lsda take, as MC's: a format of a
   fixed size, absolute or relative to its place, DW_EH_PE_indirect or not */
static bool pointer_encoding_is_valid(int64_t encoding)
{
    if (encoding & ~int64_t{0xff})
        return false;
    switch (encoding & 0x0f) {
    case dwarf::DW_EH_PE_absptr:
    case dwarf::DW_EH_PE_udata2:
    case dwarf::DW_EH_PE_udata4:
    case dwarf::DW_EH_PE_udata8:
    case dwarf::DW_EH_PE_signed:
    case dwarf::DW_EH_PE_sdata2:
    case dwarf::DW_EH_PE_sdata4:
    case dwarf::DW_EH_PE_sdata8:
        break;
    default:
        return false;
    }
    int64_t application = encoding & 0x70;
    return application == dwarf::DW_EH_PE_absptr ||
           application == dwarf::DW_EH_PE_pcrel;
}

static uint32_t encoded_pointer_size(uint8_t encoding)
{
    switch (encoding & 0x0f) {
    case dwarf::DW_EH_PE_udata2:
    case dwarf::DW_EH_PE_sdata2:
        return 2;
    case dwarf::DW_EH_PE_udata4:
    case dwarf::DW_EH_PE_sdata4:
        return 4;
    default:
        return 8;
    }
}

/* ELF's relocation of a pointer of `size` bytes */
static uint32_t pointer_relocation(bool x86, uint32_t size, bool relative)
{
    struct Row {
        uint32_t size;
        bool relative;
        uint32_t x64, a64;
    };
    static constexpr auto rows = std::to_array<Row>({
        {.size = 2, .relative = false, .x64 = RX866416, .a64 = RAarch64Abs16},
        {.size = 2, .relative = true, .x64 = RX8664Pc16, .a64 = RAarch64Prel16},
        {.size = 4, .relative = false, .x64 = RX866432, .a64 = RAarch64Abs32},
        {.size = 4, .relative = true, .x64 = RX8664Pc32, .a64 = RAarch64Prel32},
        {.size = 8, .relative = false, .x64 = RX866464, .a64 = RAarch64Abs64},
        {.size = 8, .relative = true, .x64 = RX8664Pc64, .a64 = RAarch64Prel64},
    });
    for (const Row &row : rows)
        if (row.size == size && row.relative == relative)
            return x86 ? row.x64 : row.a64;
    VBUG("a pointer encoding's size");
}

/* the .cfi_ directives: https://sourceware.org/binutils/docs/as/CFI-directives.html */
int directive_cfi(as::Context *a, as::Text w, const char *p, const char *e)
{
#define AS_CFI_DIRECTIVE_IS(lit)                                               \
    (w.length == sizeof(lit) - 1 && !memcmp(w.text, lit, w.length))
    p = as::whitespace_skip(p, e);
    if (AS_CFI_DIRECTIVE_IS("cfi_sections")) {
        int eh = 0, dbg = 0;
        while (p < e) {
            const char *s = p;
            while (p < e && *p != ',' && *p != ' ' && *p != '\t')
                p++;
            as::Text t = {.text = s, .length = static_cast<uint32_t>(p - s)};
            if (as::text_equals(t, ".eh_frame"))
                eh = 1;
            else if (as::text_equals(t, ".debug_frame"))
                dbg = 1;
            p = as::whitespace_skip(p, e);
            if (p < e && *p == ',')
                p = as::whitespace_skip(p + 1, e);
        }
        /* selecting .debug_frame is accepted; a frame described while it is selected is the error (eh_frame_emit) */
        a->cfi_debug_frame_selected = dbg;
        a->cfi_eh_frame_selected = !eh;
        return 0;
    }
    if (AS_CFI_DIRECTIVE_IS("cfi_startproc")) {
        if (a->in_frame_description)
            return as::error_report(
                a, "starting new .cfi frame before finishing the previous one");
        as::FrameDescription *f = &a->frame_descriptions.emplace_back();
        as::Text t = as::text_trim(p, e);
        if (t.length) {
            if (!as::text_equals(t, "simple"))
                return as::error_report(a, "unexpected token");
            f->is_simple = 1;
        }
        f->start = as::label_temporary_define(a);
        f->first_instruction = a->cfi_instructions.size();
        if (a->object->machine == obj::EmX8664) {
            f->return_address_register = 16;
        } else {
            f->return_address_register = 30;
        }
        a->in_frame_description = 1;
        return 0;
    }
    if (!a->in_frame_description)
        return as::error_report(a,
                                "this directive must appear between "
                                ".cfi_startproc and .cfi_endproc directives");
    as::FrameDescription *f = &a->frame_descriptions.back();
    if (AS_CFI_DIRECTIVE_IS("cfi_endproc")) {
        f->end = as::label_temporary_define(a);
        a->in_frame_description = 0;
        return 0;
    }
    if (AS_CFI_DIRECTIVE_IS("cfi_signal_frame")) {
        f->is_signal = 1;
        return 0;
    }
    if (AS_CFI_DIRECTIVE_IS("cfi_personality") ||
        AS_CFI_DIRECTIVE_IS("cfi_lsda")) {
        /* .cfi_personality ENCODING, SYMBOL and .cfi_lsda ENCODING, SYMBOL */
        int is_lsda = AS_CFI_DIRECTIVE_IS("cfi_lsda");
        int64_t enc = 0;
        as::Value v;
        if (as::expression_absolute_parse(a, &p, e, &enc))
            return -1;
        if (enc == dwarf::DW_EH_PE_omit)
            return 0;
        p = as::whitespace_skip(p, e);
        if (p >= e || *p != ',')
            return as::error_report(a, "expected a comma");
        p = as::whitespace_skip(p + 1, e);
        if (as::expression_value_parse(a, &p, e, &v))
            return -1;
        if (a->object->format == obj::ObjMachO) {
            bool wide = is_lsda && enc == dwarf::DW_EH_PE_pcrel;
            if (!wide && (enc & 0x7f) !=
                             (dwarf::DW_EH_PE_pcrel | dwarf::DW_EH_PE_sdata4))
                return as::error_report(a, "unsupported pointer encoding (only "
                                           "pc-relative sdata4)");
        } else if (!pointer_encoding_is_valid(enc)) {
            return as::error_report(a, "unsupported encoding");
        }
        if (is_lsda)
            f->has_lsda = 1, f->lsda_encoding = static_cast<uint8_t>(enc),
            f->lsda = v;
        else
            f->has_personality = 1,
            f->personality_encoding = static_cast<uint8_t>(enc),
            f->personality = v;
        return 0;
    }
    if (AS_CFI_DIRECTIVE_IS("cfi_b_key_frame")) {
        f->uses_b_key = 1;
        return 0;
    }
    if (AS_CFI_DIRECTIVE_IS("cfi_return_column"))
        return as::cfi_register_parse(a, &p, e, &f->return_address_register);
    if (AS_CFI_DIRECTIVE_IS("cfi_remember_state")) {
        as::cfi_instruction_push(a, as::AsCfiRemember);
        return 0;
    }
    if (AS_CFI_DIRECTIVE_IS("cfi_restore_state")) {
        as::cfi_instruction_push(a, as::AsCfiRestoreState);
        return 0;
    }
    if (AS_CFI_DIRECTIVE_IS("cfi_negate_ra_state") ||
        AS_CFI_DIRECTIVE_IS("cfi_window_save")) {
        as::cfi_instruction_push(a, as::AsCfiNegateRa);
        return 0;
    }
    if (AS_CFI_DIRECTIVE_IS("cfi_escape")) {
        auto *b = static_cast<uint8_t *>(common::region_push(
            &a->definitions, static_cast<size_t>(e - p) + 1, 8));
        uint32_t n = 0;
        while (p < e) {
            int64_t v = 0;
            if (as::expression_absolute_parse(a, &p, e, &v))
                return -1;
            b[n++] = static_cast<uint8_t>(v);
            p = as::whitespace_skip(p, e);
            if (p < e && *p == ',')
                p = as::whitespace_skip(p + 1, e);
        }
        as::CfiInstruction *c = as::cfi_instruction_push(a, as::AsCfiEscape);
        c->escape_bytes = b;
        c->offset = n;
        return 0;
    }
    int64_t off = 0;
    uint32_t r1 = 0, r2 = 0;
    uint8_t op = 0;
    if (AS_CFI_DIRECTIVE_IS("cfi_def_cfa_offset") ||
        AS_CFI_DIRECTIVE_IS("cfi_adjust_cfa_offset")) {
        if (as::expression_absolute_parse(a, &p, e, &off))
            return -1;
        op = AS_CFI_DIRECTIVE_IS("cfi_adjust_cfa_offset")
                 ? as::AsCfiAdjust
                 : as::AsCfiDefCfaOffset;
    } else if (AS_CFI_DIRECTIVE_IS("cfi_def_cfa_register") ||
               AS_CFI_DIRECTIVE_IS("cfi_restore") ||
               AS_CFI_DIRECTIVE_IS("cfi_undefined") ||
               AS_CFI_DIRECTIVE_IS("cfi_same_value")) {
        if (as::cfi_register_parse(a, &p, e, &r1))
            return -1;
        op = AS_CFI_DIRECTIVE_IS("cfi_def_cfa_register")
                 ? as::AsCfiDefCfaRegister
             : AS_CFI_DIRECTIVE_IS("cfi_restore")   ? as::AsCfiRestore
             : AS_CFI_DIRECTIVE_IS("cfi_undefined") ? as::AsCfiUndefined
                                                    : as::AsCfiSame;
    } else if (AS_CFI_DIRECTIVE_IS("cfi_def_cfa") ||
               AS_CFI_DIRECTIVE_IS("cfi_offset") ||
               AS_CFI_DIRECTIVE_IS("cfi_rel_offset") ||
               AS_CFI_DIRECTIVE_IS("cfi_register")) {
        if (as::cfi_register_parse(a, &p, e, &r1))
            return -1;
        p = as::whitespace_skip(p, e);
        if (p >= e || *p != ',')
            return as::error_report(a, "expected comma");
        p++;
        if (AS_CFI_DIRECTIVE_IS("cfi_register")) {
            if (as::cfi_register_parse(a, &p, e, &r2))
                return -1;
            op = as::AsCfiRegister;
        } else {
            if (as::expression_absolute_parse(a, &p, e, &off))
                return -1;
            op = AS_CFI_DIRECTIVE_IS("cfi_def_cfa")  ? as::AsCfiDefCfa
                 : AS_CFI_DIRECTIVE_IS("cfi_offset") ? as::AsCfiOffset
                                                     : as::AsCfiRelOffset;
        }
    } else
        return as::error_report(a, "unknown directive '.%.*s'",
                                static_cast<int>(w.length), w.text);
    as::CfiInstruction *c = as::cfi_instruction_push(a, op);
    c->register_first = r1;
    c->register_second = r2;
    c->offset = off;
    return 0;
#undef CFIS
}

/* frame descriptions by rank, those of one in the order they were described */
struct FrameOrder {
    const uint64_t *rank;
    bool operator()(uint32_t a, uint32_t b) const
    {
        if (rank[a] != rank[b])
            return rank[a] < rank[b];
        return a < b;
    }
};

/* .eh_frame as MC's FrameEmitterImpl writes it: per FDE, its CIE first when
 * it is new; entries padded to 4 with DW_CFA_nop
   DWARF5 6.4.1 (CIE and FDE), 6.4.2 (instructions: 6.4.2.1 row creation, 6.4.2.2 CFA,
   6.4.2.3 register rules, 6.4.2.4 row state) */
void eh_frame_emit(as::Context *a)
{
    obj::ElfObj *o = a->object;
    if (a->in_frame_description) {
        as::error_report(a, "unfinished frame");
        return;
    }
    if (a->frame_descriptions.empty())
        return;
    int x86 = o->machine == obj::EmX8664, coff = o->format == obj::ObjCoff;
    /* Mach-O (MC): pc-relative pointers of 8 bytes, the personality routine's through the GOT */
    bool macho = o->format == obj::ObjMachO;
    /* .cfi_sections .debug_frame (DWARF5 6.4.1, no 'z' augmentation: CIE_id 0xffffffff, version 4, absolute pointers) */
    int dbg = a->cfi_debug_frame_selected;
    if (dbg && (coff || !a->cfi_eh_frame_selected)) {
        as::error_report(
            a, "only .debug_frame alone is supported, and not for COFF");
        return;
    }
    if (a->cfi_eh_frame_selected && !dbg)
        return;
    /* COFF (MC for x86_64-w64-mingw32): a data alignment factor of -4 and absolute 8-byte FDE addresses */
    int data_alignment_factor = 0;
    if ((x86 && !coff) || macho) {
        data_alignment_factor = -8;
    } else {
        data_alignment_factor = -4;
    }
    uint32_t sec = 0;
    if (dbg) {
        sec =
            obj::elf_section(o, ".debug_frame", 12,
                             static_cast<uint32_t>(obj::ShtProgbits), 0, 0, 0);
    } else if (coff) {
        sec = obj::coff_section(o, ".eh_frame", 9,
                                obj::CoffScnInitData | obj::CoffScnRead, 0, 0);
    } else if (macho) {
        constexpr std::string_view name =
            "__TEXT,__eh_frame,coalesced,"
            "no_toc+strip_static_syms+live_support";
        sec = obj::elf_section(
            o, name.data(), static_cast<uint32_t>(name.size()),
            static_cast<uint32_t>(obj::ShtProgbits), obj::ShfAlloc, 0, 0);
    } else {
        sec = obj::elf_section(o, ".eh_frame", 9,
                               x86 ? 0x70000001u /* SHT_X86_64_UNWIND */
                                   : static_cast<uint32_t>(obj::ShtProgbits),
                               obj::ShfAlloc, 0, 0);
    }
    uint32_t fr = sec;
    obj::elf_sec(o, sec)->align =
        std::max<uint32_t>(obj::elf_sec(o, sec)->align, 3);
    obj::elf_data(o, fr);
    as::fragment_offsets_cache(o);
    /* (at most one a frame description) */
    struct {
        uint32_t key, off, personality;
        uint8_t has_personality, has_lsda;
        uint8_t personality_encoding, lsda_encoding;
    } *cies = static_cast<decltype(cies)>(common::region_push(
        &a->definitions,
        sizeof *cies * static_cast<size_t>(a->frame_descriptions.size()), 8));
    uint32_t ncie = 0;
    struct {
        size_t off;
        as::Value v;
        uint32_t size;
        bool relative; /* to its place */
    } *ptrs = static_cast<decltype(ptrs)>(common::region_push(
        &a->definitions,
        sizeof *ptrs *
            (2 * static_cast<size_t>(a->frame_descriptions.size()) + 8),
        8));
    uint32_t nptrs = 0;
    size_t cap = 64;
    for (uint32_t i = 0; i < a->frame_descriptions.size(); i++) {
        cap += 128 + 16 * static_cast<size_t>(
                              a->frame_descriptions[i].instruction_count);
        if ((coff || dbg) && (a->frame_descriptions[i].has_personality ||
                              a->frame_descriptions[i].has_lsda)) {
            as::error_report(a, ".cfi_personality and .cfi_lsda are not "
                                "supported for COFF or .debug_frame");
            return;
        }
    }
    for (const auto &cfi_instruction : a->cfi_instructions)
        if (cfi_instruction.operation == as::AsCfiEscape)
            cap += static_cast<size_t>(cfi_instruction.offset);
    as::ByteSpan b = {.p = static_cast<uint8_t *>(
                          common::region_push(&a->definitions, cap, 8)),
                      .n = 0};
    auto *pcbs = static_cast<size_t *>(common::region_push(
        &a->definitions, sizeof(size_t) * a->frame_descriptions.size(), 8));
    auto *fde_cie = static_cast<uint32_t *>(common::region_push(
        &a->definitions, sizeof(uint32_t) * a->frame_descriptions.size(), 8));
    /* MC pads to the pointer size in .debug_frame */
    uint32_t cie_alignment_mask = 3;
    if (dbg)
        cie_alignment_mask = 7;
    /* MC stable-sorts the FDEs by CIE key: personality (none first), its
       encoding, the LSDA's encoding, signal frame, simple, RA column, B key.
       MC orders two personalities by symbol address; here they keep the
       order they first appear in */
    auto *ord = static_cast<uint32_t *>(common::region_push(
        &a->definitions, sizeof(uint32_t) * a->frame_descriptions.size(), 8));
    auto *rank = static_cast<uint64_t *>(common::region_push(
        &a->definitions, sizeof(uint64_t) * a->frame_descriptions.size(), 8));
    auto *personalities =
        static_cast<decltype(a->frame_descriptions[0].personality.add) *>(
            common::region_push(
                &a->definitions,
                sizeof(a->frame_descriptions[0].personality.add) *
                    a->frame_descriptions.size(),
                8));
    uint32_t npersonalities = 0;
    for (uint32_t i = 0; i < a->frame_descriptions.size(); i++) {
        as::FrameDescription *f = &a->frame_descriptions[i];
        /* 0 none, else 1 + the personality's index among the distinct ones */
        uint64_t personality = 0;
        if (f->has_personality) {
            uint32_t j = 0;
            while (j < npersonalities && personalities[j] != f->personality.add)
                j++;
            if (j == npersonalities)
                personalities[npersonalities++] = f->personality.add;
            personality = static_cast<uint64_t>(j) + 1;
        }
        uint64_t encodings = 0;
        if (f->has_personality)
            encodings |= static_cast<uint64_t>(f->personality_encoding) << 8;
        if (f->has_lsda)
            encodings |= f->lsda_encoding;
        uint32_t key = static_cast<uint32_t>(f->is_signal) << 30 |
                       static_cast<uint32_t>(f->is_simple) << 29 |
                       f->return_address_register << 1 | f->uses_b_key;
        rank[i] = personality << 47 | encodings << 31 | key;
        ord[i] = i;
    }
    std::sort(ord, ord + a->frame_descriptions.size(), FrameOrder{rank});
    for (uint32_t oi = 0; oi < a->frame_descriptions.size(); oi++) {
        uint32_t i = ord[oi];
        as::FrameDescription *f = &a->frame_descriptions[i];
        uint32_t key = static_cast<uint32_t>(f->is_signal) << 30 |
                       static_cast<uint32_t>(f->is_simple) << 29 |
                       f->return_address_register << 1 | f->uses_b_key;
        uint32_t ci = 0;
        for (ci = 0; ci < ncie; ci++)
            if (cies[ci].key == key &&
                cies[ci].has_personality == f->has_personality &&
                cies[ci].has_lsda == f->has_lsda &&
                (!f->has_lsda || cies[ci].lsda_encoding == f->lsda_encoding) &&
                (!f->has_personality ||
                 (cies[ci].personality == f->personality.add &&
                  cies[ci].personality_encoding == f->personality_encoding)))
                break;
        if (ci == ncie) {
            cies[ncie].key = key;
            cies[ncie].off = static_cast<uint32_t>(b.n);
            cies[ncie].has_personality = f->has_personality;
            cies[ncie].has_lsda = f->has_lsda;
            cies[ncie].personality_encoding = f->personality_encoding;
            cies[ncie].lsda_encoding = f->lsda_encoding;
            if (f->has_personality) {
                cies[ncie].personality = f->personality.add;
            } else {
                cies[ncie].personality = 0;
            }
            ncie++;
            /* the CIE (DWARF5 6.4.1): length (patched below), CIE_id,
               version, augmentation */
            size_t st = b.n;
            b.n += 4;
            memset(b.p + b.n, 0, 4);
            b.n += 4; /* CIE_id: 0 in .eh_frame */
            if (dbg) {
                memset(b.p + b.n - 4, 0xff, 4); /* 0xffffffff in .debug_frame */
                b.p[b.n++] = 4;                 /* version */
                b.p[b.n++] = 0;                 /* no augmentation */
                b.p[b.n++] = 8;                 /* address_size */
                b.p[b.n++] = 0;                 /* segment_selector_size */
            } else {
                b.p[b.n++] = 1; /* version */
                b.p[b.n++] = 'z';
                if (f->has_personality)
                    b.p[b.n++] = 'P';
                if (f->has_lsda)
                    b.p[b.n++] = 'L';
                b.p[b.n++] = 'R';
                if (f->is_signal)
                    b.p[b.n++] = 'S';
                if (f->uses_b_key)
                    b.p[b.n++] = 'B';
                b.p[b.n++] = 0;
            }
            as::leb128_unsigned_append(&b, 1); /* code_alignment_factor */
            as::leb128_signed_append(&b, data_alignment_factor);
            /* return_address_register */
            b.p[b.n++] = static_cast<uint8_t>(f->return_address_register);
            if (!dbg) {
                /* augmentation_data_length, augmentation_data */
                uint32_t personality_size =
                    encoded_pointer_size(f->personality_encoding);
                as::leb128_unsigned_append(
                    &b, 1u + (f->has_personality ? 1 + personality_size : 0) +
                            (f->has_lsda ? 1 : 0));
                if (f->has_personality) { /* P: its encoding, then the pointer */
                    b.p[b.n++] = f->personality_encoding;
                    ptrs[nptrs].off = b.n;
                    ptrs[nptrs].size = personality_size;
                    ptrs[nptrs].relative =
                        (f->personality_encoding & dwarf::DW_EH_PE_pcrel) != 0;
                    ptrs[nptrs++].v = f->personality;
                    memset(b.p + b.n, 0, personality_size);
                    b.n += personality_size;
                }
                if (f->has_lsda)
                    b.p[b.n++] = f->lsda_encoding; /* L */
                if (coff) { /* R: the encoding of initial_location */
                    b.p[b.n++] = dwarf::DW_EH_PE_absptr;
                } else if (macho) {
                    b.p[b.n++] = dwarf::DW_EH_PE_pcrel;
                } else {
                    b.p[b.n++] = dwarf::DW_EH_PE_pcrel | dwarf::DW_EH_PE_sdata4;
                }
            }
            /* initial_instructions */
            if (!f->is_simple &&
                x86) { /* cfa = rsp + 8, the return address at cfa - 8 */
                b.p[b.n++] = dwarf::DW_CFA_def_cfa;
                as::leb128_unsigned_append(&b, 7);
                as::leb128_unsigned_append(&b, 8);
                b.p[b.n++] = dwarf::DW_CFA_offset | 16;
                as::leb128_unsigned_append(
                    &b, static_cast<uint64_t>(8 / -data_alignment_factor));
            } else if (!f->is_simple) {
                b.p[b.n++] = dwarf::DW_CFA_def_cfa;
                as::leb128_unsigned_append(&b, 31);
                as::leb128_unsigned_append(&b, 0);
            }
            while ((b.n - st) & cie_alignment_mask)
                b.p[b.n++] = dwarf::DW_CFA_nop;
            auto len = static_cast<uint32_t>(b.n - st - 4);
            memcpy(b.p + st, &len, 4);
        }
        fde_cie[i] = cies[ci].off;
        /* the FDE: length, CIE_pointer, initial_location, address_range,
           augmentation_data, instructions */
        size_t st = b.n;
        b.n += 4;
        /* .eh_frame: the distance back to the CIE; .debug_frame: its offset, a fixup */
        auto cie_pointer = static_cast<uint32_t>(b.n - cies[ci].off);
        if (dbg)
            cie_pointer = 0;
        memcpy(b.p + b.n, &cie_pointer, 4);
        b.n += 4;
        size_t pcb = b.n;
        size_t selected = 0;
        if (coff || dbg || macho) {
            selected = 16;
        } else {
            selected = 8;
        }
        memset(b.p + b.n, 0, selected);
        b.n += selected; /* initial_location, address_range: fixups */
        uint32_t lsda_size = 0;
        if (f->has_lsda)
            lsda_size = encoded_pointer_size(f->lsda_encoding);
        if (!dbg)
            as::leb128_unsigned_append(&b, lsda_size);
        if (f->has_lsda) { /* the augmentation data: the LSDA's address */
            ptrs[nptrs].off = b.n;
            ptrs[nptrs].size = lsda_size;
            ptrs[nptrs].relative =
                (f->lsda_encoding & dwarf::DW_EH_PE_pcrel) != 0;
            ptrs[nptrs++].v = f->lsda;
            memset(b.p + b.n, 0, lsda_size);
            b.n += lsda_size;
        }
        int64_t cfa = 0;
        if (x86 && !f->is_simple) {
            cfa = 8;
        } else {
            cfa = 0;
        } /* the CIE's rsp + 8 (MC tracks the CFA offset from it) */
        uint32_t base = f->start;
        for (uint32_t k = f->first_instruction;
             k < f->first_instruction + f->instruction_count; k++) {
            as::CfiInstruction *c = &a->cfi_instructions[k];
            obj::ElfSym *x = obj::elf_symp(o, base),
                        *y = obj::elf_symp(o, c->label);
            uint64_t d = 0;
            if (x->frag == y->frag)
                d = y->value - x->value;
            else if (obj::elf_frag(o, x->frag)->sec ==
                     obj::elf_frag(o, y->frag)
                         ->sec) /* split by .prefalign/alignment */
                d = obj::elf_frag(o, y->frag)->base + y->value -
                    obj::elf_frag(o, x->frag)->base - x->value;
            else {
                as::error_report(a, "CFI across sections is not supported");
                return;
            }
            if (d) {
                if (d < 0x40)
                    b.p[b.n++] =
                        static_cast<uint8_t>(dwarf::DW_CFA_advance_loc | d);
                else if (d <= 0xff) {
                    b.p[b.n++] = dwarf::DW_CFA_advance_loc1;
                    b.p[b.n++] = static_cast<uint8_t>(d);
                } else if (d <= 0xffff) {
                    b.p[b.n++] = dwarf::DW_CFA_advance_loc2;
                    b.p[b.n++] = static_cast<uint8_t>(d);
                    b.p[b.n++] = static_cast<uint8_t>(d >> 8);
                } else {
                    b.p[b.n++] = dwarf::DW_CFA_advance_loc4;
                    auto d4 = static_cast<uint32_t>(d);
                    memcpy(b.p + b.n, &d4, 4);
                    b.n += 4;
                }
                base = c->label;
            }
            switch (c->operation) {
            case as::AsCfiDefCfa:
                b.p[b.n++] = dwarf::DW_CFA_def_cfa;
                as::leb128_unsigned_append(&b, c->register_first);
                cfa = c->offset;
                as::leb128_unsigned_append(&b, static_cast<uint64_t>(cfa));
                break;
            case as::AsCfiDefCfaOffset:
            case as::AsCfiAdjust: {
                if (c->operation == as::AsCfiAdjust) {
                    cfa =
                        static_cast<int64_t>(static_cast<uint64_t>(cfa) +
                                             static_cast<uint64_t>(c->offset));
                } else {
                    cfa = c->offset;
                }
            }
                b.p[b.n++] = dwarf::DW_CFA_def_cfa_offset;
                as::leb128_unsigned_append(&b, static_cast<uint64_t>(cfa));
                break;
            case as::AsCfiDefCfaRegister:
                b.p[b.n++] = dwarf::DW_CFA_def_cfa_register;
                as::leb128_unsigned_append(&b, c->register_first);
                break;
            case as::AsCfiOffset:
            case as::AsCfiRelOffset: {
                int64_t v = c->offset;
                if (c->operation == as::AsCfiRelOffset)
                    v = static_cast<int64_t>(
                        static_cast<uint64_t>(v) -
                        static_cast<uint64_t>(
                            cfa)); /* (wraps on absurd input) */
                v /= data_alignment_factor;
                if (v < 0) {
                    b.p[b.n++] = dwarf::DW_CFA_offset_extended_sf;
                    as::leb128_unsigned_append(&b, c->register_first);
                    as::leb128_signed_append(&b, v);
                } else if (c->register_first < 64) {
                    b.p[b.n++] = static_cast<uint8_t>(dwarf::DW_CFA_offset |
                                                      c->register_first);
                    as::leb128_unsigned_append(&b, static_cast<uint64_t>(v));
                } else {
                    b.p[b.n++] = dwarf::DW_CFA_offset_extended;
                    as::leb128_unsigned_append(&b, c->register_first);
                    as::leb128_unsigned_append(&b, static_cast<uint64_t>(v));
                }
                break;
            }
            case as::AsCfiRestore:
                if (c->register_first < 64)
                    b.p[b.n++] = static_cast<uint8_t>(dwarf::DW_CFA_restore |
                                                      c->register_first);
                else {
                    b.p[b.n++] = dwarf::DW_CFA_restore_extended;
                    as::leb128_unsigned_append(&b, c->register_first);
                }
                break;
            case as::AsCfiUndefined:
                b.p[b.n++] = dwarf::DW_CFA_undefined;
                as::leb128_unsigned_append(&b, c->register_first);
                break;
            case as::AsCfiSame:
                b.p[b.n++] = dwarf::DW_CFA_same_value;
                as::leb128_unsigned_append(&b, c->register_first);
                break;
            case as::AsCfiRegister:
                b.p[b.n++] = dwarf::DW_CFA_register;
                as::leb128_unsigned_append(&b, c->register_first);
                as::leb128_unsigned_append(&b, c->register_second);
                break;
            case as::AsCfiRemember:
                b.p[b.n++] = dwarf::DW_CFA_remember_state;
                break;
            case as::AsCfiRestoreState:
                b.p[b.n++] = dwarf::DW_CFA_restore_state;
                break;
            case as::AsCfiNegateRa:
                b.p[b.n++] = dwarf::DW_CFA_AARCH64_negate_ra_state;
                break;
            case as::AsCfiEscape:
                memcpy(b.p + b.n, c->escape_bytes,
                       static_cast<size_t>(c->offset));
                b.n += static_cast<size_t>(c->offset);
                break;
            }
        }
        while ((b.n - st) & cie_alignment_mask)
            b.p[b.n++] = dwarf::DW_CFA_nop;
        if (oi == a->frame_descriptions.size() - 1)
            while (b.n & 7)
                b.p[b.n++] = 0; /* the section ends 8-aligned (MC) */
        auto len = static_cast<uint32_t>(b.n - st - 4);
        memcpy(b.p + st, &len, 4);
        pcbs[i] = pcb;
    }
    uint64_t at = obj::elf_frag(o, fr)->size;
    uint8_t *q = obj::elf_grow(o, fr, b.n);
    memcpy(q, b.p, b.n);
    if (dbg) {
        /* CIE_pointer: the CIE's offset in this section (a section symbol + addend, as MC); initial_location;
           address_range is a constant */
        uint32_t abs32 = RAarch64Abs32, abs64 = RAarch64Abs64;
        if (x86) {
            abs32 = RX866432;
            abs64 = RX866464;
        }
        for (auto entry : common::vspan(ord, a->frame_descriptions.size())) {
            uint32_t i = entry;
            as::FrameDescription *f = &a->frame_descriptions[i];
            uint32_t cie_label = as::symbol_temporary(a);
            obj::elf_define(o, cie_label, fr, at + fde_cie[i]);
            obj::elf_fixup(o, fr, at + pcbs[i] - 4, q + pcbs[i] - 4, abs32,
                           VCC_LITERAL(as::Value, cie_label, 0, 0));
            obj::elf_fixup(o, fr, at + pcbs[i], q + pcbs[i], abs64,
                           VCC_LITERAL(as::Value, f->start, 0, 0));
            obj::elf_fixup(o, fr, at + pcbs[i] + 8, q + pcbs[i] + 8, abs64,
                           VCC_LITERAL(as::Value, f->end, f->start, 0));
        }
        return;
    }
    if (coff) {
        for (auto entry : common::vspan(ord, a->frame_descriptions.size())) {
            uint32_t i = entry;
            as::FrameDescription *f = &a->frame_descriptions[i];
            obj::elf_fixup(o, fr, at + pcbs[i], q + pcbs[i], RX866464,
                           VCC_LITERAL(as::Value, f->start, 0, 0));
            obj::elf_fixup(o, fr, at + pcbs[i] + 8, q + pcbs[i] + 8, RX866464,
                           VCC_LITERAL(as::Value, f->end, f->start, 0));
        }
        return;
    }
    if (macho) {
        /* a pointer is a difference from the section's start, less its place;
           a relocation names the start, so its symbol is in the symbol table
           (`l`: a linker drops it) */
        constexpr std::string_view start_name = "lvcc_eh_frame";
        uint32_t start = obj::elf_sym(o, start_name.data(),
                                      static_cast<uint32_t>(start_name.size()));
        obj::elf_define(o, start, fr, 0);
        for (uint32_t i = 0; i < a->frame_descriptions.size(); i++) {
            const as::FrameDescription *f = &a->frame_descriptions[i];
            uint64_t place = at + pcbs[i];
            obj::elf_fixup(o, fr, place, q + pcbs[i], RAarch64Abs64,
                           {.add = f->start,
                            .sub = start,
                            .c = -static_cast<int64_t>(place)});
            obj::elf_fixup(o, fr, place + 8, q + pcbs[i] + 8, RAarch64Abs64,
                           {.add = f->end, .sub = f->start, .c = 0});
        }
        for (const auto &ptr : common::vspan(ptrs, nptrs)) {
            uint64_t place = at + ptr.off;
            uint32_t type = RAarch64Gotpcrel32; /* the personality routine */
            as::Value v = ptr.v;
            if (ptr.size == 8) {
                type = RAarch64Abs64;
                v.sub = start;
                v.c -= static_cast<int64_t>(place);
            }
            obj::elf_fixup(o, fr, place, q + ptr.off, type, v);
        }
        return;
    }
    /* the fixups in the order of their places (ld.bfd reads .rela.eh_frame that way): the FDEs' and the
	   personality and LSDA pointers' */
    {
        uint32_t nfix = 2 * a->frame_descriptions.size() + nptrs, n = 0;
        struct {
            size_t off;
            uint32_t type;
            as::Value v;
        } *fix = static_cast<decltype(fix)>(common::region_push(
              &a->definitions, sizeof *fix * (nfix + 1), 8)),
          t{};

        for (uint32_t i = 0; i < a->frame_descriptions.size(); i++) {
            as::FrameDescription *f = &a->frame_descriptions[i];
            fix[n].off = pcbs[i],
            fix[n].type = x86 ? static_cast<uint32_t>(RX8664Pc32)
                              : static_cast<uint32_t>(RAarch64Prel32),
            fix[n++].v = VCC_LITERAL(as::Value, f->start, 0, 0);
            fix[n].off = pcbs[i] + 4,
            fix[n].type = x86 ? static_cast<uint32_t>(RX866432)
                              : static_cast<uint32_t>(RAarch64Abs32),
            fix[n++].v = VCC_LITERAL(as::Value, f->end, f->start, 0);
        }
        for (const auto &ptr : common::vspan(ptrs, nptrs))
            fix[n].off = ptr.off,
            fix[n].type = pointer_relocation(x86, ptr.size, ptr.relative),
            fix[n++].v = ptr.v;
        for (uint32_t i = 1; i < n; i++) {
            uint32_t k = i;
            t = fix[i];
            while (k > 0 && fix[k - 1].off > t.off) {
                fix[k] = fix[k - 1];
                k--;
            }
            fix[k] = t;
        }
        for (const auto &entry : common::vspan(fix, n))
            obj::elf_fixup(o, fr, at + entry.off, q + entry.off, entry.type,
                           entry.v);
    }
}

} // namespace as

} // extern "C++"
