/* dwarf-line-table.c: the DWARF line table: .file N and .loc directives and the .debug_line (and
 * .debug_line_str) sections they produce, MC's MCDwarfLineTable, DWARF version 5 or 4 (a->dwarf_version:
 * MinGW's default is 4, Linux's 5; a .file 0 selects 5).  Version 4 has no file 0: the directories are MC's
 * list of the others (1-based) and the strings are in the table itself.
 *
 * A .loc does not emit anything: it sets a pending row, which the statement loop turns into a row
 * (as_dwarf_row_emit) at the position of the next instruction.  The section is encoded once, from
 * as_end (as_dwarf_line_finish) after relaxation, because row addresses are frag offsets.  File 0 is the root file; when the source has no
 * explicit .file 0 the first .file's entry stands in, as MC does.  The output must stay byte for byte
 * equal to clang's: src/scripts/vcc-dwarf.py compares the rows.
 *
 * -g on an assembler source without .file N (MC's GenDwarfForAssembly, as_gen_dwarf_*): the main file
 * is file 1 (DWARF 5: the root, with the MD5 of the source), each instruction in one of its sections
 * gets a row (the line of the outermost statement, a cpp line marker's file and line when one was
 * seen), each non-temporary label there a DW_TAG_label, and the end adds .debug_info, .debug_abbrev,
 * .debug_aranges and (several sections, DWARF 3 and later) .debug_ranges or .debug_rnglists.  Its
 * sections are .text and, on ELF, every allocated executable one named by .section.
 *
 * DWARF5 https://dwarfstd.org/doc/DWARF5.pdf: 6.2.4 the line number program header, 6.2.5 the
 * program (standard opcodes 6.2.5.2, extended 6.2.5.3, special 6.2.5.1), 7.22 the encodings.
 * The names (dwarf::DW_*, the header's fields) are the specification's. */
#include <array>
#include "port/fd.h"
#include "common/literal.h"
#include "common/dwarf.h"
#include "as-internal.h"
#include "common/span.h"

namespace as
{

/* ---------------------------------------------------------------- DWARF lines */

static int dwarf_number_parse(as::Context *a, const char **pp, const char *e,
                              uint64_t *v)
{
    const char *p = as::whitespace_skip(*pp, e);
    if (p >= e || !as::char_is_digit(static_cast<unsigned char>(*p)))
        return as::error_report(a, "expected an integer");
    uint64_t x = 0;
    if (p + 1 < e && p[0] == '0' && (p[1] | 0x20) == 'x') {
        p += 2;
        while (p < e && as::char_is_hex_digit(static_cast<unsigned char>(*p))) {
            x = x * 16 +
                static_cast<uint64_t>(
                    as::char_is_digit(static_cast<unsigned char>(*p))
                        ? *p - '0'
                        : as::char_to_lower(static_cast<unsigned char>(*p)) -
                              'a' + 10);
            p++;
        }
    } else
        while (p < e && as::char_is_digit(static_cast<unsigned char>(*p)))
            x = x * 10 + static_cast<uint64_t>(*p++ - '0');
    *pp = p;
    *v = x;
    return 0;
}

/* DWARF5 6.2.4: the header's include directories */
static uint32_t dwarf_directory_find_from(as::Context *a, as::Text d,
                                          uint32_t from)
{
    for (uint32_t i = from; i < a->dwarf_directory_count; i++)
        if (a->dwarf_directories[i].length == d.length &&
            !memcmp(a->dwarf_directories[i].text, d.text, d.length))
            return i;
    if (a->dwarf_directory_count == a->dwarf_directory_capacity) {
        uint32_t nc;
        if (a->dwarf_directory_capacity) {
            nc = a->dwarf_directory_capacity * 2;
        } else {
            nc = 16;
        }
        auto *t = static_cast<as::Text *>(
            as::region_alloc(&a->definitions, sizeof(as::Text) * nc));
        if (a->dwarf_directory_count)
            memcpy(t, a->dwarf_directories,
                   sizeof *t * a->dwarf_directory_count);
        a->dwarf_directories = t;
        a->dwarf_directory_capacity = nc;
    }
    a->dwarf_directories[a->dwarf_directory_count] = d;
    return a->dwarf_directory_count++;
}

static uint32_t dwarf_directory_find(as::Context *a, as::Text d)
{
    return as::dwarf_directory_find_from(a, d, 0);
}

/* .file N ["dir"] "name" [md5 0x...]
   DWARF5 6.2.4: an entry of the header's file_names (the .file directive) */
VPRIV int directive_file(as::Context *a, const char *p, const char *e)
{
    uint64_t n;
    if (as::dwarf_number_parse(a, &p, e, &n))
        return -1;
    if (n > 100000)
        return as::error_report(a, "file number too large");
    if (a->gen_dwarf) { /* MC: the source's own debug information; its implicit file table goes (the rows stay) */
        a->gen_dwarf = 0;
        a->dwarf_file_count = a->dwarf_directory_count = 0;
    }
    char *b1 = static_cast<char *>(
             as::region_alloc(&a->definitions, static_cast<size_t>(e - p) + 1)),
         *b2 = static_cast<char *>(
             as::region_alloc(&a->definitions, static_cast<size_t>(e - p) + 1));
    size_t l1, l2 = 0;
    if (as::string_parse(a, &p, e, b1, &l1))
        return -1;
    b1[l1] = 0;
    p = as::whitespace_skip(p, e);
    int two = p < e && *p == '"';
    if (two) {
        if (as::string_parse(a, &p, e, b2, &l2))
            return -1;
        b2[l2] = 0;
    }
    as::Text dir = two ? VCC_LITERAL(as::Text, b1, (uint32_t)l1)
                       : VCC_LITERAL(as::Text, "", 0),
             name = two ? VCC_LITERAL(as::Text, b2, (uint32_t)l2)
                        : VCC_LITERAL(as::Text, b1, (uint32_t)l1);
    std::array<uint8_t, 16> md5;
    int hasmd5 = 0;
    for (;;) {
        p = as::whitespace_skip(p, e);
        if (p >= e)
            break;
        as::Text w = as::text_first_word(p, e);
        if (w.length == 3 && !memcmp(w.text, "md5", 3)) {
            p = as::whitespace_skip(w.text + 3, e);
            if (p + 2 > e || p[0] != '0' || (p[1] | 0x20) != 'x')
                return as::error_report(
                    a, "MD5 checksum specified, but no file number");
            p += 2;
            const char *s = p;
            while (p < e &&
                   as::char_is_hex_digit(static_cast<unsigned char>(*p)))
                p++;
            if (p - s != 32)
                return as::error_report(a, "invalid MD5 checksum specified");
            for (int i = 0; i < 16; i++) {
                int h;
                if (as::char_is_digit(static_cast<unsigned char>(s[2 * i]))) {
                    h = s[2 * i] - '0';
                } else {
                    h = as::char_to_lower(
                            static_cast<unsigned char>(s[2 * i])) -
                        'a' + 10;
                }
                int l;
                if (as::char_is_digit(
                        static_cast<unsigned char>(s[2 * i + 1]))) {
                    l = s[2 * i + 1] - '0';
                } else {
                    l = as::char_to_lower(
                            static_cast<unsigned char>(s[2 * i + 1])) -
                        'a' + 10;
                }
                md5[static_cast<size_t>(i)] = static_cast<uint8_t>(h << 4 | l);
            }
            hasmd5 = 1;
        } else
            return as::error_report(a, "unexpected token in '.file' directive");
    }
    if (n == 0 && a->dwarf_version < 5)
        a->dwarf_version = 5; /* (MC: .file 0 is DWARF 5's) */
    int v5 = a->dwarf_version >= 5;
    /* MC: a file named as the root file (file 0) is the root: N stays unassigned */
    if (v5 && n && a->dwarf_file_count && a->dwarf_files[0].is_set && !hasmd5 &&
        !a->dwarf_files[0].has_md5 &&
        name.length == a->dwarf_files[0].name.length &&
        !memcmp(name.text, a->dwarf_files[0].name.text, name.length))
        return 0;
    if (n >= a->dwarf_file_capacity) {
        uint32_t nc;
        if (a->dwarf_file_capacity) {
            nc = a->dwarf_file_capacity;
        } else {
            nc = 16;
        }
        while (nc <= n)
            nc *= 2;
        auto *t = static_cast<as::DwarfFile *>(
            as::region_alloc(&a->definitions, sizeof(as::DwarfFile) * nc));
        memset(t, 0, sizeof *t * nc);
        if (a->dwarf_file_count)
            memcpy(t, a->dwarf_files, sizeof *t * a->dwarf_file_count);
        a->dwarf_files = t;
        a->dwarf_file_capacity = nc;
    }
    if (n >= a->dwarf_file_count)
        a->dwarf_file_count = static_cast<uint32_t>(n) + 1;
    as::DwarfFile *f = &a->dwarf_files[n];
    int split = 0;
    /* below version 5 with -g (cc1as -debug-info-kind): MC's line table knows the compilation
	   directory, and a file in it is named without it, then split */
    if (!v5 && n && two && a->debug_directory &&
        dir.length == strlen(a->debug_directory) &&
        !memcmp(dir.text, a->debug_directory, dir.length))
        two = 0, dir = VCC_LITERAL(as::Text, "", 0);
    if (!two &&
        n) { /* "sub/y.h": directory "sub", name "y.h" (MC's tryGetFile) */
        const char *sl = nullptr;
        for (uint32_t i = 0; i < name.length; i++)
            if (name.text[i] == '/')
                sl = name.text + i;
        if (sl && sl + 1 < name.text + name.length && (sl > name.text || !v5)) {
            dir = VCC_LITERAL(as::Text, name.text,
                              sl > name.text ? (uint32_t)(sl - name.text)
                                             : 1); /* ("/x.h": "/") */
            name = VCC_LITERAL(as::Text, sl + 1,
                               (uint32_t)(name.text + name.length - sl - 1));
            split = 1;
        }
    }
    if (!a->dwarf_directory_count) { /* directory 0: the root file's, else the compilation directory */
        as::Text d = dir;
        if (n) {
            /* the compilation directory the job was given, else the process's */
            if (a->debug_directory) {
                d = VCC_LITERAL(as::Text, a->debug_directory,
                                (uint32_t)strlen(a->debug_directory));
            } else {
                char *cwd = static_cast<char *>(
                    as::region_alloc(&a->definitions, 4096));
                if (!port::path_current_directory(cwd, 4096))
                    cwd[0] = 0;
                d = VCC_LITERAL(as::Text, cwd, (uint32_t)strlen(cwd));
            }
        }
        as::dwarf_directory_find(a, d);
    }
    if (n == 0)
        a->dwarf_directories[0] = dir;
    f->name = name;
    f->is_set = 1;
    f->has_md5 = static_cast<uint8_t>(hasmd5);
    if (hasmd5)
        memcpy(f->md5, md5.data(), 16);
    /* (a directory split from the name goes in MC's list of the others: never entry 0) */
    /* (version 4: the compilation directory is no entry of MC's list, a directory equal to it gets one) */
    if (n == 0 || !dir.length) {
        f->directory = 0;
    } else if ((split && a->object->machine == obj::EmX8664) || !v5) {
        f->directory = as::dwarf_directory_find_from(a, dir, 1);
    } else {
        f->directory = as::dwarf_directory_find(a, dir);
    }
    if (!two && n && f->directory == 0 && dir.length)
        f->directory = as::dwarf_directory_find(a, dir);
    a->dwarf_table_is_due = 1;
    return 0;
}

/* .loc file line [col] [basic_block|prologue_end|epilogue_begin|is_stmt N|isa
   N|discriminator N|view V]
   DWARF5 6.2.2: the state machine registers .loc sets (line, column, is_stmt, isa,
   discriminator, ...) */
VPRIV int directive_loc(as::Context *a, const char *p, const char *e)
{
    uint64_t fi, ln, col = 0;
    if (as::dwarf_number_parse(a, &p, e, &fi))
        return -1;
    if (fi >= a->dwarf_file_count || !a->dwarf_files[fi].is_set)
        return as::error_report(a,
                                "unassigned file number in '.loc' directive");
    if (as::dwarf_number_parse(a, &p, e, &ln))
        return -1;
    p = as::whitespace_skip(p, e);
    if (p < e && as::char_is_digit(static_cast<unsigned char>(*p)) &&
        as::dwarf_number_parse(a, &p, e, &col))
        return -1;
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    as::DwarfRow *l = &a->dwarf_row_pending;
    l->file = static_cast<uint32_t>(fi);
    l->line = static_cast<uint32_t>(ln);
    l->column = static_cast<uint32_t>(col);
    l->flags &= 1;
    l->isa = 0;
    l->discriminator = 0;
    for (;;) {
        p = as::whitespace_skip(p, e);
        if (p >= e)
            break;
        as::Text w = as::text_first_word(p, e);
        p = w.text + w.length;
        uint64_t v;
#define AS_DWARF_DIRECTIVE_IS(lit)                                             \
    (w.length == sizeof lit - 1 && !memcmp(w.text, lit, w.length))
        if (AS_DWARF_DIRECTIVE_IS("basic_block"))
            l->flags |= 2;
        else if (AS_DWARF_DIRECTIVE_IS("prologue_end"))
            l->flags |= 4;
        else if (AS_DWARF_DIRECTIVE_IS("epilogue_begin"))
            l->flags |= 8;
        else if (AS_DWARF_DIRECTIVE_IS("is_stmt")) {
            if (as::dwarf_number_parse(a, &p, e, &v))
                return -1;
            if (v > 1)
                return as::error_report(a, "is_stmt value not 0 or 1");
            l->flags = static_cast<uint8_t>((l->flags & ~1) | v);
        } else if (AS_DWARF_DIRECTIVE_IS("isa")) {
            if (as::dwarf_number_parse(a, &p, e, &v))
                return -1;
            l->isa = static_cast<uint32_t>(v);
        } else if (AS_DWARF_DIRECTIVE_IS("discriminator")) {
            if (as::dwarf_number_parse(a, &p, e, &v))
                return -1;
            l->discriminator = static_cast<uint32_t>(v);
        } else if (AS_DWARF_DIRECTIVE_IS("view")) {
            p = as::whitespace_skip(p, e);
            while (p < e && *p != ' ' && *p != '\t')
                p++;
        } else
            return as::error_report(
                a, "unknown sub-directive in '.loc' directive");
#undef LW
    }
    a->dwarf_row_is_pending = 1;
    return 0;
}

/* the pending .loc becomes a row at the current position
   DWARF5 6.2.2: a row of the line number table */
static as::DwarfRow *dwarf_line_row_new(as::Context *a)
{
    if (a->dwarf_row_count == a->dwarf_row_capacity) {
        uint32_t nc;
        if (a->dwarf_row_capacity) {
            nc = a->dwarf_row_capacity * 2;
        } else {
            nc = 256;
        }
        auto *t = static_cast<as::DwarfRow *>(
            as::region_alloc(&a->definitions, sizeof(as::DwarfRow) * nc));
        if (a->dwarf_row_count)
            memcpy(t, a->dwarf_rows, sizeof *t * a->dwarf_row_count);
        a->dwarf_rows = t;
        a->dwarf_row_capacity = nc;
    }
    return &a->dwarf_rows[a->dwarf_row_count++];
}

/* DWARF5 6.2.5: append a row at the current address */
VPRIV void dwarf_line_row_append(as::Context *a)
{
    a->dwarf_row_is_pending = 0;
    as::DwarfRow *l = as::dwarf_line_row_new(a);
    *l = a->dwarf_row_pending;
    l->fragment = a->fragment_current;
    l->offset = obj::elf_frag(a->object, a->fragment_current)->size;
}

/* MCDwarfLineAddr::encode: advance the state machine by ld lines and ad bytes and append a row
   (DWARF5 6.2.5.1 special opcodes), or end the sequence */
/* the header's parameters (DWARF5 6.2.4) */
static constexpr int line_base = -5;
static constexpr int line_range = 14;
static constexpr int opcode_base = 13;

/* DWARF5 6.2.5: the line number program's instructions */
static void dwarf_line_address_advance_encode(as::ByteSpan *b,
                                              int64_t line_increment,
                                              uint64_t address_advance,
                                              int end_sequence)
{
    /* the address advance of special opcode 255, DW_LNS_const_add_pc's */
    constexpr uint64_t const_add_pc = (255 - opcode_base) / line_range;
    if (end_sequence) {
        if (address_advance == const_add_pc)
            b->p[b->n++] = dwarf::DW_LNS_const_add_pc;
        else if (address_advance) {
            b->p[b->n++] = dwarf::DW_LNS_advance_pc;
            as::leb128_unsigned_append(b, address_advance);
        }
        b->p[b->n++] = 0; /* an extended opcode, of length 1 */
        b->p[b->n++] = 1;
        b->p[b->n++] = dwarf::DW_LNE_end_sequence;
        return;
    }
    int copy = 0;
    auto opcode = static_cast<uint64_t>(line_increment - line_base);
    if (opcode >= line_range) {
        b->p[b->n++] = dwarf::DW_LNS_advance_line;
        as::leb128_signed_append(b, line_increment);
        line_increment = 0;
        opcode = static_cast<uint64_t>(-line_base);
        copy = 1;
    }
    if (!line_increment && !address_advance) {
        b->p[b->n++] = dwarf::DW_LNS_copy;
        return;
    }
    opcode += opcode_base;
    if (address_advance < 256 + const_add_pc) {
        uint64_t special = opcode + address_advance * line_range;
        if (special <= 255) {
            b->p[b->n++] = static_cast<uint8_t>(special);
            return;
        }
        special = opcode + (address_advance - const_add_pc) * line_range;
        if (special <= 255) {
            b->p[b->n++] = dwarf::DW_LNS_const_add_pc;
            b->p[b->n++] = static_cast<uint8_t>(special);
            return;
        }
    }
    b->p[b->n++] = dwarf::DW_LNS_advance_pc;
    as::leb128_unsigned_append(b, address_advance);
    if (copy)
        b->p[b->n++] = dwarf::DW_LNS_copy;
    else
        b->p[b->n++] = static_cast<uint8_t>(opcode);
}

/* DWARF5 7.5.5: an offset into .debug_line_str (DW_FORM_line_strp) */
static uint32_t dwarf_line_str_add(obj::ElfObj *o, uint32_t ls, as::Text s)
{
    /* .debug_line_str: deduplicated, in order of first use */
    obj::ElfFrag *f = obj::elf_frag(o, ls);
    uint32_t off = 0;
    for (obj::ElfChunk *c = f->head; c; c = c->next) {
        for (uint32_t i = 0; i < c->used;) {
            size_t k = strlen(
                reinterpret_cast<const char *>(obj::elf_chunk_data(c)) + i);
            if (k == s.length &&
                !memcmp(obj::elf_chunk_data(c) + i, s.text, s.length))
                return off + i;
            i += static_cast<uint32_t>(k) + 1;
        }
        off += c->used;
    }
    off = static_cast<uint32_t>(f->size);
    uint8_t *q = obj::elf_grow(o, ls, s.length + 1);
    memcpy(q, s.text, s.length);
    q[s.length] = 0;
    return off;
}

/* DWARF5 6.2.4, the header, then 6.2.5, one sequence per section ending in DW_LNE_end_sequence */
VPRIV void dwarf_line_program_finish(as::Context *a)
{
    obj::ElfObj *o = a->object;
    int v5 = a->dwarf_version >= 5, coff = o->format == obj::ObjCoff;
    if (a->dwarf_row_is_pending)
        a->dwarf_row_is_pending = 0;
    if (v5 && (!a->dwarf_file_count || !a->dwarf_files[0].is_set)) {
        if (a->dwarf_file_count > 1 &&
            a->dwarf_files[1].is_set) { /* no root file: file 1 is (MC) */
            if (!a->dwarf_file_count)
                a->dwarf_file_count = 1;
            a->dwarf_files[0] = a->dwarf_files[1];
            a->dwarf_files[0].directory = 0;
        } else {
            as::error_report(a, "no root file for the line table");
            return;
        }
    }
    for (uint32_t i = 1; i < a->dwarf_file_count; i++)
        if (!a->dwarf_files[i].is_set) {
            std::array<char, 64> m;
            snprintf(m.data(), sizeof m,
                     "unassigned file number: %u for .file directives", i);
            as::error_report(a, "%s", m.data());
            return;
        }
    /* (COFF: MC's "dr" sections, 1-aligned) */
    enum {
        CoffDebug = obj::CoffScnInitData | obj::CoffScnRead |
        obj::CoffScnDiscardable
    };
    int declared = coff && obj::elf_find_section(o, ".debug_line", 11, 0);
    uint32_t sec;
    if (coff) {
        sec = obj::coff_section(o, ".debug_line", 11, CoffDebug, 0, 0);
    } else {
        sec = obj::elf_section(o, ".debug_line", 11, obj::ShtProgbits, 0, 0, 0);
    }
    if (coff && !declared)
        obj::coff_section_late(
            o, sec); /* (MC creates it after .pdata and .llvm_addrsig) */
    obj::elf_data(o, sec);
    uint32_t ls = 0;
    if (v5) {
        int str_declared =
            coff && obj::elf_find_section(o, ".debug_line_str", 15, 0);
        if (coff) {
            ls = obj::coff_section(o, ".debug_line_str", 15, CoffDebug, 0, 0);
        } else {
            ls = obj::elf_section(o, ".debug_line_str", 15, obj::ShtProgbits,
                                  obj::ShfMerge | obj::ShfStrings, 1, 0);
        }
        if (coff && !str_declared)
            obj::coff_section_late(o, ls);
        obj::elf_data(o, ls);
    }
    int md5 = v5;
    for (const auto &dwarf_file :
         common::vspan(a->dwarf_files, a->dwarf_file_count))
        if (dwarf_file.is_set && !dwarf_file.has_md5)
            md5 = 0;
    size_t cap = 256 +
                 32 * static_cast<size_t>(a->dwarf_file_count +
                                          a->dwarf_directory_count) +
                 48 * static_cast<size_t>(a->dwarf_row_count);
    if (!v5) { /* the strings are in the table */
        for (uint32_t i = 1; i < a->dwarf_directory_count; i++)
            cap += a->dwarf_directories[i].length;
        for (uint32_t i = 1; i < a->dwarf_file_count; i++)
            cap += a->dwarf_files[i].name.length;
    }
    as::ByteSpan b = {
        .p = static_cast<uint8_t *>(as::region_alloc(&a->definitions, cap)),
        .n = 0};
    auto *sfix = static_cast<uint32_t *>(as::region_alloc(
        &a->definitions,
        sizeof(uint32_t) * 2 *
            (a->dwarf_file_count + a->dwarf_directory_count + 1)));
    uint32_t nsfix = 0;
    /* DWARF5 6.2.4: unit_length (patched below), version */
    b.n = 4;
    b.p[b.n++] = static_cast<uint8_t>(a->dwarf_version);
    b.p[b.n++] = 0;
    if (v5) {
        b.p[b.n++] = 8;
        b.p[b.n++] = 0;
    } /* address_size, segment_selector_size */
    size_t header_length_at = b.n;
    b.n += 4;
    static constexpr uint8_t parameters[] = {
        1, /* minimum_instruction_length */
        1, /* maximum_operations_per_instruction */
        1, /* default_is_stmt */
        static_cast<uint8_t>(line_base), line_range, opcode_base,
        /* standard_opcode_lengths, DW_LNS_copy to DW_LNS_set_isa */
        0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1};
    memcpy(b.p + b.n, parameters, sizeof parameters);
    b.n += sizeof parameters;
    if (a->dwarf_version < 4) {
        memmove(b.p + b.n - sizeof parameters + 1,
                b.p + b.n - sizeof parameters + 2, sizeof parameters - 2);
        b.n--;
    } /* (no maximum_operations_per_instruction) */
    if (!v5) { /* MC's emitV2FileDirTables: the directories but the compilation one, the files from 1 */
        for (uint32_t i = 1; i < a->dwarf_directory_count; i++) {
            memcpy(b.p + b.n, a->dwarf_directories[i].text,
                   a->dwarf_directories[i].length);
            b.n += a->dwarf_directories[i].length;
            b.p[b.n++] = 0;
        }
        b.p[b.n++] = 0;
        for (uint32_t i = 1; i < a->dwarf_file_count; i++) {
            as::DwarfFile *f = &a->dwarf_files[i];
            memcpy(b.p + b.n, f->name.text, f->name.length);
            b.n += f->name.length;
            b.p[b.n++] = 0;
            as::leb128_unsigned_append(&b, f->directory);
            b.p[b.n++] = 0;
            b.p[b.n++] = 0; /* modification time, length */
        }
        b.p[b.n++] = 0;
        goto program;
    }
    /* directory_entry_format_count, directory_entry_format, directories_count */
    b.p[b.n++] = 1;
    b.p[b.n++] = dwarf::DW_LNCT_path;
    b.p[b.n++] = dwarf::DW_FORM_line_strp;
    as::leb128_unsigned_append(&b, a->dwarf_directory_count);
    for (const auto &dwarf_directory :
         common::vspan(a->dwarf_directories, a->dwarf_directory_count)) {
        sfix[2 * nsfix] = static_cast<uint32_t>(b.n);
        sfix[2 * nsfix + 1] = as::dwarf_line_str_add(o, ls, dwarf_directory);
        nsfix++;
        memset(b.p + b.n, 0, 4);
        b.n += 4;
    }
    /* file_name_entry_format_count, file_name_entry_format */
    b.p[b.n++] = static_cast<uint8_t>(2 + md5);
    b.p[b.n++] = dwarf::DW_LNCT_path;
    b.p[b.n++] = dwarf::DW_FORM_line_strp;
    b.p[b.n++] = dwarf::DW_LNCT_directory_index;
    b.p[b.n++] = dwarf::DW_FORM_udata;
    if (md5) {
        b.p[b.n++] = dwarf::DW_LNCT_MD5;
        b.p[b.n++] = dwarf::DW_FORM_data16;
    }
    as::leb128_unsigned_append(&b, a->dwarf_file_count);
    for (auto &dwarf_file :
         common::vspan(a->dwarf_files, a->dwarf_file_count)) {
        as::DwarfFile *f = &dwarf_file;
        sfix[2 * nsfix] = static_cast<uint32_t>(b.n);
        sfix[2 * nsfix + 1] = as::dwarf_line_str_add(o, ls, f->name);
        nsfix++;
        memset(b.p + b.n, 0, 4);
        b.n += 4;
        as::leb128_unsigned_append(&b, f->directory);
        if (md5) {
            memcpy(b.p + b.n, f->md5, 16);
            b.n += 16;
        }
    }
program:;
    auto header_length = static_cast<uint32_t>(b.n - header_length_at - 4);
    memcpy(b.p + header_length_at, &header_length, 4);
    /* 6.2.5: the program; sequences: one per section, in order of first row.  A register is
       set only when it changes; discriminator returns to 0 after every row (6.2.5.1) */
    as::fragment_offsets_cache(o);
    auto *afix = static_cast<uint32_t *>(as::region_alloc(
        &a->definitions, sizeof(uint32_t) * 2 * (a->dwarf_row_count + 1)));
    uint32_t nafix = 0;
    auto *done = static_cast<uint8_t *>(
        as::region_alloc(&a->definitions, a->dwarf_row_count + 1));
    memset(done, 0, a->dwarf_row_count + 1);
    for (uint32_t s = 0; s < a->dwarf_row_count; s++) {
        if (done[s])
            continue;
        uint32_t sc = obj::elf_frag(o, a->dwarf_rows[s].fragment)->sec;
        uint32_t file = 1, line = 1, col = 0, disc = 0, isa = 0, flags = 1;
        uint64_t last = 0;
        int first = 1;
        for (uint32_t i = s; i < a->dwarf_row_count; i++) {
            as::DwarfRow *l = &a->dwarf_rows[i];
            if (obj::elf_frag(o, l->fragment)->sec != sc)
                continue;
            uint64_t at = obj::elf_frag(o, l->fragment)->base + l->offset;
            done[i] = 1;
            if (b.n + 64 > cap) {
                as::error_report(a, "line table overflow");
                return;
            }
            int64_t ld = static_cast<int64_t>(l->line) - line;
            if (file != l->file) {
                file = l->file;
                b.p[b.n++] = dwarf::DW_LNS_set_file;
                as::leb128_unsigned_append(&b, file);
            }
            if (col != l->column) {
                col = l->column;
                b.p[b.n++] = dwarf::DW_LNS_set_column;
                as::leb128_unsigned_append(&b, col);
            }
            if (disc != l->discriminator) {
                disc = l->discriminator;
                as::ByteSpan t = {.p = b.p + b.n + 2, .n = 0};
                as::leb128_unsigned_append(&t, disc);
                b.p[b.n++] = 0;
                b.p[b.n++] = static_cast<uint8_t>(t.n + 1);
                memmove(b.p + b.n + 1, b.p + b.n, t.n);
                b.p[b.n] = dwarf::DW_LNE_set_discriminator;
                b.n += t.n + 1;
            }
            if (isa != l->isa) {
                isa = l->isa;
                b.p[b.n++] = dwarf::DW_LNS_set_isa;
                as::leb128_unsigned_append(&b, isa);
            }
            if ((l->flags ^ flags) & 1) {
                flags = l->flags;
                b.p[b.n++] = dwarf::DW_LNS_negate_stmt;
            }
            if (l->flags & 2)
                b.p[b.n++] = dwarf::DW_LNS_set_basic_block;
            if (l->flags & 4)
                b.p[b.n++] = dwarf::DW_LNS_set_prologue_end;
            if (l->flags & 8)
                b.p[b.n++] = dwarf::DW_LNS_set_epilogue_begin;
            if (first) {
                b.p[b.n++] = 0; /* an extended opcode, of length 9 */
                b.p[b.n++] = 9;
                b.p[b.n++] = dwarf::DW_LNE_set_address;
                afix[2 * nafix] = static_cast<uint32_t>(b.n);
                afix[2 * nafix + 1] = i;
                nafix++;
                memset(b.p + b.n, 0, 8);
                b.n += 8;
                as::dwarf_line_address_advance_encode(&b, ld, 0, 0);
                first = 0;
            } else
                as::dwarf_line_address_advance_encode(&b, ld, at - last, 0);
            disc = 0;
            line = l->line;
            last = at;
        }
        uint64_t send = 0;
        for (uint32_t f = sc; f; f = obj::elf_frag(o, f)->next)
            send += obj::elf_frag(o, f)->size;
        as::dwarf_line_address_advance_encode(&b, 0, send - last, 1);
    }
    auto len = static_cast<uint32_t>(b.n - 4);
    memcpy(b.p, &len, 4);
    uint64_t at = obj::elf_frag(o, sec)->size;
    uint8_t *q = obj::elf_grow(o, sec, b.n);
    memcpy(q, b.p, b.n);
    uint32_t lsym;
    if (v5) {
        lsym = obj::elf_sec(o, obj::elf_frag(o, ls)->sec)->sym;
    } else {
        lsym = 0;
    }
    for (uint32_t i = 0; i < nsfix;
         i++) /* (COFF: section-relative, MC's emitCOFFSecRel32) */
        obj::elf_fixup(
            o, sec, at + sfix[2 * i], q + sfix[2 * i],
            coff ? static_cast<uint32_t>(RVccCoffSecrel32)
            : o->machine == obj::EmX8664 ? static_cast<uint32_t>(RX866432)
                                         : static_cast<uint32_t>(RAarch64Abs32),
            VCC_LITERAL(as::Value, lsym, 0, (int64_t)sfix[2 * i + 1]));
    for (uint32_t i = 0; i < nafix; i++) {
        as::DwarfRow *l = &a->dwarf_rows[afix[2 * i + 1]];
        uint32_t y = obj::elf_sym_anon(o, ".Ltmp", 5);
        obj::elf_symp(o, y)->flags |= obj::EsymTemp;
        obj::elf_define(o, y, l->fragment, l->offset);
        uint32_t type;
        if (o->machine == obj::EmX8664) {
            type = RX866464;
        } else {
            type = RAarch64Abs64;
        }
        obj::elf_fixup(o, sec, at + afix[2 * i], q + afix[2 * i], type,
                       VCC_LITERAL(as::Value, y, 0, 0));
    }
}

/* ---------------------------------------------------------------- -g on assembler sources */

/* RFC 1321's MD5: the root file's checksum in a DWARF 5 line table (cc1as hashes its input) */
static void md5(const uint8_t *msg, size_t len, uint8_t out[16])
{
    static std::array<const uint32_t, 64> K = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a,
        0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
        0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340,
        0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8,
        0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
        0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
        0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92,
        0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
        0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static std::array<const uint8_t, 16> R = {7, 12, 17, 22, 5, 9,  14, 20,
                                              4, 11, 16, 23, 6, 10, 15, 21};
    std::array<uint32_t, 4> h = {0x67452301, 0xefcdab89, 0x98badcfe,
                                 0x10325476};
    for (size_t off = 0;; off += 64) {
        std::array<uint8_t, 64> blk;
        std::array<uint32_t, 16> w;
        int last = off + 64 >= len + 9;
        for (int i = 0; i < 64; i++) {
            size_t k = off + static_cast<size_t>(i);
            if (k < len) {
                blk[static_cast<size_t>(i)] = msg[k];
            } else if (k == len) {
                blk[static_cast<size_t>(i)] = 0x80;
            } else {
                blk[static_cast<size_t>(i)] = 0;
            }
        }
        if (last) /* the last block: the length in bits */
            for (int i = 0; i < 8; i++)
                blk[static_cast<size_t>(56 + i)] = static_cast<uint8_t>(
                    (static_cast<uint64_t>(len) * 8) >> (8 * i));
        for (int i = 0; i < 16; i++)
            w[static_cast<size_t>(i)] =
                static_cast<uint32_t>(blk[static_cast<size_t>(4 * i)]) |
                static_cast<uint32_t>(blk[static_cast<size_t>(4 * i + 1)])
                    << 8 |
                static_cast<uint32_t>(blk[static_cast<size_t>(4 * i + 2)])
                    << 16 |
                static_cast<uint32_t>(blk[static_cast<size_t>(4 * i + 3)])
                    << 24;
        uint32_t A = h[0], B = h[1], C = h[2], D = h[3];
        for (int i = 0; i < 64; i++) {
            uint32_t F, g;
            if (i < 16)
                F = (B & C) | (~B & D), g = static_cast<uint32_t>(i);
            else if (i < 32)
                F = (D & B) | (~D & C),
                g = static_cast<uint32_t>(5 * i + 1) & 15;
            else if (i < 48)
                F = B ^ C ^ D, g = static_cast<uint32_t>(3 * i + 5) & 15;
            else
                F = C ^ (B | ~D), g = static_cast<uint32_t>(7 * i) & 15;
            F += A + K[static_cast<size_t>(i)] + w[g];
            A = D;
            D = C;
            C = B;
            uint8_t r = R[static_cast<size_t>((i >> 4) * 4 + (i & 3))];
            B += F << r | F >> (32 - r);
        }
        h[0] += A;
        h[1] += B;
        h[2] += C;
        h[3] += D;
        if (last)
            break;
    }
    for (int i = 0; i < 16; i++)
        out[i] = static_cast<uint8_t>(h[static_cast<size_t>(i / 4)] >>
                                      (8 * (i % 4)));
}

/* `.file N ["dir"] "name" [md5 0x...]` as the source would have written it, for the generated table */
static void gen_file_register(as::Context *a, uint32_t n, const char *dir,
                              const char *name, const uint8_t *md5)
{
    size_t dl = dir ? strlen(dir) : 0, nl = strlen(name);
    char *t = static_cast<char *>(
             as::region_alloc(&a->definitions, 2 * (dl + nl) + 96)),
         *q = t;
    q += sprintf(q, "%u ", n);
    for (int k = 0; k < 2; k++) {
        const char *x;
        if (k) {
            x = name;
        } else {
            x = dir;
        }
        if (!x)
            continue;
        *q++ = '"';
        for (; *x; x++) {
            if (*x == '"' || *x == '\\')
                *q++ = '\\';
            *q++ = *x;
        }
        *q++ = '"';
        *q++ = ' ';
    }
    if (md5) {
        q += sprintf(q, "md5 0x");
        for (auto entry : common::vspan(md5, 16))
            q += sprintf(q, "%02x", entry);
    }
    int g = a->gen_dwarf;
    a->gen_dwarf = 0;
    as::directive_file(a, t, q);
    a->gen_dwarf = g;
}

static void gen_dwarf_section_push(as::Context *a, uint32_t sec)
{
    for (auto gen_section :
         common::vspan(a->gen_sections, a->gen_section_count))
        if (gen_section == sec)
            return;
    if (a->gen_section_count == a->gen_section_capacity) {
        uint32_t nc;
        if (a->gen_section_capacity) {
            nc = 2 * a->gen_section_capacity;
        } else {
            nc = 8;
        }
        auto *t = static_cast<uint32_t *>(
            as::region_alloc(&a->definitions, sizeof(uint32_t) * nc));
        auto *c = static_cast<uint8_t *>(as::region_alloc(&a->definitions, nc));
        if (a->gen_section_count)
            memcpy(t, a->gen_sections, sizeof *t * a->gen_section_count),
                memcpy(c, a->gen_section_code, a->gen_section_count);
        a->gen_sections = t;
        a->gen_section_code = c;
        a->gen_section_capacity = nc;
    }
    a->gen_section_code[a->gen_section_count] = 0;
    a->gen_sections[a->gen_section_count++] = sec;
}

/* the first snippet: the main file (DWARF 5: the root, with its MD5), .text the first section */
VPRIV void gen_dwarf_start(as::Context *a, const char *text, size_t len)
{
    a->gen_dwarf = 1;
    const char *name;
    if (a->file_name && *a->file_name && strcmp(a->file_name, "-")) {
        name = a->file_name;
    } else {
        name = "<stdin>";
    }
    size_t dl = strlen(a->debug_directory);
    if (dl &&
        !strncmp(
            name, a->debug_directory,
            dl)) { /* MC's setGenDwarfRootFile: the compilation directory off the front */
        name += dl;
        if (*name == '/')
            name++;
    }
    a->gen_names = static_cast<as::GenName *>(
        as::region_alloc(&a->definitions, sizeof *a->gen_names * 16));
    a->gen_name_capacity = 16;
    if (a->dwarf_version >= 5) {
        std::array<uint8_t, 16> md5;
        as::md5(reinterpret_cast<const uint8_t *>(text), len, md5.data());
        as::gen_file_register(a, 0, a->debug_directory, name, md5.data());
        a->gen_file = 0;
    } else { /* (file 1 at the first instruction or label: MC's enabledGenDwarfForAssembly) */
        a->gen_names[0] =
            VCC_LITERAL(struct as::GenName, {name, (uint32_t)strlen(name)}, 1);
        a->gen_name_count = 1;
        a->gen_file = 1;
        a->dwarf_table_is_due = 1;
    }
    as::gen_dwarf_section_push(
        a, obj::elf_frag(a->object, a->fragment_current)->sec);
}

/* MC's enabledGenDwarfForAssembly, at each instruction and label: below DWARF 5 the main file
   becomes file 1 the first time */
static int gen_dwarf_enabled(as::Context *a)
{
    if (a->gen_dwarf != 1)
        return 0;
    if (a->dwarf_version < 5 && !a->dwarf_file_count)
        as::gen_file_register(a, 1, nullptr, a->gen_names[0].name.text,
                              nullptr);
    return 1;
}

static int gen_dwarf_in_section(as::Context *a)
{
    uint32_t sec = obj::elf_frag(a->object, a->fragment_current)->sec;
    for (uint32_t i = 0; i < a->gen_section_count; i++)
        if (a->gen_sections[i] == sec)
            return static_cast<int>(i) + 1;
    return 0;
}

VPRIV void gen_dwarf_section(as::Context *a, uint32_t sec)
{
    if (a->gen_dwarf == 1 && a->object->format != obj::ObjCoff)
        as::gen_dwarf_section_push(a, sec);
}

/* MC's line of an instruction: the outermost macro or .rept instantiation's line in the file, else its own */
static uint32_t gen_dwarf_line(as::Context *a)
{
    int k = a->frame_count - 1;
    while (k >= 0 && a->frames[k].kind != as::AsFrameFile)
        k--;
    if (k < 0)
        return a->end_line;
    if (k + 1 < a->frame_count) {
        return a->frames[k + 1].caller_line;
    }
    return a->frames[k].statement_line;
}

/* an instruction: a row at the outermost statement's line (a cpp marker's file: its own number) */
VPRIV int gen_dwarf_instruction(as::Context *a)
{
    int k;
    if (as::gen_dwarf_enabled(a)) {
        k = as::gen_dwarf_in_section(a);
    } else {
        k = 0;
    }
    if (!k)
        return 0;
    a->gen_section_code[k - 1] = 1;
    if (a->cpp_file) { /* MC's emitDwarfFileDirective(0, "", name): the number of that name, else the next */
        uint32_t i = 0, n = static_cast<uint32_t>(strlen(a->cpp_file));
        while (i < a->gen_name_count &&
               !(a->gen_names[i].name.length == n &&
                 !memcmp(a->gen_names[i].name.text, a->cpp_file, n)))
            i++;
        if (i == a->gen_name_count) {
            if (a->gen_name_count == a->gen_name_capacity) {
                uint32_t nc = 2 * a->gen_name_capacity;
                auto *t = static_cast<as::GenName *>(as::region_alloc(
                    &a->definitions, sizeof(as::GenName) * nc));
                memcpy(t, a->gen_names, sizeof *t * a->gen_name_count);
                a->gen_names = t;
                a->gen_name_capacity = nc;
            }
            uint32_t f;
            if (a->dwarf_file_count > 1) {
                f = a->dwarf_file_count;
            } else {
                f = 1;
            }
            as::gen_file_register(a, f, nullptr, a->cpp_file, nullptr);
            a->gen_names[i] =
                VCC_LITERAL(struct as::GenName, {a->cpp_file, n}, f);
            a->gen_name_count++;
        }
        a->gen_file = a->gen_names[i].file;
    }
    if (a->dwarf_row_is_pending)
        as::dwarf_line_row_append(a);
    as::DwarfRow *l = &a->dwarf_row_pending;
    l->file = a->gen_file;
    l->line = as::gen_dwarf_line(a);
    l->column = 0;
    l->flags = 1;
    l->isa = 0;
    l->discriminator = 0;
    a->dwarf_row_is_pending = 1;
    a->dwarf_table_is_due = 1;
    return 1;
}

/* x86: MC parses a one-byte prefix before an instruction on its line (rex64 data16 addr32 xacquire
   xrelease, a segment) as an instruction of its own, so the rest has a row of its own one byte on */
VPRIV void gen_dwarf_prefix(as::Context *a, as::Text w, const char *e)
{
    static constexpr const char *const split[] = {
        "rex64", "data16", "addr32", "xacquire", "xrelease", "cs",
        "ds",    "es",     "fs",     "gs",       "ss"};
    int k = 0;
    for (size_t i = 0; i < sizeof split / sizeof *split && !k; i++)
        k = as::text_equals(w, split[i]);
    if (!k || as::whitespace_skip(w.text + w.length, e) >= e ||
        !a->dwarf_row_count)
        return;
    as::DwarfRow *l = as::dwarf_line_row_new(a);
    *l = l[-1];
    l->offset++;
}

/* a label: its DW_TAG_label (MC drops a leading '_' of the name), at the source's own line
   DWARF5 3.6: DW_TAG_label */
VPRIV void gen_dwarf_label(as::Context *a, const char *s, size_t n)
{
    if (!as::gen_dwarf_enabled(a) || (n >= 2 && s[0] == '.' && s[1] == 'L') ||
        (n && as::char_is_digit(static_cast<unsigned char>(s[0]))) ||
        !as::gen_dwarf_in_section(a))
        return;
    if (a->gen_label_count == a->gen_label_capacity) {
        uint32_t nc;
        if (a->gen_label_capacity) {
            nc = 2 * a->gen_label_capacity;
        } else {
            nc = 64;
        }
        auto *t = static_cast<as::GenLabel *>(
            as::region_alloc(&a->definitions, sizeof(as::GenLabel) * nc));
        if (a->gen_label_count)
            memcpy(t, a->gen_labels, sizeof *t * a->gen_label_count);
        a->gen_labels = t;
        a->gen_label_capacity = nc;
    }
    if (n && s[0] == '_')
        s++, n--;
    obj::ElfObj *o = a->object;
    uint32_t y = obj::elf_sym_anon(o, ".Ltmp", 5);
    obj::elf_symp(o, y)->flags |= obj::EsymTemp;
    obj::elf_define(o, y, a->fragment_current,
                    obj::elf_frag(o, a->fragment_current)->size);
    /* (the label's own line: in a macro's body, that body's; in the file, before any cpp marker's renumbering) */
    as::Frame *top = &a->frames[a->frame_count - 1];
    uint32_t line;
    if (top->kind == as::AsFrameFile) {
        line = static_cast<uint32_t>(static_cast<int64_t>(top->statement_line) +
                                     a->cpp_line_delta);
    } else {
        line = top->statement_line;
    }
    a->gen_labels[a->gen_label_count++] = VCC_LITERAL(
        struct as::GenLabel, as::text_duplicate(a, s, n), a->gen_file, line, y);
}

/* a temporary symbol at the end of section sec (its size after relaxation) */
static uint32_t gen_dwarf_section_end(obj::ElfObj *o, uint32_t sec)
{
    uint32_t f = sec;
    while (obj::elf_frag(o, f)->next)
        f = obj::elf_frag(o, f)->next;
    uint32_t y = obj::elf_sym_anon(o, ".Ltmp", 5);
    obj::elf_symp(o, y)->flags |= obj::EsymTemp;
    obj::elf_define(o, y, f, obj::elf_frag(o, f)->size);
    return y;
}

static uint64_t gen_dwarf_section_size(obj::ElfObj *o, uint32_t sec)
{
    uint64_t n = 0;
    for (uint32_t f = sec; f; f = obj::elf_frag(o, f)->next)
        n += obj::elf_frag(o, f)->size;
    return n;
}

static uint32_t gen_dwarf_section_new(obj::ElfObj *o, const char *name)
{
    uint32_t len = static_cast<uint32_t>(strlen(name)), s;
    if (o->format == obj::ObjCoff) {
        int declared = obj::elf_find_section(o, name, len, 0) != 0;
        s = obj::coff_section(o, name, len,
                              obj::CoffScnInitData | obj::CoffScnRead |
                                  obj::CoffScnDiscardable,
                              0, 0);
        if (!declared)
            obj::coff_section_late(
                o, s); /* (MC: after .pdata and .llvm_addrsig) */
    } else
        s = obj::elf_section(o, name, len, obj::ShtProgbits, 0, 0, 0);
    return s;
}

/* the bytes of b into sec with their fixups (offset in b, type, value) */
struct GenFixup {
    uint32_t offset, type;
    as::Value value;
};
static void gen_dwarf_put(obj::ElfObj *o, uint32_t sec, const as::ByteSpan *b,
                          const struct as::GenFixup *fx, uint32_t nfx)
{
    obj::elf_data(o, sec); /* (arm64: its $d, in MC's order of the data) */
    uint64_t at = obj::elf_frag(o, sec)->size;
    uint8_t *q = obj::elf_grow(o, sec, b->n);
    memcpy(q, b->p, b->n);
    for (const auto &fixup : common::vspan(fx, nfx))
        obj::elf_fixup(o, sec, at + fixup.offset, q + fixup.offset, fixup.type,
                       fixup.value);
}

static void gen_put(as::ByteSpan *b, uint64_t v, int n)
{
    for (int i = 0; i < n; i++)
        b->p[b->n++] = static_cast<uint8_t>(v >> (8 * i));
}
static void gen_string(as::ByteSpan *b, const char *s, size_t n)
{
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n++] = 0;
}

/* DWARF5 6.1.2 (.debug_aranges), 7.5.1 (the unit header), 7.5.3 (abbreviations), 7.28 (range
   lists).  MCGenDwarfInfo::Emit: .debug_info, .debug_abbrev, .debug_aranges and the ranges, in MC's order */
VPRIV void gen_dwarf_finish(as::Context *a)
{
    obj::ElfObj *o = a->object;
    int coff = o->format == obj::ObjCoff, x86 = o->machine == obj::EmX8664,
        v = a->dwarf_version;
    uint32_t off32 = coff  ? static_cast<uint32_t>(RVccCoffSecrel32)
                     : x86 ? static_cast<uint32_t>(RX866432)
                           : static_cast<uint32_t>(RAarch64Abs32),
             addr64 = x86 ? static_cast<uint32_t>(RX866464)
                          : static_cast<uint32_t>(RAarch64Abs64);
    if (a->gen_dwarf != 1 || !a->dwarf_row_count)
        return; /* (2: no input at all; MC: no line entries, no unit) */
    uint32_t kept =
        0; /* MC's finalizeDwarfSections: only the sections with instructions */
    for (uint32_t i = 0; i < a->gen_section_count; i++)
        if (a->gen_section_code[i])
            a->gen_sections[kept++] = a->gen_sections[i];
    a->gen_section_count = kept;
    uint32_t info = as::gen_dwarf_section_new(o, ".debug_info"),
             abbrev = as::gen_dwarf_section_new(o, ".debug_abbrev");
    int ranges = a->gen_section_count > 1 && v >= 3;
    uint32_t aranges = as::gen_dwarf_section_new(o, ".debug_aranges");
    uint32_t rng = 0;
    uint32_t ns = a->gen_section_count;
    size_t name_len = 0;
    const char *producer = a->dwarf_producer ? a->dwarf_producer : "vcc",
               *cdir = a->debug_directory;
    /* the unit's name as MC rebuilds it: its first other directory, "/", file 1 (else the root) */
    as::DwarfFile *root;
    if (a->dwarf_file_count > 1 && a->dwarf_files[1].is_set) {
        root = &a->dwarf_files[1];
    } else {
        root = &a->dwarf_files[0];
    }
    for (const auto &gen_label :
         common::vspan(a->gen_labels, a->gen_label_count))
        name_len += gen_label.name.length;
    size_t dl;
    if (a->dwarf_directory_count > 1) {
        dl = a->dwarf_directories[1].length;
    } else {
        dl = 0;
    }
    size_t cap = 256 + 64 * static_cast<size_t>(ns) +
                 32 * static_cast<size_t>(a->gen_label_count) + name_len +
                 strlen(producer) + strlen(cdir) + root->name.length + dl;
    as::ByteSpan b = {
        .p = static_cast<uint8_t *>(as::region_alloc(&a->definitions, cap)),
        .n = 0};
    auto *fx = static_cast<as::GenFixup *>(as::region_alloc(
        &a->definitions,
        sizeof(as::GenFixup) *
            (8 + 2 * static_cast<size_t>(ns) + a->gen_label_count)));
    uint32_t nfx = 0;
    /* .debug_aranges: version 2, the unit's offset, address size 8, padded to 16; (start, length) per section */
    as::gen_put(&b, 0, 4);
    as::gen_put(&b, 2, 2);
    fx[nfx++] = VCC_LITERAL(struct as::GenFixup, (uint32_t)b.n, off32,
                            {obj::elf_sec(o, info)->sym, 0, 0});
    as::gen_put(&b, 0, 4);
    as::gen_put(&b, 8, 1);
    as::gen_put(&b, 0, 1);
    as::gen_put(&b, 0, 4);
    for (uint32_t i = 0; i < ns; i++) {
        fx[nfx++] =
            VCC_LITERAL(struct as::GenFixup, (uint32_t)b.n, addr64,
                        {obj::elf_sec(o, a->gen_sections[i])->sym, 0, 0});
        as::gen_put(&b, 0, 8);
        as::gen_put(&b, as::gen_dwarf_section_size(o, a->gen_sections[i]), 8);
    }
    as::gen_put(&b, 0, 16);
    {
        uint32_t l = static_cast<uint32_t>(b.n) - 4;
        memcpy(b.p, &l, 4);
    }
    as::gen_dwarf_put(o, aranges, &b, fx, nfx);
    /* .debug_ranges (a base address selection, then 0 .. length) or DWARF 5's DW_RLE_start_length */
    if (ranges) { /* (created once .debug_aranges has its data, as in MC) */
        const char *name_2;
        if (v >= 5) {
            name_2 = ".debug_rnglists";
        } else {
            name_2 = ".debug_ranges";
        }
        rng = as::gen_dwarf_section_new(o, name_2);
        b.n = 0;
        nfx = 0;
        if (v >= 5) {
            as::gen_put(&b, 0, 4);
            as::gen_put(&b, 5, 2);
            as::gen_put(&b, 8, 1);
            as::gen_put(&b, 0, 1);
            as::gen_put(&b, 0, 4);
        }
        for (uint32_t i = 0; i < ns; i++) {
            uint64_t size = as::gen_dwarf_section_size(o, a->gen_sections[i]);
            if (v >= 5)
                b.p[b.n++] = dwarf::DW_RLE_start_length;
            else
                as::gen_put(&b, UINT64_MAX, 8);
            fx[nfx++] =
                VCC_LITERAL(struct as::GenFixup, (uint32_t)b.n, addr64,
                            {obj::elf_sec(o, a->gen_sections[i])->sym, 0, 0});
            as::gen_put(&b, 0, 8);
            if (v >= 5)
                as::leb128_unsigned_append(&b, size);
            else {
                as::gen_put(&b, 0, 8);
                as::gen_put(&b, size, 8);
            }
        }
        if (v >= 5) {
            b.p[b.n++] = dwarf::DW_RLE_end_of_list;
            uint32_t l = static_cast<uint32_t>(b.n) - 4;
            memcpy(b.p, &l, 4);
        } else
            as::gen_put(&b, 0, 16);
        as::gen_dwarf_put(o, rng, &b, fx, nfx);
    }
    /* .debug_abbrev: the unit (line table, pc range or ranges, name, directory, producer, language), labels */
    b.n = 0;
    nfx = 0;
    uint8_t sec_offset;
    if (v >= 4) {
        sec_offset = dwarf::DW_FORM_sec_offset;
    } else {
        sec_offset = dwarf::DW_FORM_data4;
    }
    /* the rest of abbreviation 1, then abbreviation 2 (DW_TAG_label) */
    static constexpr uint8_t tail[] = {dwarf::DW_AT_name,
                                       dwarf::DW_FORM_string,
                                       dwarf::DW_AT_comp_dir,
                                       dwarf::DW_FORM_string,
                                       dwarf::DW_AT_producer,
                                       dwarf::DW_FORM_string,
                                       dwarf::DW_AT_language,
                                       dwarf::DW_FORM_data2,
                                       0,
                                       0,
                                       2,
                                       dwarf::DW_TAG_label,
                                       0, /* DW_CHILDREN_no */
                                       dwarf::DW_AT_name,
                                       dwarf::DW_FORM_string,
                                       dwarf::DW_AT_decl_file,
                                       dwarf::DW_FORM_data4,
                                       dwarf::DW_AT_decl_line,
                                       dwarf::DW_FORM_data4,
                                       dwarf::DW_AT_low_pc,
                                       dwarf::DW_FORM_addr,
                                       0,
                                       0,
                                       0};
    b.p[b.n++] = 1; /* abbreviation code */
    b.p[b.n++] = dwarf::DW_TAG_compile_unit;
    b.p[b.n++] = 1; /* DW_CHILDREN_yes */
    b.p[b.n++] = dwarf::DW_AT_stmt_list;
    b.p[b.n++] = sec_offset;
    if (ranges) {
        b.p[b.n++] = dwarf::DW_AT_ranges;
        b.p[b.n++] = sec_offset;
    } else {
        b.p[b.n++] = dwarf::DW_AT_low_pc;
        b.p[b.n++] = dwarf::DW_FORM_addr;
        b.p[b.n++] = dwarf::DW_AT_high_pc;
        b.p[b.n++] = dwarf::DW_FORM_addr;
    }
    memcpy(b.p + b.n, tail, sizeof tail);
    b.n += sizeof tail;
    as::gen_dwarf_put(o, abbrev, &b, nullptr, 0);
    /* .debug_info */
    b.n = 0;
    as::gen_put(&b, 0, 4);
    as::gen_put(&b, static_cast<uint64_t>(v), 2);
    if (v >= 5) {
        as::gen_put(&b, dwarf::DW_UT_compile, 1);
        as::gen_put(&b, 8, 1);
    }
    fx[nfx++] = VCC_LITERAL(struct as::GenFixup, (uint32_t)b.n, off32,
                            {obj::elf_sec(o, abbrev)->sym, 0, 0});
    as::gen_put(&b, 0, 4);
    if (v < 5)
        as::gen_put(&b, 8, 1);
    b.p[b.n++] = 1;
    uint32_t stmt =
        o->nfix +
        nfx; /* (its symbol once .debug_line exists: MC creates it after these) */
    fx[nfx++] = VCC_LITERAL(struct as::GenFixup, (uint32_t)b.n, off32,
                            {obj::elf_sec(o, abbrev)->sym, 0, 0});
    as::gen_put(&b, 0, 4);
    if (ranges) {
        fx[nfx++] =
            VCC_LITERAL(struct as::GenFixup, (uint32_t)b.n, off32,
                        {obj::elf_sec(o, rng)->sym, 0, v >= 5 ? 12 : 0});
        as::gen_put(&b, 0, 4);
    } else {
        fx[nfx++] =
            VCC_LITERAL(struct as::GenFixup, (uint32_t)b.n, addr64,
                        {obj::elf_sec(o, a->gen_sections[0])->sym, 0, 0});
        as::gen_put(&b, 0, 8);
        fx[nfx++] = VCC_LITERAL(
            struct as::GenFixup, (uint32_t)b.n, addr64,
            {as::gen_dwarf_section_end(o, a->gen_sections[0]), 0, 0});
        as::gen_put(&b, 0, 8);
    }
    if (dl) {
        memcpy(b.p + b.n, a->dwarf_directories[1].text, dl);
        b.n += dl;
        b.p[b.n++] = '/';
    }
    as::gen_string(&b, root->name.text, root->name.length);
    as::gen_string(&b, cdir, strlen(cdir));
    as::gen_string(&b, producer, strlen(producer));
    as::gen_put(&b, dwarf::DW_LANG_Mips_Assembler, 2);
    for (auto &gen_label : common::vspan(a->gen_labels, a->gen_label_count)) {
        as::GenLabel *l = &gen_label;
        b.p[b.n++] = 2;
        as::gen_string(&b, l->name.text, l->name.length);
        as::gen_put(&b, l->file, 4);
        as::gen_put(&b, l->line, 4);
        fx[nfx++] = VCC_LITERAL(struct as::GenFixup, (uint32_t)b.n, addr64,
                                {l->symbol, 0, 0});
        as::gen_put(&b, 0, 8);
    }
    b.p[b.n++] = 0;
    {
        uint32_t l = static_cast<uint32_t>(b.n) - 4;
        memcpy(b.p, &l, 4);
    }
    as::gen_dwarf_put(o, info, &b, fx, nfx);
    uint32_t line = as::gen_dwarf_section_new(o, ".debug_line");
    (reinterpret_cast<obj::ElfFix *>(o->fixes.base))[stmt].v.add =
        obj::elf_sec(o, line)->sym;
}

} // namespace as
