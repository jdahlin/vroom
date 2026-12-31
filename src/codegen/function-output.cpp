/*
 * function-output.c: hand a finished function's text to the unit, write an ELF symbol header
 * (section, visibility, alignment, .type, the label), and the constructor/destructor table entries.
 *
 * codegen_chunk_add appends one finished chunk, keyed by the function's order key, under E->cmu: chunks
 * come from any worker thread and are stitched in key order at the end, which is what makes the
 * output independent of thread timing.  codegen_symbol_header_append writes what clang writes before a function or
 * object (an explicit section, -ffunction-sections/-fdata-sections, hidden/protected, .p2align,
 * -fpatchable-function-entry nops on x86), as text or, in the direct object path, as an item
 * (obj.c).  Called by the backends' function finishers and by data.c.
 */
module;

#include "common/hack-rank.h"
#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/fail.h"
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

void codegen_chunk_add(CodegenContext *e, uint64_t key, size_t start)
{
    CodegenUnit *unit = e->unit;

    port::mutex_lock(&unit->chunk_mutex);
    unit->chunks[unit->chunk_count++] = VCC_LITERAL(
        CodegenChunk, key, e->out.p + start, e->out.n - start,
        e->round_log + e->round_log_item_start,
        (uint32_t)((e->round_log_count - e->round_log_item_start) / 2), 0,
        false);
    if (unit->hack_pipeline) {
        const uint32_t made = unit->chunk_count;
        if (e->hack_last_chunk)
            unit->chunks[e->hack_last_chunk - 1].hack_next = made;
        else
            e->hack_first_chunk = made;
        e->hack_last_chunk = made;
    }
    port::mutex_unlock(&unit->chunk_mutex);
}

/*
 * COFF (Windows x64), as clang: a function's .def/.scl/.type/.endef record (storage class 2
 * external, 3 static; type 32 a function) first; sections .text, .data, .bss, .rdata ("dr") and
 * .tls$ ("dw"); a named section "xr", "dr" or "dw"; -ffunction-sections / -fdata-sections put each
 * in .text$NAME (.data$, .rdata$, .bss$) as a one_only COMDAT keyed by it; no .type or .size.
 */
static void sym_header_coff(CodegenContext *e, common::Buffer *b, uint32_t s,
                            bool fn, const char *defsec)
{
    cc::Unit *c = e->compile_context;
    SymbolInfo y = SymbolInfo::of(c, s, false);
    const Attrs *a = codegen_symbol_attributes(c, s);
    bool global =
        y.storage != cc::AstStorageClass::Static && !y.local && y.name_id;
    /* vague linkage (an inline function, a template's, a selectany
       variable): a COMDAT of its own that any copy of satisfies, as MSVC's
       and clang's COFF objects (a weak external would have each object
       name its own default, which link.exe refuses) */
    bool linkonce =
        global && (y.flags & cc::AstSymbolFlagComdat) && !a->section;

    if (fn) {
        common::vtext_string_append(b, "\t.def\t");
        codegen_symbol_name_append(c, b, s);
        const char *selected = nullptr;
        if (global) {
            selected = ";\n\t.scl\t2;\n\t.type\t32;\n\t.endef\n";
        } else {
            selected = ";\n\t.scl\t3;\n\t.type\t32;\n\t.endef\n";
        }
        common::vtext_string_append(b, selected);
    }
    if (a->section) {
        common::vtext_string_append(b, "\t.section\t");
        common::vtext_string_append(b, c->strs[a->section - 1].s);
        const char *selected_2 = nullptr;
        /* (the linker merges sections of the same flags alone, and the tables
           of the run-time library are read-only) */
        const char *name = c->strs[a->section - 1].s;
        bool table = c->o->microsoft_abi && !strncmp(name, ".CRT$", 5);
        if (fn) {
            selected_2 = ",\"xr\"";
        } else if (table || strstr(defsec, ".rdata")) {
            selected_2 = ",\"dr\"";
        } else {
            selected_2 = ",\"dw\"";
        }
        common::vtext_string_append(b, selected_2);
        /* (dropped with the symbol it is given; one of the run-time library's
           tables is a section of its own, so that those before and after it
           are linked in the order they are written) */
        if (a->comdat)
            common::buffer_format_append(b, ",associative,\"%s\"",
                                         c->strs[a->comdat - 1].s);
        else if (table)
            common::buffer_format_append(b, ",unique,%u", s);
        common::vtext_char_append(b, '\n');
    } else if (linkonce || (c->o->sections & (fn ? 1 : 2))) {
        static const struct {
            const char *def, *base, *flags;
        } m[] = {
            {.def = "\t.text\n", .base = ".text$", .flags = "xr"},
            {.def = "\t.data\n", .base = ".data$", .flags = "dw"},
            {.def = "\t.bss\n", .base = ".bss$", .flags = "bw"},
            {.def = "\t.section\t.rdata,\"dr\"\n",
             .base = ".rdata$",
             .flags = "dr"},
            {.def = "\t.section\t.tls$,\"dw\"\n",
             .base = ".tls$$",
             .flags = "dw"},
        };
        size_t k = 0;

        while (k < std::size(m) && strcmp(defsec, m[k].def))
            k++;
        if (k < std::size(m)) {
            common::vtext_string_append(b, "\t.section\t");
            codegen_symbol_name_append(c, b, s, m[k].base);
            const char *selection = "one_only";
            /* (as MSVC: one compiled without type information may be there) */
            if (linkonce && y.raw && y.raw->before)
                selection = "largest";
            else if (linkonce)
                selection = "discard";
            common::buffer_format_append(b, ",\"%s\",%s,", m[k].flags,
                                         selection);
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        } else {
            common::vtext_string_append(b, defsec);
        }
    } else {
        common::vtext_string_append(b, defsec);
    }
}

/* the end of a .section directive: s's COMDAT group, its own or the one it
   is given (ast_builder_symbol_comdat) */
static void comdat_signature_append(cc::Unit *c, common::Buffer *b, uint32_t s)
{
    const Attrs *a = codegen_symbol_attributes(c, s);
    if (a->comdat)
        common::vtext_string_append(b, c->strs[a->comdat - 1].s);
    else
        codegen_symbol_name_append(c, b, s);
    common::vtext_string_append(b, ",comdat\n");
}

/*
 * ELF, C++ vague linkage: the section clang writes, named by the symbol, in a COMDAT group whose
 * signature is the symbol (the linker keeps one TU's copy).  defsec is the directive the object
 * would have otherwise: "\t.text\n", "\t.data\n", "\t.bss\n" or "\t.section\tNAME,\"FLAGS\",TYPE\n".
 */
static void sym_section_comdat(cc::Unit *c, common::Buffer *b, uint32_t s,
                               const char *defsec)
{
    const char *base = defsec + 1, *flags = "aw", *type = "@progbits";
    size_t base_length = strlen(base) - 1, flags_length = 2,
           type_length = strlen(type);

    if (!strcmp(defsec, "\t.text\n")) {
        flags = "ax";
    } else if (!strcmp(defsec, "\t.bss\n")) {
        type = "@nobits";
        type_length = strlen(type);
    } else if (!strncmp(defsec, "\t.section\t", 10)) {
        base = defsec + 10;
        base_length = strcspn(base, ",");
        flags = base + base_length + 2;
        flags_length = strcspn(flags, "\"");
        type = flags + flags_length + 2;
        type_length = strcspn(type, "\n");
    }
    /* (the name of the section is quoted as a whole when the symbol's is: an
       assembler ends it at a quote inside it) */
    std::array<char, 32> prefix{};
    VCHECK(base_length + 2 <= prefix.size());
    memcpy(prefix.data(), base, base_length);
    prefix[base_length] = '.';
    common::vtext_string_append(b, "\t.section\t");
    codegen_symbol_name_append(c, b, s, prefix.data());
    common::buffer_format_append(b, ",\"%.*sG\",%.*s,",
                                 static_cast<int>(flags_length), flags,
                                 static_cast<int>(type_length), type);
    comdat_signature_append(c, b, s);
}

/* ELF: whether s's section is in a COMDAT group: a global symbol's own, or the one it is given */
static bool symbol_is_grouped(cc::Unit *c, uint32_t s, const SymbolInfo &y)
{
    bool global =
        y.storage != cc::AstStorageClass::Static && !y.local && y.name_id;
    return (global && (y.flags & cc::AstSymbolFlagComdat)) ||
           codegen_symbol_attributes(c, s)->comdat;
}

void codegen_jump_table_section_append(cc::Unit *c, common::Buffer *b,
                                       uint32_t s)
{
    bool grouped = symbol_is_grouped(c, s, SymbolInfo::of(c, s, false));
    if (target_is_win64(c)) {
        common::vtext_string_append(b, "\t.pushsection\t.rdata,\"dr\"");
        /* (dropped with the function: the table's words are relocations
           against its section) */
        const Attrs *a = codegen_symbol_attributes(c, s);
        if (a->comdat) {
            common::buffer_format_append(b, ",associative,\"%s\"",
                                         c->strs[a->comdat - 1].s);
        } else if (!a->section && (grouped || (c->o->sections & 1))) {
            common::vtext_string_append(b, ",associative,");
            codegen_symbol_name_append(c, b, s);
        }
        common::vtext_char_append(b, '\n');
        return;
    }
    if (!grouped && !(c->o->sections & 1)) {
        common::vtext_string_append(
            b, "\t.pushsection\t.rodata,\"a\",@progbits\n");
        return;
    }
    common::vtext_string_append(b, "\t.pushsection\t");
    codegen_symbol_name_append(c, b, s, ".rodata.");
    if (grouped) {
        common::vtext_string_append(b, ",\"aG\",@progbits,");
        comdat_signature_append(c, b, s);
    } else {
        common::vtext_string_append(b, ",\"a\",@progbits\n");
    }
}

/* whether `name` is `base` or base.SUFFIX */
static bool section_name_is_of(const char *name, const char *base)
{
    size_t n = strlen(base);
    return !strncmp(name, base, n) && (!name[n] || name[n] == '.');
}

/* the flag R put first in the flags of the .section directive written from
   `directive` on, which end the first `,"` after the name */
static void section_retain(common::Buffer *b, size_t directive)
{
    size_t at = directive;
    while (at + 1 < b->n && !(b->p[at] == ',' && b->p[at + 1] == '"'))
        at++;
    if (at + 1 >= b->n)
        return;
    common::vtext_char_append(b, 0);
    memmove(b->p + at + 3, b->p + at + 2, b->n - at - 3);
    b->p[at + 2] = 'R';
}

/*
 * WebAssembly, as clang: every symbol in a section of its own, named after
 * it (.text.f, .data.x, .rodata.x, .bss.x; the linker keeps or drops a
 * section whole), with no flags but T for a thread-local's; no alignment
 * for a function.
 */
void codegen_wasm_section_append(cc::Unit *c, common::Buffer *b,
                                 const char *defsec, uint32_t s,
                                 const char *suffix)
{
    const char *name = defsec + 1, *end = nullptr;

    if (!strncmp(defsec, "\t.section\t", 10))
        name = defsec + 10;
    end = name + strcspn(name, ",\n");
    bool tls = !strncmp(name, ".tdata", 6) || !strncmp(name, ".tbss", 5);
    /* (without threads a thread-local is plain data, as LLVM strips it:
       wasm-ld takes thread-local storage only with the atomics feature) */
    if (tls && !(c->o->wasm_features & ::wasm::FeatureAtomics)) {
        if (name[2] == 'b')
            name = ".bss";
        else
            name = ".data";
        end = name + strlen(name);
        tls = false;
    }
    const bool quoted = !suffix && codegen_symbol_name_is_quoted(c, s);
    common::vtext_string_append(b, "\t.section\t");
    if (quoted)
        common::vtext_char_append(b, '"');
    common::vtext_append(b, name, static_cast<size_t>(end - name));
    common::vtext_char_append(b, '.');
    if (suffix)
        common::vtext_string_append(b, suffix);
    else {
        size_t at = b->n;

        codegen_symbol_name_append(c, b, s);
        if (quoted) { /* "name" to name": the quotes are the section's */
            memmove(b->p + at, b->p + at + 1, b->n - at - 1);
            b->n--;
        }
    }
    if (tls)
        common::vtext_string_append(b, ",\"T\",@\n");
    else
        common::vtext_string_append(b, ",\"\",@\n");
}

/* a symbol's directives up to its label, for WebAssembly */
static void sym_header_wasm(CodegenContext *e, common::Buffer *b, uint32_t s,
                            bool fn, const char *defsec, uint32_t align)
{
    cc::Unit *c = e->compile_context;
    SymbolInfo y = SymbolInfo::of(c, s, false);
    const Attrs *a = codegen_symbol_attributes(c, s);
    bool global =
        y.storage != cc::AstStorageClass::Static && !y.local && y.name_id;

    const size_t directive = b->n;

    if (a->section) {
        common::vtext_string_append(b, "\t.section\t");
        common::vtext_string_append(b, c->strs[a->section - 1].s);
        common::vtext_string_append(b, ",\"\",@\n");
    } else {
        codegen_wasm_section_append(c, b, defsec, s, nullptr);
    }
    /* [ext:gnu_attributes] used and retain: the linker keeps the section and
       the symbol, as clang (Emscripten's EM_JS is such an array) */
    if (a->used || (a->flags & CcAttributeFlagRetain)) {
        section_retain(b, directive);
        common::vtext_string_append(b, "\t.no_dead_strip\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
    }
    if (global) {
        int visibility = codegen_symbol_visibility(c, s);

        if (visibility == obj::StvHidden) {
            common::vtext_string_append(b, "\t.hidden\t");
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        }
        if (y.flags & cc::AstSymbolFlagWeak)
            common::vtext_string_append(b, "\t.weak\t");
        else
            common::vtext_string_append(b, "\t.globl\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
    }
    if (!fn) {
        common::vtext_string_append(b, "\t.p2align\t");
        common::vtext_unsigned_append(
            b, static_cast<uint64_t>(std::countr_zero(std::max(align, 1u))));
        common::vtext_char_append(b, '\n');
    }
    common::vtext_string_append(b, "\t.type\t");
    codegen_symbol_name_append(c, b, s);
    if (fn)
        common::vtext_string_append(b, ",@function\n");
    else
        common::vtext_string_append(b, ",@object\n");
    codegen_symbol_name_append(c, b, s);
    common::vtext_string_append(b, ":\n");
}

void codegen_symbol_header_append(CodegenContext *e, common::Buffer *b,
                                  uint32_t s, bool fn, const char *defsec,
                                  uint32_t align)
{
    cc::Unit *c = e->compile_context;
    SymbolInfo y = SymbolInfo::of(c, s, false);
    const Attrs *a = codegen_symbol_attributes(c, s);
    bool global =
        y.storage != cc::AstStorageClass::Static && !y.local && y.name_id;
    if (target_is_wasm(c)) {
        sym_header_wasm(e, b, s, fn, defsec, align);
        return;
    }
    /* [ext:gnu_attributes] aligned(N) of a function, less than the default
       too (an A64 instruction is 4 bytes) */
    if (fn && y.align) {
        align = y.align;
        if (!target_is_x64(c))
            align = std::max(align, uint32_t{4});
    } else if (fn) {
        align = std::max(align, c->o->function_alignment);
    }
    size_t h = codegen_item_open(e, CodegenItemText);
    bool grouped = !target_is_darwin(c) && symbol_is_grouped(c, s, y);
    /* [ext:gnu_attributes] retain: a section of its own that --gc-sections
       keeps, as clang */
    bool retained =
        !target_is_windows(c) && !target_is_darwin(c) &&
        ((a->flags & CcAttributeFlagRetain) ||
         ((a->flags & CcAttributeFlagUsed) && (c->o->sections & 4)));
    size_t directive = b->n;

    if (target_is_windows(c)) {
        sym_header_coff(e, b, s, fn, defsec);
    } else if (grouped && !a->section) {
        sym_section_comdat(c, b, s, defsec);
    } else if (a->section) {
        const char *sn = c->strs[a->section - 1].s;
        bool bss = !strncmp(sn, ".bss", 4) || !strncmp(sn, ".tbss", 5);

        common::vtext_string_append(b, "\t.section\t\"");
        common::vtext_string_append(b, sn);
        const char *flags = "aw";
        if (fn)
            flags = "ax";
        else if (!bss &&
                 (cc::ast_type_qualifiers(y.type) & cc::AstQualifierConst) &&
                 !strncmp(sn, ".rodata", 7))
            flags = "a";
        const char *type = "@progbits";
        if (bss && !fn)
            type = "@nobits";
        else if (!fn && section_name_is_of(sn, ".init_array"))
            type = "@init_array";
        else if (!fn && section_name_is_of(sn, ".fini_array"))
            type = "@fini_array";
        else if (!fn && section_name_is_of(sn, ".preinit_array"))
            type = "@preinit_array";
        const char *group = "";
        if (grouped)
            group = "G";
        common::buffer_format_append(b, R"(","%s%s",%s)", flags, group, type);
        if (grouped) {
            common::vtext_char_append(b, ',');
            comdat_signature_append(c, b, s);
        } else {
            common::vtext_char_append(b, '\n');
        }
    } else if (!target_is_darwin(c) &&
               (retained || (c->o->sections & (fn ? 1 : 2)))) {
        /* -ffunction-sections / -fdata-sections: .text.NAME etc., as clang */
        static const struct {
            const char *def, *base, *rest;
        } m[] = {
            {.def = "\t.text\n",
             .base = ".text.",
             .rest = ",\"ax\",@progbits\n"},
            {.def = "\t.data\n",
             .base = ".data.",
             .rest = ",\"aw\",@progbits\n"},
            {.def = "\t.bss\n", .base = ".bss.", .rest = ",\"aw\",@nobits\n"},
        };
        const char *base = nullptr, *rest = nullptr;
        std::array<char, 16> nb;

        for (size_t k = 0; k < std::size(m) && !base; k++)
            if (!strcmp(defsec, m[k].def))
                base = m[k].base, rest = m[k].rest;
        if (!base && !strncmp(defsec, "\t.section\t.", 10)) {
            /* "\t.section\t.rodata,..." -> ".rodata." and ",..." */
            const char *cm = strchr(defsec + 10, ',');
            size_t n = 0;
            if (cm) {
                n = static_cast<size_t>(cm - (defsec + 10));
            } else {
                n = 0;
            }

            if (cm && n + 2 <= sizeof nb) {
                memcpy(nb.data(), defsec + 10, n);
                nb[n] = '.', nb[n + 1] = 0;
                base = nb.data(), rest = cm;
            }
        }
        if (base) {
            common::vtext_string_append(b, "\t.section\t");
            codegen_symbol_name_append(c, b, s, base);
            common::vtext_string_append(b, rest);
        } else {
            common::vtext_string_append(b, defsec);
        }
    } else {
        common::vtext_string_append(b, defsec);
    }
    if (retained)
        section_retain(b, directive);
    /* [ext:gnu_attributes] used: the linker may not drop it either, as clang */
    if (target_is_darwin(c) && a->used) {
        common::vtext_string_append(b, "\t.no_dead_strip\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
    }
    if (h != SIZE_MAX && !(fn && target_is_x64(c) && c->o->pfe_m) &&
        !target_is_windows(
            c)) { /* (COFF: text for codegen_clock_seconds, WIN5) */
        CodegenSymbolHeader *sh = nullptr;

        codegen_item_close(e, h);
        h = codegen_item_open(e, CodegenItemSymbolHeader);
        sh = static_cast<CodegenSymbolHeader *>(
            codegen_item_room_need(e, sizeof *sh));
        *sh = VCC_LITERAL(CodegenSymbolHeader, .symbol = s,
                          .alignment_log2 = (uint8_t)std::countr_zero(
                              static_cast<unsigned>(align ? align : 1)),
                          .is_function = fn);
        if (global) {
            if ((y.flags & cc::AstSymbolFlagWeak)) {
                sh->bind = obj::StbWeak;
            } else {
                sh->bind = obj::StbGlobal;
            }
            sh->visibility =
                static_cast<uint8_t>(codegen_symbol_visibility(c, s));
            if (codegen_symbol_is_variant_pcs(c, s))
                sh->visibility |= obj::StoAarch64VariantPcs;
        }
        codegen_item_close(e, h);
        return;
    }
    if (global) {
        const char *selected_2 = nullptr;
        /* [ext:gnu_attributes] weak: on COFF a weak external, which a
           definition of another object replaces; vague linkage there is a
           COMDAT of external symbols (sym_header_coff) */
        if ((y.flags & cc::AstSymbolFlagWeak) &&
            !(target_is_windows(c) && (y.flags & cc::AstSymbolFlagComdat))) {
            selected_2 = "\t.weak\t";
        } else {
            selected_2 = "\t.globl\t";
        }
        common::vtext_string_append(b, selected_2);
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
        if (codegen_symbol_is_variant_pcs(c, s)) {
            common::vtext_string_append(b, "\t.variant_pcs\t");
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        }
        int visibility = codegen_symbol_visibility(c, s);

        if (visibility != obj::StvDefault &&
            !target_is_windows(c)) { /* (COFF has no symbol visibility) */
            if (visibility == obj::StvHidden)
                common::vtext_string_append(b, "\t.hidden\t");
            else
                common::vtext_string_append(b, "\t.protected\t");
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        }
    }
    common::vtext_string_append(b, "\t.p2align\t");
    uint32_t selected_3 = 0;
    if (align) {
        selected_3 = align;
    } else {
        selected_3 = 1;
    }
    common::vtext_unsigned_append(b, static_cast<uint64_t>(std::countr_zero(
                                         static_cast<unsigned>(selected_3))));
    if (target_is_windows(c)) {
        common::vtext_char_append(b,
                                  '\n'); /* (COFF: the .def record, no .type) */
    } else {
        const char *selected_4 = nullptr;
        if (fn) {
            selected_4 = "\n\t.type\t";
        } else {
            selected_4 = "\n\t.type\t";
        }
        common::vtext_string_append(b, selected_4);
        codegen_symbol_name_append(c, b, s);
        const char *selected_5 = nullptr;
        if (fn) {
            selected_5 = ",@function\n";
        } else {
            selected_5 = ",@object\n";
        }
        common::vtext_string_append(b, selected_5);
    }
    if (fn && target_is_x64(c) && c->o->pfe_m) {
        /* -fpatchable-function-entry=N,M: M nops before the entry, recorded for ftrace */
        common::vtext_string_append(b, ".Lpfe");
        common::vtext_unsigned_append(b, s);
        common::vtext_string_append(b, ":\n");
        for (int k = 0; k < c->o->pfe_m; k++)
            common::vtext_string_append(b, "\tnop\n");
    }
    if (!fn && y.raw && y.raw->before) {
        common::vtext_string_append(b, "\t.quad\t");
        codegen_reference_name_append(c, b, y.raw->before);
        common::vtext_char_append(b, '\n');
    }
    codegen_symbol_name_append(c, b, s);
    common::vtext_string_append(b, ":\n");
    if (fn && c->o->debug) {
        codegen::function_begin_append(c, b, s);
        common::vtext_string_append(b, ":\n");
    }
    codegen_item_close(e, h);
}

/* a constructor's or destructor's pointer: .init_array[.prio] / .fini_array[.prio], as clang */
/*
 * WebAssembly has .init_array only (the linker calls its entries from
 * __wasm_call_ctors).  A destructor, as clang's LowerGlobalDtors pass: a
 * constructor that registers a call of it with __cxa_atexit.
 */
static void wasm_constructor_entry_append(cc::Unit *c, common::Buffer *b,
                                          uint32_t s, bool fini)
{
    const Attrs *a = codegen_symbol_attributes(c, s);
    const bool is_32 = c->o->target == pp::PpWasm32;
    const char *type = "i64", *word = "\t.quad\t";
    int alignment = 3;
    if (is_32) {
        type = "i32";
        word = "\t.long\t";
        alignment = 2;
    }

    if (fini) {
        common::buffer_format_append(
            b,
            "\t.functype\t__cxa_atexit (%s, %s, %s) -> (i32)\n"
            "\t.section\t.text..Lcall_dtors.%u,\"\",@\n"
            "\t.type\t.Lcall_dtors.%u,@function\n.Lcall_dtors.%u:\n"
            "\t.functype\t.Lcall_dtors.%u (%s) -> ()\n\tcall\t",
            type, type, type, s, s, s, s, type);
        codegen_symbol_name_append(c, b, s);
        common::buffer_format_append(
            b,
            "\n\tend_function\n"
            "\t.section\t.text..Lregister_call_dtors.%u,\"\",@\n"
            "\t.type\t.Lregister_call_dtors.%u,@function\n"
            ".Lregister_call_dtors.%u:\n"
            "\t.functype\t.Lregister_call_dtors.%u () -> ()\n"
            "\t%s.const\t.Lcall_dtors.%u\n\t%s.const\t0\n"
            "\t%s.const\t__dso_handle\n\tcall\t__cxa_atexit\n\tdrop\n"
            "\tend_function\n\t.hidden\t__dso_handle\n"
            "\t.weak\t__dso_handle\n",
            s, s, s, s, type, s, type, type);
    }
    common::vtext_string_append(b, "\t.section\t.init_array");
    if (a && a->prio)
        common::buffer_format_append(b, ".%d", a->prio);
    common::buffer_format_append(b, ",\"\",@\n\t.p2align\t%d\n%s", alignment,
                                 word);
    if (fini)
        common::buffer_format_append(b, ".Lregister_call_dtors.%u", s);
    else
        codegen_symbol_name_append(c, b, s);
    common::vtext_char_append(b, '\n');
}

void codegen_constructor_entry_append(cc::Unit *c, common::Buffer *b,
                                      uint32_t s, bool fini)
{
    if (target_is_wasm(c)) {
        wasm_constructor_entry_append(c, b, s, fini);
        return;
    }
    const Attrs *a = codegen_symbol_attributes(c, s);

    if (target_is_darwin(c))
        return; /* (a64_darwin_start_table_append's, of the whole unit) */
    if (target_is_windows(c) && c->o->microsoft_abi) {
        /* MSVC: the CRT walks the tables between __xc_a/__xc_z (.CRT$XCA..XCZ, the initializers; XCU
           is the user's) and __xt_a/__xt_z (.CRT$XTA..XTZ, the terminators), as clang writes them */
        /* a priority orders the sections by their suffix: constructors (initializer_section) before XCU
           (ascending), destructors, which run in the opposite order of the constructors, XTU
           first and then XTV<65535 - prio> (descending priority) */
        int prio = 0;
        if (a)
            prio = a->prio;
        if (fini && prio)
            common::buffer_format_append(b, "\t.section\t.CRT$XTV%05d,\"dr\"",
                                         65535 - prio);
        else if (fini)
            common::vtext_string_append(b, "\t.section\t.CRT$XTU,\"dr\"");
        else
            common::buffer_format_append(
                b, "\t.section\t%s,\"dr\"",
                codegen::initializer_section(static_cast<unsigned>(prio))
                    .data());
        common::vtext_string_append(b, "\n\t.p2align\t3\n\t.quad\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
        if (fini)
            /* the UCRT does not walk a program's terminator table: runtime/cxa-support.c
               registers the walk, and this reference makes the linker take it from vccrt.lib */
            common::vtext_string_append(
                b,
                "\t.section\t.rdata$vccrt_terminators,\"dr\"\n\t.p2align\t3\n"
                "\t.quad\t__vccrt_terminators\n");
        return;
    }
    if (target_is_windows(c)) {
        /* MinGW: .ctors/.dtors, a priority as .ctors.NNNNN (65535 - priority), as clang */
        const char *selected = nullptr;
        if (fini) {
            selected = "\t.section\t.dtors";
        } else {
            selected = "\t.section\t.ctors";
        }
        common::vtext_string_append(b, selected);
        if (a && a->prio)
            common::buffer_format_append(b, ".%05d", 65535 - a->prio);
        common::vtext_string_append(b, ",\"dw\"\n\t.p2align\t3\n\t.quad\t");
        codegen_symbol_name_append(c, b, s);
        common::vtext_char_append(b, '\n');
        return;
    }

    const char *selected_2 = nullptr;
    if (fini) {
        selected_2 = "\t.section\t.fini_array";
    } else {
        selected_2 = "\t.section\t.init_array";
    }
    common::vtext_string_append(b, selected_2);
    if (a && a->prio) {
        common::vtext_char_append(b, '.');
        common::vtext_unsigned_append(b, a->prio);
    }
    const char *type = "@init_array";
    if (fini)
        type = "@fini_array";
    if (a && a->comdat) {
        /* (kept or dropped with the function) */
        common::buffer_format_append(b, ",\"awG\",%s,", type);
        comdat_signature_append(c, b, s);
    } else {
        common::buffer_format_append(b, ",\"aw\",%s\n", type);
    }
    common::vtext_string_append(b, "\t.p2align\t3\n");
    common::vtext_string_append(b, has_gnu_directives(c) ? "\t.quad\t"
                                                         : "\t.xword\t");
    codegen_symbol_name_append(c, b, s);
    common::vtext_char_append(b, '\n');
}
} // namespace codegen

} // extern "C++"
