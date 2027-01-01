/* x86-64 and arm64 dynamic executable sections, imports, PLT, and default layout (arm64's pieces: arch/a64/ld/dynamic.cpp). */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common/literal.h"

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* a string's offset in .dynstr, each string once (as lld dedups) */
uint32_t xstr_add(ld::Context *ctx, const char *str)
{
    auto n = static_cast<uint32_t>(strlen(str));
    auto [o, added] = ctx->dyn.xstr_index.try_emplace(
        common::hash_string(str, n), ctx->dyn.xstr.size(),
        [&](uint32_t at) { return !strcmp(ctx->dyn.xstr.data() + at, str); });

    if (!added)
        return o;

    /* the name and its NUL appended at once (a push per byte was most of .dynstr's
       39 MB for V8's mksnapshot) */
    memcpy(ctx->dyn.xstr.extend(size_t{n} + 1), str, size_t{n} + 1);
    return o;
}

const ld::ElfSymbol *g_dsosym(ld::Context *ctx, const ld::GlobalSymbol *s)
{
    return &ctx->dso.dsos[s->dso1 - 1]->dsym[s->dsym];
}

uint32_t dyn_reloc_type(ld::Context *ctx, ld::DynRelocKind kind)
{
    if (ctx->inputs.x86) {
        switch (kind) {
        case ld::DynRelocKind::Abs64:
            return RX866464;
        case ld::DynRelocKind::Relative:
            return RX8664Relative;
        case ld::DynRelocKind::GlobDat:
            return 6; /* R_X86_64_GLOB_DAT */
        case ld::DynRelocKind::TpOffset:
            return 18; /* R_X86_64_TPOFF64 */
        case ld::DynRelocKind::DtpMod:
            return 16; /* R_X86_64_DTPMOD64 */
        case ld::DynRelocKind::DtpOff:
            return 17; /* R_X86_64_DTPOFF64 */
        case ld::DynRelocKind::JumpSlot:
            return RX8664JumpSlot;
        case ld::DynRelocKind::Copy:
            return RX8664Copy;
        case ld::DynRelocKind::Irelative:
            return 37; /* R_X86_64_IRELATIVE */
        case ld::DynRelocKind::TlsDesc:
            return 36; /* R_X86_64_TLSDESC */
        }
    }
    switch (kind) {
    case ld::DynRelocKind::Abs64:
        return RAarch64Abs64;
    case ld::DynRelocKind::Relative:
        return RAarch64Relative;
    case ld::DynRelocKind::GlobDat:
        return RAarch64GlobDat;
    case ld::DynRelocKind::TpOffset:
        return 1030; /* R_AARCH64_TLS_TPREL64 */
    case ld::DynRelocKind::JumpSlot:
        return RAarch64JumpSlot;
    case ld::DynRelocKind::Copy:
        return RAarch64Copy;
    case ld::DynRelocKind::Irelative:
        return RAarch64Irelative;
    case ld::DynRelocKind::DtpMod:
        return 1028; /* R_AARCH64_TLS_DTPMOD64 */
    case ld::DynRelocKind::DtpOff:
        return 1029; /* R_AARCH64_TLS_DTPREL64 */
    case ld::DynRelocKind::TlsDesc:
        return 1031; /* R_AARCH64_TLSDESC */
    }
    return 0;
}

/* x86-64: PLT0 and 16-byte entries; arm64: a 32-byte header and 16-byte entries (none in a static executable) */
uint64_t dyn_plt_offset(ld::Context *ctx, uint32_t index)
{
    if (!ctx->dyn
             .dynexe) /* a static executable: ifunc entries only, no header */
        return 16 * static_cast<uint64_t>(index);
    if (ctx->inputs.x86)
        return 16 * (static_cast<uint64_t>(index) + 1);
    return 32 + 16 * static_cast<uint64_t>(index);
}

uint32_t dyn_plt_count(ld::Context *ctx)
{
    return ctx->dyn.plts.size() + ctx->dyn.ifuncs.size();
}

uint64_t dyn_plt_size(ld::Context *ctx, uint32_t count)
{
    if (!count)
        return 0;
    return ld::dyn_plt_offset(ctx, count);
}

/* whether the PLT has a function of another procedure call standard, which ld.so must not bind lazily: its resolver
   keeps an ordinary one's argument registers alone (DT_AARCH64_VARIANT_PCS, AAELF64) */
static bool plt_has_variant_pcs(ld::Context *ctx)
{
    for (const uint32_t g : ctx->dyn.plts)
        if (ctx->symbols.globals[g].variant_pcs)
            return true;
    return false;
}

/* ---- the sections, created with the other synthetic ones (sized in dyn_after_scan) ---- */

void dyn_add_sections(ld::Context *ctx)
{
    if (!ctx->dyn.dynexe)
        return;
    if (ctx->options.dynlinker && !ctx->options.no_dynlinker &&
        !ctx->dyn.shlib) {
        size_t n = strlen(ctx->options.dynlinker) + 1;
        auto *d = static_cast<uint8_t *>(ld::region_alloc(n));

        memcpy(d, ctx->options.dynlinker, n);
        ctx->dyn.interp_isec = ld::input_section_create(
            ctx, ".interp", ld::LdSectionKindInterpreter, ld::ShtProgbits,
            ld::ShfAlloc, 1);
        ctx->inputs.sections[ctx->dyn.interp_isec].data = d;
        ctx->inputs.sections[ctx->dyn.interp_isec].size = n;
    }
    ctx->output.dynsym_section = ld::input_section_create(
        ctx, ".dynsym", ld::LdSectionKindDynamicSymbols, ld::ShtDynsym,
        ld::ShfAlloc, 8);
    ctx->inputs.sections[ctx->output.dynsym_section].entry_size =
        sizeof(ld::ElfSymbol);
    ctx->output.versym_section = ld::input_section_create(
        ctx, ".gnu.version", ld::LdSectionKindSymbolVersions,
        0x6fffffffu /* SHT_GNU_versym */, ld::ShfAlloc, 2);
    ctx->inputs.sections[ctx->output.versym_section].entry_size = 2;
    ctx->dyn.verneed_isec = ld::input_section_create(
        ctx, ".gnu.version_r", ld::LdSectionKindVersionRequirements,
        0x6ffffffeu, ld::ShfAlloc, 4);
    if (ctx->dyn.shlib && ctx->script.version_definition_count)
        ctx->output.verdef_section = ld::input_section_create(
            ctx, ".gnu.version_d", ld::LdSectionKindVersionDefinitions,
            0x6ffffffdu /* SHT_GNU_verdef */, ld::ShfAlloc, 4);
    ctx->output.gnu_hash_section = ld::input_section_create(
        ctx, ".gnu.hash", ld::LdSectionKindGnuHashTable,
        0x6ffffff6u /* SHT_GNU_HASH */, ld::ShfAlloc, 8);
    ctx->output.hash_section = ld::input_section_create(
        ctx, ".hash", ld::LdSectionKindHashTable, ld::ShtHash, ld::ShfAlloc, 4);
    ctx->inputs.sections[ctx->output.hash_section].entry_size = 4;
    ctx->output.dynstr_section = ld::input_section_create(
        ctx, ".dynstr", ld::LdSectionKindDynamicStrings, ld::ShtStrtab,
        ld::ShfAlloc, 1);
    ctx->output.rela_dyn_section = ld::input_section_create(
        ctx, ".rela.dyn", ld::LdSectionKindDynamicRelocations, ld::ShtRela,
        ld::ShfAlloc, 8);
    ctx->inputs.sections[ctx->output.rela_dyn_section].entry_size =
        sizeof(ld::ElfRela);
    ctx->dyn.relaplt_isec = ld::input_section_create(
        ctx, ".rela.plt", ld::LdSectionKindPltRelocations, ld::ShtRela,
        ld::ShfAlloc, 8);
    ctx->inputs.sections[ctx->dyn.relaplt_isec].entry_size =
        sizeof(ld::ElfRela);
    ctx->dyn.plt_isec = ld::input_section_create(
        ctx, ".plt", ld::LdSectionKindPlt, ld::ShtProgbits,
        ld::ShfAlloc | ld::ShfExecinstr, 16);
    ctx->output.dynamic_section = ld::input_section_create(
        ctx, ".dynamic", ld::LdSectionKindDynamic, ld::ShtDynamic,
        ld::ShfAlloc | ld::ShfWrite, 8);
    ctx->inputs.sections[ctx->output.dynamic_section].entry_size = 16;
    ctx->dyn.copy_isec =
        ld::input_section_create(ctx, ".bss", ld::LdSectionKindNormal,
                                 ld::ShtNobits, ld::ShfAlloc | ld::ShfWrite, 1);
}

/* .got.plt: dynamic executables, and _GLOBAL_OFFSET_TABLE_ in a static one */
void dyn_add_gotplt(ld::Context *ctx)
{
    uint32_t g = 0;
    if (ctx->inputs.x86 && !ctx->options.relocatable) {
        g = ld::global_name_find(ctx, "_GLOBAL_OFFSET_TABLE_");
    } else {
        g = LD_NONE;
    }

    bool static_ifuncs =
        !ctx->dyn.dynexe && ctx->dyn.deflayout && !ctx->options.relocatable;

    if (ctx->dyn.dynexe || (ctx->inputs.x86 && static_ifuncs) ||
        (g != LD_NONE && ld::global_symbol_is_referenced(ctx, g) &&
         ctx->symbols.globals[g].state == ld::LdSymbolStateUndefined))
        ctx->dyn.gotplt_isec = ld::input_section_create(
            ctx, ".got.plt", ld::LdSectionKindGotPlt, ld::ShtProgbits,
            ld::ShfAlloc | ld::ShfWrite, 8);
    if (static_ifuncs) {
        /* a static executable: the ifuncs' PLT entries, slots (x86-64: in .got.plt, after its header)
           and IRELATIVE relocations (dropped when none) */
        ctx->dyn.plt_isec = ld::input_section_create(
            ctx, ".iplt", ld::LdSectionKindPlt, ld::ShtProgbits,
            ld::ShfAlloc | ld::ShfExecinstr, 16);
        if (!ctx->inputs.x86)
            ctx->dyn.gotplt_isec = ld::input_section_create(
                ctx, ".igot.plt", ld::LdSectionKindGotPlt, ld::ShtProgbits,
                ld::ShfAlloc | ld::ShfWrite, 8);
        ctx->dyn.relaplt_isec = ld::input_section_create(
            ctx, ".rela.iplt", ld::LdSectionKindPltRelocations, ld::ShtRela,
            ld::ShfAlloc, 8);
        ctx->inputs.sections[ctx->dyn.relaplt_isec].entry_size =
            sizeof(ld::ElfRela);
    }
}

/* ---- linker-defined symbols ---- */

static const auto reserved_names = std::to_array<const char *const>({
    "__ehdr_start",
    "_GLOBAL_OFFSET_TABLE_",
    "_DYNAMIC",
    "__preinit_array_start",
    "__preinit_array_end",
    "__init_array_start",
    "__init_array_end",
    "__fini_array_start",
    "__fini_array_end",
    "__rela_iplt_start",
    "__rela_iplt_end",
    "_etext",
    "etext",
    "_edata",
    "edata",
    "__bss_start",
    "_end",
    "end",
    "__executable_start",
});

/* (ld.lld gives both names to the ELF header) */
static bool names_the_header(uint32_t reserved)
{
    return reserved == 0 || reserved == NRESERVED - 1;
}

void define_reserved(ld::Context *ctx)
{
    for (uint32_t i = 0; i < NRESERVED; i++) {
        ctx->dyn.reserved_g[i] = LD_NONE;
        if (ctx->options.relocatable ||
            (!ctx->inputs.x86 && !ctx->dyn.dynexe && !ctx->dyn.deflayout))
            continue; /* (arm64's script-driven links define their own) */
        if (names_the_header(i) && !ctx->dyn.deflayout)
            continue; /* (the headers are loaded only in the default layout) */
        if (i == 2 && !ctx->dyn.dynexe)
            continue;
        uint32_t g = ld::global_name_find(ctx, reserved_names[i]);

        if (g == LD_NONE || !ld::global_symbol_is_referenced(ctx, g) ||
            ctx->symbols.globals[g].state != ld::LdSymbolStateUndefined)
            continue;
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];

        s->state = ld::LdSymbolStateScript;
        s->dso1 = 0;
        s->object = LD_NONE;
        s->expression_value = VCC_LITERAL(
            ld::ExpressionValue, .kind = ld::LdValueKindOutputSection,
            .index = LD_OUTPUT_SECTION_AETHER, .value = 0,
            .alignment = 1); /* (not absolute; set after layout) */
        s->type = ld::SttNotype;
        s->size = 0;
        s->binding = ld::StbGlobal;
        if (i <= 10 || names_the_header(i))
            s->visibility = ld::StvHidden;
        s->thunk = LD_NONE;
        s->version = 1;
        ctx->dyn.reserved_g[i] = g;
    }
}

uint32_t osec_named(ld::Context *ctx, const char *n)
{
    for (auto output_section : ctx->layout.output_sections)
        if (!strcmp(ctx->script.sections[output_section].name, n))
            return output_section;
    return LD_NONE;
}

/* after the final layout: their values, relative to the first allocated section */
void patch_reserved(ld::Context *ctx)
{
    uint32_t first = LD_NONE;
    uint64_t etext = 0, edata = 0, end = 0, bss = 0;
    bool have_bss = false;

    for (auto output_section : ctx->layout.output_sections) {
        ld::OutputSection *os = &ctx->script.sections[output_section];

        if (!(os->flags & ld::ShfAlloc))
            continue;
        if (first == LD_NONE)
            first = output_section;
        bool tbss = (os->flags & ld::ShfTls) && os->type == ld::ShtNobits;

        if (os->flags & ld::ShfExecinstr)
            etext = os->address + os->size;
        if (os->type != ld::ShtNobits)
            edata = os->address + os->size;
        if (!tbss && os->address + os->size > end)
            end = os->address + os->size;
        if (os->type == ld::ShtNobits && !tbss && !have_bss &&
            !strcmp(os->name, ".bss"))
            bss = os->address, have_bss = true;
    }
    if (first == LD_NONE)
        return;
    uint64_t base = ctx->script.sections[first].address;

    for (uint32_t i = 0; i < NRESERVED; i++) {
        if (ctx->dyn.reserved_g[i] == LD_NONE)
            continue;
        uint64_t v = base;
        const char *n = reserved_names[i];

        if (names_the_header(i))
            v = ctx->layout.file_header_address;
        else if (i == 1) {
            if (ctx->dyn.gotplt_isec != LD_NONE &&
                ld::input_section_is_live(ctx, ctx->dyn.gotplt_isec)) {
                v = ld::input_section_address(ctx, ctx->dyn.gotplt_isec, 0);
            } else if (ctx->output.got_section != LD_NONE &&
                       ld::input_section_is_live(ctx,
                                                 ctx->output.got_section)) {
                v = ld::input_section_address(ctx, ctx->output.got_section, 0);
            } else {
                v = base;
            }
        } else if (i == 2)
            v = ld::input_section_address(ctx, ctx->output.dynamic_section, 0);
        else if (i <= 8) {
            std::array<char, 32> sn;
            const char *u =
                strchr(n + 2, '_'); /* "__init_array_start": ".init_array" */
            auto l = static_cast<size_t>(strrchr(n, '_') - (n + 2));

            (void)u;
            snprintf(sn.data(), sizeof sn, ".%.*s", static_cast<int>(l), n + 2);
            uint32_t o = ld::osec_named(ctx, sn.data());

            if (o != LD_NONE)
                v = ctx->script.sections[o].address +
                    (strstr(n, "_end") ? ctx->script.sections[o].size : 0);
        } else if (i <= 10) {
            v = base; /* no .rela.iplt: empty */
            if (!ctx->dyn.dynexe && ctx->dyn.relaplt_isec != LD_NONE &&
                ld::input_section_is_live(ctx, ctx->dyn.relaplt_isec)) {
                v = ld::input_section_address(ctx, ctx->dyn.relaplt_isec, 0);
                if (i == 10)
                    v += ctx->inputs.sections[ctx->dyn.relaplt_isec].size;
            }
        } else if (i <= 12)
            v = etext;
        else if (i <= 14)
            v = edata;
        else if (i == 15) {
            if (have_bss) {
                v = bss;
            } else {
                v = edata;
            }
        } else
            v = end;
        ctx->symbols.globals[ctx->dyn.reserved_g[i]].expression_value =
            VCC_LITERAL(ld::ExpressionValue,
                        .kind = ld::LdValueKindOutputSection, .index = first,
                        .value = v - base, .alignment = 1);
    }
}

/* ---- the scan: what a relocation against an imported symbol needs ---- */

/* the target of a relocation, if it is an imported symbol */
ld::GlobalSymbol *dyn_imported(ld::Context *ctx, const ld::Object *o,
                               uint32_t symi)
{
    if (!ctx->dyn.dynexe || symi < o->first_global_index)
        return nullptr;
    ld::GlobalSymbol *s =
        &ctx->symbols.globals[o->global_slots[symi - o->first_global_index]];

    if (s->dso1 || ld::symbol_is_preemptible(ctx, s)) {
        return s;
    }
    return nullptr;
}

/* another module's definition may take this one's place at run time */
bool symbol_is_preemptible(ld::Context *ctx, const ld::GlobalSymbol *s)
{
    if (!ctx->dyn.shlib || s->visibility != ld::StvDefault ||
        s->binding == ld::StbLocal)
        return false;
    if (s->state == ld::LdSymbolStateUndefined)
        return true;
    /* (-Bsymbolic-functions: lld's isFunc, no ifunc) */
    if (ctx->options.bsymbolic_functions && s->type == ld::SttFunc)
        return false;
    return s->state == ld::LdSymbolStateObject && !s->demoted &&
           s->version != 0 && !ctx->options.bsymbolic;
}

/* a global's GOT slot is filled by name (GLOB_DAT) */
bool got_slot_is_symbolic(ld::Context *ctx, uint32_t g)
{
    const ld::GlobalSymbol *s = &ctx->symbols.globals[g];

    if (!ctx->dyn.dynexe)
        return false;
    if (s->dso1 && s->state == ld::LdSymbolStateUndefined)
        return true;
    return ld::symbol_is_preemptible(ctx, s);
}

bool tls_pair_is_symbolic(ld::Context *ctx, uint32_t g)
{
    const ld::GlobalSymbol *s = &ctx->symbols.globals[g];

    return s->state == ld::LdSymbolStateUndefined || s->demoted ||
           ld::symbol_is_preemptible(ctx, s);
}

void reloc_where(ld::Context *ctx, const ld::Object *o,
                 const ld::InputSection *is, const ld::ElfRela *rl, char *buf,
                 size_t n)
{
    (void)ctx;
    snprintf(buf, n, "%s:(%s+0x%llx)", o->path, is->name,
             static_cast<unsigned long long>(rl->r_offset));
}

/* one relocation of the x86-64 scan; returns the dynamic relocations it needs in .rela.dyn */
uint32_t dyn_scan_reloc(ld::Context *ctx, const ld::Object *o,
                        const ld::InputSection *is, const ld::ElfRela *rl,
                        const ld::RelocationTarget *t)
{
    uint32_t type = static_cast<uint32_t>(rl->r_info), symi = rl->r_info >> 32;
    ld::GlobalSymbol *s = ld::dyn_imported(ctx, o, symi);
    bool wr = is->flags & ld::ShfWrite;
    std::array<char, 512> where;

    if (!(is->flags & ld::ShfAlloc))
        return 0;
    if (s && ctx->dyn.shlib) {
        if (type == RX8664Plt32) {
            std::atomic_store_explicit(&s->needplt, 1,
                                       std::memory_order_relaxed);
            return 0;
        }
        if (type == RX866464 && wr)
            return 1; /* symbolic */
        if (type == RX866464 || type == RX8664Pc32 || type == RX8664Pc64 ||
            type == RX866432 || type == RX866432s || type == RX866416 ||
            type == RX8664Pc16 || type == RX86648 || type == RX8664Pc8) {
            ld::reloc_where(ctx, o, is, rl, where.data(), sizeof where);
            ld::error_report(
                ctx,
                "%s: relocation %u against %s cannot be used in a shared "
                "object; recompile with -fPIC",
                where.data(), type,
                ld::global_name(ctx,
                                o->global_slots[symi - o->first_global_index]));
        }
        return 0;
    }
    if (s) {
        bool func = s->type == ld::SttFunc || s->type == 10 /* STT_GNU_IFUNC */;

        switch (type) {
        case RX8664Plt32:
            if (func || s->type == ld::SttNotype)
                std::atomic_store_explicit(&s->needplt, 1,
                                           std::memory_order_relaxed);
            else
                std::atomic_store_explicit(&s->needcopy, 1,
                                           std::memory_order_relaxed);
            return 0;
        case RX866464:
            if (wr)
                return 1; /* symbolic */
            [[fallthrough]];
        case RX8664Pc32:
        case RX8664Pc64:
        case RX866432:
        case RX866432s:
        case RX866416:
        case RX8664Pc16:
        case RX86648:
        case RX8664Pc8:
            if (func) {
                std::atomic_store_explicit(&s->needplt, 1,
                                           std::memory_order_relaxed);
                std::atomic_store_explicit(&s->canon, 1,
                                           std::memory_order_relaxed);
            } else
                std::atomic_store_explicit(&s->needcopy, 1,
                                           std::memory_order_relaxed);
            return 0;
        case RX8664Gottpoff:
        case RX8664Tlsgd:
            return 0; /* a GOT slot with R_X86_64_TPOFF64 */
        case RX8664Tlsld:
        case RX8664Dtpoff32:
        case RX8664Dtpoff64:
        case RX8664Tpoff32:
        case RX8664Tpoff64:
            ld::reloc_where(ctx, o, is, rl, where.data(), sizeof where);
            ld::error_report(
                ctx,
                "%s: TLS relocation %u against %s, defined in a shared object, "
                "is not supported",
                where.data(), type,
                ld::global_name(ctx,
                                o->global_slots[symi - o->first_global_index]));
            return 0;
        default:
            return 0;
        }
    }
    if (!ctx->relocations.pic || t->is_absolute || t->is_undefined ||
        t->discarded)
        return 0;
    if (type == RX866464) {
        if (wr)
            return 1; /* R_X86_64_RELATIVE */
        ld::reloc_where(ctx, o, is, rl, where.data(), sizeof where);
        ld::error_report(ctx,
                         "%s: relocation R_X86_64_64 cannot be used in a "
                         "read-only section of a PIE; recompile with -fPIC",
                         where.data());
    } else if (type == RX866432 || type == RX866432s) {
        ld::reloc_where(ctx, o, is, rl, where.data(), sizeof where);
        const char *selected = nullptr;
        if (type == RX866432s) {
            selected = "S";
        } else {
            selected = "";
        }
        ld::error_report(
            ctx,
            "%s: relocation R_X86_64_32%s cannot be used against a "
            "local address in a PIE; recompile with -fPIC",
            where.data(), selected);
    }
    return 0;
}

/* in the relocation pass: R_X86_64_64's dynamic relocation (the count dyn_scan_reloc gave) */
void dyn_reloc64(ld::Context *ctx, const ld::Object *o,
                 const ld::InputSection *is, const ld::ElfRela *rl,
                 const ld::RelocationTarget *t, uint64_t p, ld::ElfRela *dyn,
                 uint32_t *nd)
{
    uint32_t symi = rl->r_info >> 32;
    ld::GlobalSymbol *s = ld::dyn_imported(ctx, o, symi);

    if (!dyn || !(is->flags & ld::ShfAlloc) || !(is->flags & ld::ShfWrite))
        return;
    if (s) {
        dyn[*nd].r_offset = p;
        dyn[*nd].r_info = static_cast<uint64_t>(s->dynamic_index) << 32 |
                          ld::dyn_reloc_type(ctx, ld::DynRelocKind::Abs64);
        dyn[*nd].r_addend = rl->r_addend;
        (*nd)++;
        return;
    }
    if (!ctx->relocations.pic || t->is_absolute || t->is_undefined ||
        t->discarded)
        return;
    dyn[*nd].r_offset = p;
    dyn[*nd].r_info = RX8664Relative;
    dyn[*nd].r_addend = static_cast<int64_t>(t->address);
    (*nd)++;
}

/* the address a call or reference to an imported symbol resolves to (its PLT entry), or 0 */
uint64_t dyn_plt_va(ld::Context *ctx, const ld::GlobalSymbol *s)
{
    if (s->needplt) {
        return ld::input_section_address(ctx, ctx->dyn.plt_isec,
                                         ld::dyn_plt_offset(ctx, s->pltidx));
    }
    return 0;
}

/* ---- after the scan: PLT, copies, .dynsym, versions, sizes ---- */

/* the hashed definitions by .gnu.hash bucket, then in symbol table order (not by global id, which depends on
   which thread met a name first): each name hashed once (a comparison that hashed both names was a quarter of linking V8's mksnapshot, whose -rdynamic
   puts every definition there) */
struct DynSortKeys {
    ld::Context *ctx;
    const uint32_t *symbols;
    uint64_t *keys;
};

static void dyn_sort_key(void *arg, size_t i)
{
    auto *k = static_cast<DynSortKeys *>(arg);
    uint64_t bucket =
        ld::symbol_name_gnu_hash(ld::global_name(k->ctx, k->symbols[i])) %
        k->ctx->dyn.xgh_nb;
    k->keys[i] = bucket << 32 | i;
}

static void dyn_symbols_sort(ld::Context *ctx, uint32_t first, uint32_t n)
{
    uint32_t *a = ctx->dyn.xdsyms.data() + first;
    auto *keys = static_cast<uint64_t *>(
        ld::region_alloc(static_cast<size_t>(n) * sizeof(uint64_t)));
    auto *symbols = static_cast<uint32_t *>(
        ld::region_alloc(static_cast<size_t>(n) * sizeof(uint32_t)));
    memcpy(symbols, a, static_cast<size_t>(n) * sizeof(uint32_t));
    DynSortKeys k = {.ctx = ctx, .symbols = symbols, .keys = keys};
    ld::parallel_for(n, dyn_sort_key, &k);
    std::sort(keys, keys + n, [](uint64_t x, uint64_t y) { return x < y; });
    for (uint32_t i = 0; i < n; i++)
        a[i] = symbols[static_cast<uint32_t>(keys[i])];
}

void drop_isec(ld::Context *ctx, uint32_t si)
{
    if (si == LD_NONE || !ld::input_section_is_live(ctx, si))
        return;
    ld::InputSectionDescription *d =
        &ctx->script
             .input_descriptions[ctx->inputs.sections[si].input_description];
    erase(d->sections, si);
    ctx->inputs.sections[si].output_section = LD_NONE;
}

/* the imported symbols that became local definitions (copies, canonical PLTs): before the .got is counted */
void dyn_localize(ld::Context *ctx)
{
    if (!ctx->dyn.dynexe)
        return;
    uint32_t ng = std::atomic_load(&ctx->symbols.count);
    uint64_t coff = 0;
    uint32_t calign = 1;

    /* (in symbol table order: ids depend on the threads' interning order) */
    ctx->dyn.plts.clear();
    for (auto entry : ctx->symbols.order) {
        uint32_t g = entry;
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];

        if (!(s->dso1 && s->state == ld::LdSymbolStateUndefined) &&
            !ld::symbol_is_preemptible(ctx, s))
            continue;
        if (s->needplt) {
            s->pltidx = ctx->dyn.plts.size();
            ctx->dyn.plts.push_back(g);
        }
    }
    for (uint32_t i = 0, n0 = ctx->symbols.order.size(); i < n0; i++) {
        uint32_t g = ctx->symbols.order[i];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];

        if (!s->dso1 || s->state != ld::LdSymbolStateUndefined)
            continue;
        const ld::ElfSymbol *y = ld::g_dsosym(ctx, s);

        if (s->canon) {
            s->state = ld::LdSymbolStateScript;
            s->expression_value = VCC_LITERAL(
                ld::ExpressionValue, .kind = ld::LdValueKindInputSection,
                .index = ctx->dyn.plt_isec,
                .value = ld::dyn_plt_offset(ctx, s->pltidx), .alignment = 1);
            s->type = ld::SttFunc;
        } else if (s->needcopy) {
            if (!y->st_size)
                ld::warning_report(ctx,
                                   "copy relocation of %s, which has no size",
                                   ld::global_name(ctx, g));
            uint64_t v = y->st_value;
            uint32_t a = 0;
            if (v) {
                a = 1u << std::countr_zero(v);
            } else {
                a = 16;
            }

            a = std::min<uint32_t>(a, 32);
            coff = common::valign_up(coff, a);
            common::keep_max(calign, a);
            /* the same object under other names (environ, __environ): one copy, all of them
			 * exported (the shared object's own references bind to the copy) */
            {
                const ld::Dso *so = ctx->dso.dsos[s->dso1 - 1];

                for (uint32_t k = 1; k < so->ndsym; k++) {
                    const ld::ElfSymbol *z = &so->dsym[k];

                    if (k == s->dsym || z->st_value != v ||
                        z->st_shndx != y->st_shndx || !ld::dso_sym_def(so, k) ||
                        (z->st_info & 15) == ld::SttFunc)
                        continue;
                    const char *an = so->dstr + z->st_name;
                    uint32_t h = ld::global_name_find(ctx, an);

                    if (h != LD_NONE && (ctx->symbols.globals[h].state !=
                                             ld::LdSymbolStateUndefined ||
                                         ctx->symbols.globals[h].dso1))
                        continue; /* defined here, or imported: handled below */
                    if (h == LD_NONE) {
                        h = ld::global_name_intern(ctx, an);
                        ctx->symbols.order.push_back(h);
                        ng = std::atomic_load(&ctx->symbols.count);
                    }
                    ld::GlobalSymbol *q = &ctx->symbols.globals[h];

                    q->dso1 = s->dso1;
                    q->dsym = k;
                    q->state = ld::LdSymbolStateScript;
                    q->expression_value =
                        VCC_LITERAL(ld::ExpressionValue,
                                    .kind = ld::LdValueKindInputSection,
                                    .index = ctx->dyn.copy_isec, .value = coff,
                                    .alignment = 1);
                    q->needcopy = 2;
                    q->type = z->st_info & 15;
                    q->size = z->st_size;
                    if (z->st_info >> 4 == ld::StbWeak) {
                        q->binding = ld::StbWeak;
                    } else {
                        q->binding = ld::StbGlobal;
                    }
                    q->visibility = ld::StvDefault;
                    q->object = LD_NONE;
                    q->thunk = LD_NONE;
                    q->version = 1;
                }
            }
            for (uint32_t h = 0; h < ng; h++) {
                ld::GlobalSymbol *q = &ctx->symbols.globals[h];

                if (h == g || q->dso1 != s->dso1 ||
                    q->state != ld::LdSymbolStateUndefined || q->canon)
                    continue;
                const ld::ElfSymbol *z = ld::g_dsosym(ctx, q);

                if (z->st_value == v && z->st_shndx == y->st_shndx &&
                    (z->st_info & 15) != ld::SttFunc) {
                    q->state = ld::LdSymbolStateScript;
                    q->expression_value =
                        VCC_LITERAL(ld::ExpressionValue,
                                    .kind = ld::LdValueKindInputSection,
                                    .index = ctx->dyn.copy_isec, .value = coff,
                                    .alignment = 1);
                    q->needcopy = 2; /* an alias: no relocation of its own */
                    if (z->st_info >> 4 == ld::StbWeak) {
                        q->binding = ld::StbWeak;
                    } else {
                        q->binding = ld::StbGlobal;
                    }
                    q->visibility = ld::StvDefault;
                    q->object = LD_NONE;
                }
            }
            s->state = ld::LdSymbolStateScript;
            s->expression_value = VCC_LITERAL(
                ld::ExpressionValue, .kind = ld::LdValueKindInputSection,
                .index = ctx->dyn.copy_isec, .value = coff, .alignment = 1);
            s->needcopy = 1;
            coff += y->st_size;
        } else
            continue;
        if (y->st_info >> 4 == ld::StbWeak) {
            s->binding = ld::StbWeak;
        } else {
            s->binding = ld::StbGlobal;
        }
        s->visibility = ld::StvDefault;
        s->object = LD_NONE;
    }
    ctx->inputs.sections[ctx->dyn.copy_isec].size = coff;
    ctx->inputs.sections[ctx->dyn.copy_isec].alignment = calign;
}

static void dyn_name_hash(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ctx->dyn.xhash[i] =
        ld::symbol_name_gnu_hash(ld::global_name(ctx, ctx->dyn.xdsyms[i]));
}

/* --dynamic-list: matched[g] = 1 for the definitions its names (globs) match */
static void dynamic_list_match(ld::Context *ctx, uint8_t *matched)
{
    ld::PatternSubject subject{};
    for (uint32_t v = ctx->script.dynamic_list_first;
         v < ctx->script.version_nodes.size(); v++)
        for (uint32_t g : ctx->symbols.order) {
            if (ctx->symbols.globals[g].state != ld::LdSymbolStateObject)
                continue;
            ld::pattern_subject_set(&subject, ld::global_name(ctx, g));
            for (const auto &pattern : ctx->script.version_nodes[v].patterns)
                if (ld::name_pattern_match(pattern, &subject)) {
                    matched[g] = 1;
                    break;
                }
        }
    ld::pattern_subject_free(&subject);
}

/* lld's isExported in an executable without --export-dynamic: exported[g] = 1 for the definitions that
 * --dynamic-list matches or a shared object names, whether that object is needed in the end or not.
 *   - It has an undefined symbol of the name and no version: lld looks up `f@V` under that whole name.
 *   - It defines the name, in its default version: its own calls go through its PLT to the first
 *     definition the loader finds, which is the executable's when it is in .dynsym (malloc, operator
 *     delete); without the entry the library keeps calling its own.
 * Visibility and version scripts are the caller's to apply. */
void executable_exports_match(ld::Context *ctx, uint8_t *exported)
{
    for (const ld::Dso *so : ctx->dso.dsos)
        for (uint32_t k = 1; k < so->ndsym; k++) {
            if (!ld::dso_sym_undefined(so, k) && !ld::dso_sym_def(so, k))
                continue;
            uint32_t g =
                ld::global_name_find(ctx, so->dstr + so->dsym[k].st_name);

            if (g != LD_NONE &&
                ctx->symbols.globals[g].state == ld::LdSymbolStateObject)
                exported[g] = 1;
        }
    ld::dynamic_list_match(ctx, exported);
}

void dyn_after_scan(ld::Context *ctx)
{
    if (!ctx->dyn.dynexe)
        return;
    uint32_t ng = std::atomic_load(&ctx->symbols.count);

    /* exported definitions: all under -shared and -E */
    bool export_all = ctx->dyn.shlib || ctx->options.export_dynamic;
    ctx->dyn.xexport = static_cast<uint8_t *>(ld::region_alloc(ng + 1));
    memset(ctx->dyn.xexport, 0, ng + 1);
    if (!export_all)
        ld::executable_exports_match(ctx, ctx->dyn.xexport);
    /* .dynsym: imported (undefined), then the hashed definitions by .gnu.hash bucket */
    ctx->dyn.xdsyms.clear();
    uint32_t nund = 0;

    for (uint32_t i = 0; i < ctx->symbols.order.size(); i++) {
        uint32_t g = ctx->symbols.order[i];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];

        if ((s->dso1 || (ctx->dyn.shlib && s->visibility == ld::StvDefault)) &&
            s->state == ld::LdSymbolStateUndefined && !s->reference_dropped &&
            ld::global_symbol_is_referenced(ctx, g))
            ctx->dyn.xdsyms.push_back(g);
    }
    nund = ctx->dyn.xdsyms.size();
    for (auto entry : ctx->symbols.order) {
        uint32_t g = entry;
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        bool def = (s->dso1 && s->state == ld::LdSymbolStateScript) ||
                   (s->state == ld::LdSymbolStateObject && !s->demoted &&
                    (ctx->dyn.xexport[g] || export_all) &&
                    (s->visibility == ld::StvDefault ||
                     s->visibility == ld::StvProtected) &&
                    s->binding != ld::StbLocal && s->version != 0);

        if (def)
            ctx->dyn.xdsyms.push_back(g);
    }
    uint32_t n = ctx->dyn.xdsyms.size(), nh = n - nund;

    if (nh / 4 > 1) {
        ctx->dyn.xgh_nb = nh / 4;
    } else {
        ctx->dyn.xgh_nb = 1;
    }
    ctx->dyn.xgh_mw = 1;
    while (ctx->dyn.xgh_mw <= static_cast<uint64_t>(nh) * 12 / 64)
        ctx->dyn.xgh_mw <<= 1;
    if (nh)
        dyn_symbols_sort(ctx, nund, nh);
    ctx->dyn.xsymndx = nund + 1;
    ctx->dyn.xstr.clear();
    ctx->dyn.xstr_index.clear();
    /* every .dynsym name, the sonames and versions besides: sized once */
    ctx->dyn.xstr_index.reserve(n + ctx->dso.dsos.size() + 64);
    ctx->dyn.xstr.push_back(0);
    ctx->dyn.xname =
        static_cast<uint32_t *>(ld::region_alloc((n + 1) * sizeof(uint32_t)));
    ctx->dyn.xhash =
        static_cast<uint32_t *>(ld::region_alloc((n + 1) * sizeof(uint32_t)));
    ctx->dyn.xver =
        static_cast<uint16_t *>(ld::region_alloc((n + 1) * sizeof(uint16_t)));
    /* DT_NEEDED: every shared object, an --as-ctx->dyn.needed one only when used */
    ctx->dyn.needed.clear();
    for (uint32_t d = 0; d < ctx->dso.dsos.size(); d++)
        if (!ctx->dso.dsos[d]->as_needed ||
            std::atomic_load(&ctx->dso.dsos[d]->used)) {
            uint32_t name = ld::xstr_add(ctx, ctx->dso.dsos[d]->soname);
            bool listed = false;

            /* one DT_NEEDED a soname, however often it was named */
            for (uint32_t k = 0; k < ctx->dyn.needed.size() && !listed; k++)
                listed = ctx->dyn.needed[k] == name;
            if (!listed)
                ctx->dyn.needed.push_back(name);
        }
    ctx->dyn.needvers.clear();
    ctx->dyn.nverneed = 0;
    /* (version indexes: this library's definitions first, then the needed) */
    uint32_t own_versions = 0;

    if (ctx->dyn.shlib)
        own_versions = ctx->script.version_definition_count;
    auto nextver = static_cast<uint16_t>(2 + own_versions);
    /* each name's .gnu.hash value, on the pool */
    ld::parallel_for(n, dyn_name_hash, ctx);

    for (uint32_t i = 0; i < n; i++) {
        uint32_t g = ctx->dyn.xdsyms[i];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];

        s->dynamic_index = i + 1;
        ctx->dyn.xname[i] = ld::xstr_add(ctx, ld::global_name(ctx, g));
        ctx->dyn.xver[i] = 1;
        if (ctx->dyn.shlib && !s->dso1 &&
            s->state != ld::LdSymbolStateUndefined)
            ctx->dyn.xver[i] = s->version;
        if (!s->dso1)
            continue;
        const ld::Dso *so = ctx->dso.dsos[s->dso1 - 1];
        const char *vn = ld::dso_vername(so, s->dsym);

        if (!vn)
            continue;
        /* one Vernaux per (file, version) */
        uint32_t k = 0;

        for (k = 0; k < ctx->dyn.needvers.size(); k++)
            if (ctx->dyn.needvers[k].dso == s->dso1 - 1 &&
                !strcmp(ctx->dyn.xstr.data() + ctx->dyn.needvers[k].name, vn))
                break;
        if (k == ctx->dyn.needvers.size()) {
            ld::NeedVer nv = {.dso = s->dso1 - 1,
                              .name = ld::xstr_add(ctx, vn),
                              .hash = ld::symbol_name_elf_hash(vn),
                              .other = nextver++};
            uint32_t at = ctx->dyn.needvers.size();

            ctx->dyn.needvers.push_back(nv);
            /* keep the entries of one file together (sorted insertion by dso) */
            while (at > 0 && ctx->dyn.needvers[at - 1].dso > nv.dso) {
                ctx->dyn.needvers[at] = ctx->dyn.needvers[at - 1];
                at--;
            }
            ctx->dyn.needvers[at] = nv;
            k = at;
        }
        ctx->dyn.xver[i] = ctx->dyn.needvers[k].other;
    }
    for (uint32_t k = 0; k < ctx->dyn.needvers.size(); k++)
        if (!k || ctx->dyn.needvers[k].dso != ctx->dyn.needvers[k - 1].dso) {
            ctx->dyn.nverneed++;
            (void)ld::xstr_add(ctx,
                               ctx->dso.dsos[ctx->dyn.needvers[k].dso]->soname);
        }
    if (ctx->dyn.shlib) {
        const char *soname = ctx->options.output_path;

        if (ctx->options.soname)
            soname = ctx->options.soname;
        ctx->dynamic.soname_offset = ld::xstr_add(ctx, soname);
        if (ctx->script.version_definition_count) {
            ctx->dynamic.version_name_offsets =
                static_cast<uint32_t *>(ld::region_alloc(
                    ctx->script.version_definition_count * sizeof(uint32_t)));
            for (uint32_t v = 0, k = 0; v < ctx->script.version_nodes.size();
                 v++)
                if (*ctx->script.version_nodes[v].name)
                    ctx->dynamic.version_name_offsets[k++] =
                        ld::xstr_add(ctx, ctx->script.version_nodes[v].name);
            ctx->inputs.sections[ctx->output.verdef_section].size =
                static_cast<uint64_t>(ctx->script.version_definition_count +
                                      1) *
                28;
        }
    }
    /* .dynamic */
    bool init =
        ld::global_name_find(ctx, "_init") != LD_NONE &&
        ctx->symbols.globals[ld::global_name_find(ctx, "_init")].state ==
            ld::LdSymbolStateObject;
    bool fini =
        ld::global_name_find(ctx, "_fini") != LD_NONE &&
        ctx->symbols.globals[ld::global_name_find(ctx, "_fini")].state ==
            ld::LdSymbolStateObject;

    ctx->dyn.rpath = 0;
    if (ctx->options.rpath)
        ctx->dyn.rpath = ld::xstr_add(ctx, ctx->options.rpath);
    ctx->dyn.nxdyn = ctx->dyn.needed.size() + (ctx->options.rpath != nullptr) +
                     1 /* DEBUG */ + 3 /* RELA */ + 4 /* PLT */ +
                     4 /* SYMTAB.. */ + 2 /* hashes */ + 3 /* versions */ +
                     (init ? 1 : 0) + (fini ? 1 : 0) +
                     6 /* (pre)init/fini arrays */ + 2 /* FLAGS, FLAGS_1 */ +
                     1 /* NULL */ + 3 /* SONAME, VERDEF, VERDEFNUM */ +
                     (ld::plt_has_variant_pcs(ctx) ? 1 : 0);

    ctx->inputs.sections[ctx->output.dynsym_section].size =
        static_cast<uint64_t>(n + 1) * sizeof(ld::ElfSymbol);
    ctx->inputs.sections[ctx->output.versym_section].size =
        static_cast<uint64_t>(n + 1) * 2;
    ctx->inputs.sections[ctx->dyn.verneed_isec].size =
        static_cast<uint64_t>(ctx->dyn.nverneed) * 16 +
        static_cast<uint64_t>(ctx->dyn.needvers.size()) * 16;
    ctx->inputs.sections[ctx->output.hash_section].size =
        static_cast<uint64_t>(2 + 2 * (n + 1)) * 4;
    ctx->inputs.sections[ctx->output.gnu_hash_section].size =
        16 + static_cast<uint64_t>(ctx->dyn.xgh_mw) * 8 +
        static_cast<uint64_t>(ctx->dyn.xgh_nb) * 4 +
        static_cast<uint64_t>(nh) * 4;
    ctx->inputs.sections[ctx->output.dynstr_section].size =
        ctx->dyn.xstr.size();
    ctx->inputs.sections[ctx->dyn.relaplt_isec].size =
        static_cast<uint64_t>(ld::dyn_plt_count(ctx)) * sizeof(ld::ElfRela);
    ctx->inputs.sections[ctx->dyn.plt_isec].size =
        ld::dyn_plt_size(ctx, ld::dyn_plt_count(ctx));
    ctx->inputs.sections[ctx->dyn.gotplt_isec].size =
        8 * (3 + static_cast<uint64_t>(ld::dyn_plt_count(ctx)));
    ctx->inputs.sections[ctx->output.dynamic_section].size =
        static_cast<uint64_t>(ctx->dyn.nxdyn) * 16;
    /* copy relocations go in .rela.dyn with the copy section's address */
    uint32_t nc = 0;

    for (auto entry : common::vspan(ctx->dyn.xdsyms.data(), n))
        if (ctx->symbols.globals[entry].needcopy == 1 &&
            ctx->symbols.globals[entry].state == ld::LdSymbolStateScript)
            nc++;
    ctx->inputs.sections[ctx->dyn.copy_isec].dynamic_relocation_count = nc;
    if (!ld::dyn_plt_count(ctx)) {
        ld::drop_isec(ctx, ctx->dyn.plt_isec);
        ld::drop_isec(ctx, ctx->dyn.relaplt_isec);
    }
    if (ctx->dyn.needvers.empty()) {
        ld::drop_isec(ctx, ctx->dyn.verneed_isec);
        /* (the indices of versions there are none of: ld.so crashes on them) */
        if (!ctx->dyn.shlib || !ctx->script.version_definition_count)
            ld::drop_isec(ctx, ctx->output.versym_section);
    }
    if (!ctx->inputs.sections[ctx->dyn.copy_isec].size)
        ld::drop_isec(ctx, ctx->dyn.copy_isec);
}

/* sh_link / sh_info of the dynamic sections */
void dyn_shdrs(ld::Context *ctx)
{
    if (!ctx->dyn.dynexe)
        return;
    uint32_t ds = ctx->script
                      .sections[ld::input_section_output_section(
                          ctx, ctx->output.dynsym_section)]
                      .section_header_index,
             dstr = ctx->script
                        .sections[ld::input_section_output_section(
                            ctx, ctx->output.dynstr_section)]
                        .section_header_index;

    ctx->script
        .sections[ld::input_section_output_section(ctx,
                                                   ctx->output.dynsym_section)]
        .link = dstr;
    ctx->script
        .sections[ld::input_section_output_section(ctx,
                                                   ctx->output.dynsym_section)]
        .info = 1;
    ctx->script
        .sections[ld::input_section_output_section(ctx,
                                                   ctx->output.hash_section)]
        .link = ds;
    ctx->script
        .sections[ld::input_section_output_section(
            ctx, ctx->output.gnu_hash_section)]
        .link = ds;
    if (ld::input_section_is_live(ctx, ctx->output.versym_section))
        ctx->script
            .sections[ld::input_section_output_section(
                ctx, ctx->output.versym_section)]
            .link = ds;
    if (ctx->dyn.shlib && ctx->script.version_definition_count) {
        ld::OutputSection *os =
            &ctx->script.sections[ld::input_section_output_section(
                ctx, ctx->output.verdef_section)];
        os->link = dstr;
        os->info = ctx->script.version_definition_count + 1;
    }
    if (ld::input_section_is_live(ctx, ctx->dyn.verneed_isec)) {
        ctx->script
            .sections[ld::input_section_output_section(ctx,
                                                       ctx->dyn.verneed_isec)]
            .link = dstr;
        ctx->script
            .sections[ld::input_section_output_section(ctx,
                                                       ctx->dyn.verneed_isec)]
            .info = ctx->dyn.nverneed;
    }
    ctx->script
        .sections[ld::input_section_output_section(ctx,
                                                   ctx->output.dynamic_section)]
        .link = dstr;
    if (ld::input_section_is_live(ctx, ctx->output.rela_dyn_section))
        ctx->script
            .sections[ld::input_section_output_section(
                ctx, ctx->output.rela_dyn_section)]
            .link = ds;
    if (ld::input_section_is_live(ctx, ctx->dyn.relaplt_isec)) {
        ctx->script
            .sections[ld::input_section_output_section(ctx,
                                                       ctx->dyn.relaplt_isec)]
            .link = ds;
        ctx->script
            .sections[ld::input_section_output_section(ctx,
                                                       ctx->dyn.relaplt_isec)]
            .info = ctx->script
                        .sections[ld::input_section_output_section(
                            ctx, ctx->dyn.gotplt_isec)]
                        .section_header_index;
        ctx->script
            .sections[ld::input_section_output_section(ctx,
                                                       ctx->dyn.relaplt_isec)]
            .flags |= 0x40; /* SHF_INFO_LINK */
    }
}

/* ---- writing ---- */

/* x86-64: the ifuncs' PLT entries, after the imported functions', and their slots in .got.plt from
   FIRST on */
static void x64_ifunc_plt_write(ld::Context *ctx, uint8_t *got, uint32_t first)
{
    if (ctx->dyn.ifuncs.empty())
        return;
    uint64_t got_address =
                 ld::input_section_address(ctx, ctx->dyn.gotplt_isec, 0),
             plt_address = ld::input_section_address(ctx, ctx->dyn.plt_isec, 0);
    uint8_t *plt = ld::isec_out(ctx, ctx->dyn.plt_isec);
    auto *rela = static_cast<ld::ElfRela *>(
        static_cast<void *>(ld::isec_out(ctx, ctx->dyn.relaplt_isec)));

    for (uint32_t k = 0; k < ctx->dyn.ifuncs.size(); k++) {
        uint32_t entry = ctx->dyn.plts.size() + k;
        uint64_t offset = ld::dyn_plt_offset(ctx, entry),
                 slot = got_address + 8 * (static_cast<uint64_t>(first) + k);
        uint8_t *e = plt + offset;

        memset(e, 0xcc, 16);
        e[0] = 0xff, e[1] = 0x25; /* jmp *slot(%rip) */
        common::vbytes_store_u32(
            e + 2, static_cast<uint32_t>(slot - (plt_address + offset + 6)));
        ld::ifunc_slot_write(ctx, ctx->dyn.ifuncs[k],
                             got + 8 * (static_cast<size_t>(first) + k), slot,
                             &rela[entry]);
    }
}

void dyn_write_gotplt(ld::Context *ctx)
{
    if (ctx->dyn.gotplt_isec == LD_NONE ||
        !ld::input_section_is_live(ctx, ctx->dyn.gotplt_isec))
        return;
    uint8_t *gp = ld::isec_out(ctx, ctx->dyn.gotplt_isec);

    if (!ctx->inputs.x86 && !ctx->dyn.dynexe) {
        if (!ctx->dyn.ifuncs.empty())
            ld::a64_dyn_plt_write(ctx);
        return;
    }
    if (!ctx->dyn.dynexe && !ctx->dyn.ifuncs.empty()) {
        x64_ifunc_plt_write(ctx, gp, 3);
        return;
    }
    if (ctx->dyn.dynexe)
        common::vbytes_store_u64(
            gp, ld::input_section_address(ctx, ctx->output.dynamic_section, 0));
    if (!ctx->dyn.dynexe || !ld::dyn_plt_count(ctx))
        return;
    if (!ctx->inputs.x86) {
        ld::a64_dyn_plt_write(ctx);
        return;
    }
    uint64_t gva = ld::input_section_address(ctx, ctx->dyn.gotplt_isec, 0),
             pva = ld::input_section_address(ctx, ctx->dyn.plt_isec, 0);
    uint8_t *p = ld::isec_out(ctx, ctx->dyn.plt_isec);
    auto *jr = static_cast<ld::ElfRela *>(
        static_cast<void *>(ld::isec_out(ctx, ctx->dyn.relaplt_isec)));

    /* PLT0: pushq GOTPLT+8(%rip); jmp *GOTPLT+16(%rip); nopl 0(%rax) */
    p[0] = 0xff, p[1] = 0x35;
    common::vbytes_store_u32(p + 2, static_cast<uint32_t>(gva + 8 - (pva + 6)));
    p[6] = 0xff, p[7] = 0x25;
    common::vbytes_store_u32(p + 8,
                             static_cast<uint32_t>(gva + 16 - (pva + 12)));
    memcpy(p + 12, "\x0f\x1f\x40\x00", 4);
    for (uint32_t i = 0; i < ctx->dyn.plts.size(); i++) {
        uint8_t *e = p + 16 * (i + 1);
        uint64_t eva = pva + 16 * (static_cast<uint64_t>(i) + 1),
                 slot = gva + 8 * (3 + static_cast<uint64_t>(i));

        e[0] = 0xff, e[1] = 0x25; /* jmp *slot(%rip) */
        common::vbytes_store_u32(e + 2,
                                 static_cast<uint32_t>(slot - (eva + 6)));
        e[6] = 0x68; /* pushq $i */
        common::vbytes_store_u32(e + 7, i);
        e[11] = 0xe9; /* jmp PLT0 */
        common::vbytes_store_u32(e + 12,
                                 static_cast<uint32_t>(pva - (eva + 16)));
        common::vbytes_store_u64(
            gp + 8 * (3 + i),
            eva + 6); /* lazy: back to the push (ld.so adds the load bias) */
        jr[i].r_offset = slot;
        jr[i].r_info = static_cast<uint64_t>(
                           ctx->symbols.globals[ctx->dyn.plts[i]].dynamic_index)
                           << 32 |
                       ld::dyn_reloc_type(ctx, ld::DynRelocKind::JumpSlot);
        jr[i].r_addend = 0;
    }
    x64_ifunc_plt_write(ctx, gp, 3 + ctx->dyn.plts.size());
}

void dyn_write(ld::Context *ctx)
{
    ld::dyn_write_gotplt(ctx);
    if (!ctx->dyn.dynexe)
        return;
    uint32_t n = ctx->dyn.xdsyms.size();
    auto *ds = static_cast<ld::ElfSymbol *>(
        static_cast<void *>(ld::isec_out(ctx, ctx->output.dynsym_section)));

    if (ctx->dyn.interp_isec != LD_NONE &&
        ld::input_section_is_live(ctx, ctx->dyn.interp_isec))
        memcpy(ld::isec_out(ctx, ctx->dyn.interp_isec),
               ctx->inputs.sections[ctx->dyn.interp_isec].data,
               ctx->inputs.sections[ctx->dyn.interp_isec].size);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t g = ctx->dyn.xdsyms[i];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        ld::ElfSymbol *d = &ds[i + 1];

        d->st_name = ctx->dyn.xname[i];
        if (s->state == ld::LdSymbolStateUndefined) {
            d->st_other = ld::StvDefault;
        } else {
            d->st_other = s->visibility;
        }
        d->st_other |= s->variant_pcs;
        if (s->state == ld::LdSymbolStateUndefined) {
            d->st_info = static_cast<uint8_t>(s->binding << 4 | s->type);
            continue;
        }
        d->st_info = static_cast<uint8_t>(s->binding << 4 | s->type);
        d->st_value = ld::symbol_table_value(ctx, s->type,
                                             ld::global_symbol_address(ctx, g));
        /* an ifunc with a PLT entry here is a function at that entry, the
           address this module uses; else ld.so calls the resolver */
        if (uint64_t plt = ld::ifunc_plt_global(ctx, g)) {
            d->st_info = static_cast<uint8_t>(s->binding << 4 | ld::SttFunc);
            d->st_value = plt;
        }
        if (s->dso1 && s->canon)
            d->st_shndx = ld::
                ShnUndef; /* canonical PLT: undefined, with the entry's address */
        else if (s->state == ld::LdSymbolStateScript)
            d->st_shndx = ld::symbol_section_index_of_input_section(
                ctx, s->expression_value.index);
        else {
            if (s->input_section == LD_NONE) {
                d->st_shndx = ld::ShnAbs;
            } else {
                d->st_shndx = ld::symbol_section_index_of_input_section(
                    ctx, s->input_section);
            }
        }
        if (s->dso1) {
            d->st_size = ld::g_dsosym(ctx, s)->st_size;
        } else {
            d->st_size = s->size;
        }
    }
    memcpy(ld::isec_out(ctx, ctx->output.dynstr_section), ctx->dyn.xstr.data(),
           ctx->dyn.xstr.size());
    if (ld::input_section_is_live(ctx, ctx->output.versym_section)) {
        uint8_t *vs = ld::isec_out(ctx, ctx->output.versym_section);

        for (uint32_t i = 0; i < n; i++)
            memcpy(vs + 2 * (i + 1), &ctx->dyn.xver[i], 2);
    }
    if (!ctx->dyn.needvers.empty()) {
        uint8_t *vn = ld::isec_out(ctx, ctx->dyn.verneed_isec);
        uint32_t at = 0;

        for (uint32_t k = 0; k < ctx->dyn.needvers.size();) {
            uint32_t d = ctx->dyn.needvers[k].dso, c = 0;

            while (k + c < ctx->dyn.needvers.size() &&
                   ctx->dyn.needvers[k + c].dso == d)
                c++;
            uint8_t *e = vn + at;
            uint16_t ver = 1, cnt = static_cast<uint16_t>(c);
            bool last = k + c == ctx->dyn.needvers.size();

            memcpy(e, &ver, 2);
            memcpy(e + 2, &cnt, 2);
            common::vbytes_store_u32(
                e + 4, ld::xstr_add(ctx, ctx->dso.dsos[d]->soname));
            common::vbytes_store_u32(e + 8, 16);
            uint32_t selected = 0;
            if (last) {
                selected = 0;
            } else {
                selected = 16 + 16 * c;
            }
            common::vbytes_store_u32(e + 12, selected);
            for (uint32_t j = 0; j < c; j++) {
                uint8_t *a = e + 16 + 16 * j;
                uint16_t fl = 0, oth = ctx->dyn.needvers[k + j].other;

                common::vbytes_store_u32(a, ctx->dyn.needvers[k + j].hash);
                memcpy(a + 4, &fl, 2);
                memcpy(a + 6, &oth, 2);
                common::vbytes_store_u32(a + 8, ctx->dyn.needvers[k + j].name);
                uint32_t selected_2 = 0;
                if (j + 1 == c) {
                    selected_2 = 0;
                } else {
                    selected_2 = 16;
                }
                common::vbytes_store_u32(a + 12, selected_2);
            }
            at += 16 + 16 * c;
            k += c;
        }
    }
    /* .hash */
    {
        uint8_t *h = ld::isec_out(ctx, ctx->output.hash_section);
        uint32_t nb = n + 1,
                 *bk = static_cast<uint32_t *>(static_cast<void *>(h + 8)),
                 *ch = bk + nb;

        common::vbytes_store_u32(h, nb);
        common::vbytes_store_u32(h + 4, nb);
        for (uint32_t i = 0; i < n; i++) {
            uint32_t b = ld::symbol_name_elf_hash(
                             ld::global_name(ctx, ctx->dyn.xdsyms[i])) %
                         nb;

            ch[i + 1] = bk[b];
            bk[b] = i + 1;
        }
    }
    /* .gnu.hash */
    {
        uint8_t *gh = ld::isec_out(ctx, ctx->output.gnu_hash_section);
        auto *bloom = static_cast<uint64_t *>(static_cast<void *>(gh + 16));
        uint32_t *gb = static_cast<uint32_t *>(
                     static_cast<void *>(gh + 16 + ctx->dyn.xgh_mw * 8)),
                 *gv = gb + ctx->dyn.xgh_nb, old = LD_NONE;

        common::vbytes_store_u32(gh, ctx->dyn.xgh_nb);
        common::vbytes_store_u32(gh + 4, ctx->dyn.xsymndx);
        common::vbytes_store_u32(gh + 8, ctx->dyn.xgh_mw);
        common::vbytes_store_u32(gh + 12, 26);
        for (uint32_t i = ctx->dyn.xsymndx - 1; i < n; i++) {
            uint32_t hv = ctx->dyn.xhash[i], b = hv % ctx->dyn.xgh_nb;
            bool last =
                i + 1 == n || ctx->dyn.xhash[i + 1] % ctx->dyn.xgh_nb != b;

            bloom[(hv / 64) & (ctx->dyn.xgh_mw - 1)] |=
                static_cast<uint64_t>(1) << (hv % 64) |
                static_cast<uint64_t>(1) << ((hv >> 26) % 64);
            if (last) {
                *gv++ = hv | 1;
            } else {
                *gv++ = hv & ~1u;
            }
            if (b != old) {
                gb[b] = i + 1;
                old = b;
            }
        }
    }
    /* copy relocations */
    if (ctx->dyn.copy_isec != LD_NONE &&
        ctx->inputs.sections[ctx->dyn.copy_isec].dynamic_relocation_count &&
        ctx->relocations.rela_dyn_buffer) {
        ld::ElfRela *r =
            ctx->relocations.rela_dyn_buffer +
            ctx->inputs.sections[ctx->dyn.copy_isec].first_dynamic_relocation;
        uint32_t k = 0;

        for (uint32_t i = 0; i < n; i++) {
            ld::GlobalSymbol *s = &ctx->symbols.globals[ctx->dyn.xdsyms[i]];

            if (s->needcopy != 1 || s->state != ld::LdSymbolStateScript)
                continue;
            r[k].r_offset = ld::global_symbol_address(ctx, ctx->dyn.xdsyms[i]);
            r[k].r_info = static_cast<uint64_t>(s->dynamic_index) << 32 |
                          ld::dyn_reloc_type(ctx, ld::DynRelocKind::Copy);
            r[k].r_addend = 0;
            k++;
        }
    }
    /* .dynamic */
    uint8_t *dy = ld::isec_out(ctx, ctx->output.dynamic_section);
    uint32_t at = 0;
    for (auto needed : ctx->dyn.needed)
        ld::dynamic_entry_append(dy, &at, 1, needed); /* DT_NEEDED */
    if (ctx->options.rpath) {
        uint64_t tag = 29; /* DT_RUNPATH */
        if (ctx->options.old_dtags)
            tag = 15; /* DT_RPATH */
        ld::dynamic_entry_append(dy, &at, tag, ctx->dyn.rpath);
    }
    if (ctx->dyn.shlib) {
        /* (without -soname the name is the base version definition's alone) */
        if (ctx->options.soname)
            ld::dynamic_entry_append(
                dy, &at, 14, ctx->dynamic.soname_offset); /* DT_SONAME */
        if (ctx->script.version_definition_count) {
            ld::version_definitions_write(
                ctx, ld::isec_out(ctx, ctx->output.verdef_section),
                ctx->dynamic.soname_offset, ctx->dynamic.version_name_offsets);
            ld::dynamic_entry_append(
                dy, &at, 0x6ffffffc, /* DT_VERDEF */
                ld::input_section_address(ctx, ctx->output.verdef_section, 0));
            ld::dynamic_entry_append(dy, &at, 0x6ffffffd, /* DT_VERDEFNUM */
                                     ctx->script.version_definition_count + 1);
        }
    } else {
        ld::dynamic_entry_append(dy, &at, 21, 0); /* DT_DEBUG */
    }
    if (ld::input_section_is_live(ctx, ctx->output.rela_dyn_section) &&
        ctx->inputs.sections[ctx->output.rela_dyn_section].size) {
        ld::dynamic_entry_append(
            dy, &at, 7,
            ld::input_section_address(ctx, ctx->output.rela_dyn_section,
                                      0)); /* DT_RELA */
        ld::dynamic_entry_append(
            dy, &at, 8,
            ctx->inputs.sections[ctx->output.rela_dyn_section]
                .size); /* DT_RELASZ */
        ld::dynamic_entry_append(dy, &at, 9,
                                 sizeof(ld::ElfRela)); /* DT_RELAENT */
    }
    if (ld::dyn_plt_count(ctx)) {
        ld::dynamic_entry_append(
            dy, &at, 23,
            ld::input_section_address(ctx, ctx->dyn.relaplt_isec,
                                      0)); /* DT_JMPREL */
        ld::dynamic_entry_append(
            dy, &at, 2,
            ctx->inputs.sections[ctx->dyn.relaplt_isec].size); /* DT_PLTRELSZ */
        ld::dynamic_entry_append(dy, &at, 3,
                                 ld::input_section_address(ctx,
                                                           ctx->dyn.gotplt_isec,
                                                           0)); /* DT_PLTGOT */
        ld::dynamic_entry_append(dy, &at, 20, 7); /* DT_PLTREL: DT_RELA */
        if (ld::plt_has_variant_pcs(ctx))
            ld::dynamic_entry_append(dy, &at, 0x70000005,
                                     0); /* DT_AARCH64_VARIANT_PCS */
    }
    ld::dynamic_entry_append(
        dy, &at, 6,
        ld::input_section_address(ctx, ctx->output.dynsym_section,
                                  0)); /* DT_SYMTAB */
    ld::dynamic_entry_append(dy, &at, 11,
                             sizeof(ld::ElfSymbol)); /* DT_SYMENT */
    ld::dynamic_entry_append(
        dy, &at, 5,
        ld::input_section_address(ctx, ctx->output.dynstr_section,
                                  0));                           /* DT_STRTAB */
    ld::dynamic_entry_append(dy, &at, 10, ctx->dyn.xstr.size()); /* DT_STRSZ */
    ld::dynamic_entry_append(
        dy, &at, 0x6ffffef5, /* DT_GNU_HASH */
        ld::input_section_address(ctx, ctx->output.gnu_hash_section, 0));
    ld::dynamic_entry_append(dy, &at, 4,
                             ld::input_section_address(ctx,
                                                       ctx->output.hash_section,
                                                       0)); /* DT_HASH */
    if (ld::input_section_is_live(ctx, ctx->output.versym_section))
        ld::dynamic_entry_append(
            dy, &at, 0x6ffffff0, /* DT_VERSYM */
            ld::input_section_address(ctx, ctx->output.versym_section, 0));
    if (!ctx->dyn.needvers.empty()) {
        ld::dynamic_entry_append(
            dy, &at, 0x6ffffffe,
            ld::input_section_address(ctx, ctx->dyn.verneed_isec,
                                      0)); /* DT_VERNEED */
        ld::dynamic_entry_append(dy, &at, 0x6fffffff,
                                 ctx->dyn.nverneed); /* DT_VERNEEDNUM */
    }
    uint32_t g = 0;

    if ((g = ld::global_name_find(ctx, "_init")) != LD_NONE &&
        ctx->symbols.globals[g].state == ld::LdSymbolStateObject)
        ld::dynamic_entry_append(
            dy, &at, 12, ld::global_symbol_address(ctx, g)); /* DT_INIT */
    if ((g = ld::global_name_find(ctx, "_fini")) != LD_NONE &&
        ctx->symbols.globals[g].state == ld::LdSymbolStateObject)
        ld::dynamic_entry_append(
            dy, &at, 13, ld::global_symbol_address(ctx, g)); /* DT_FINI */
    struct Row {
        const char *name;
        uint32_t tag, sz;
    };
    static const auto arr = std::to_array<Row>({
        {.name = ".preinit_array", .tag = 32, .sz = 33},
        {.name = ".init_array", .tag = 25, .sz = 27},
        {.name = ".fini_array", .tag = 26, .sz = 28},
    });
    for (auto entry : arr) {
        uint32_t o = ld::osec_named(ctx, entry.name);

        if (o != LD_NONE && ctx->script.sections[o].size) {
            ld::dynamic_entry_append(dy, &at, entry.tag,
                                     ctx->script.sections[o].address);
            ld::dynamic_entry_append(dy, &at, entry.sz,
                                     ctx->script.sections[o].size);
        }
    }
    uint32_t dt_flags = 0;

    if (ctx->options.znow)
        dt_flags |= 8; /* DF_BIND_NOW */
    if (ctx->dyn.shlib && ctx->options.bsymbolic)
        dt_flags |= static_cast<uint32_t>(ld::DfSymbolic);
    if (ctx->dyn.shlib) {
        for (const auto entry : ctx->output.got_symbols)
            if (ctx->symbols.globals[entry].type == ld::SttTls)
                dt_flags |= 0x10; /* DF_STATIC_TLS */
        for (const auto entry : ctx->output.got_locals)
            if ((ctx->inputs.objects[entry.object_index]
                     ->symbols[entry.symbol_index]
                     .st_info &
                 15) == ld::SttTls)
                dt_flags |= 0x10;
    }
    if (dt_flags)
        ld::dynamic_entry_append(dy, &at, 30, dt_flags); /* DT_FLAGS */
    if (ctx->options.pie || ctx->options.znow || ctx->options.znodelete)
        ld::dynamic_entry_append(
            dy, &at, 0x6ffffffb,
            (ctx->options.znow ? 1u : 0) | (ctx->options.znodelete ? 8u : 0) |
                (ctx->options.pie ? 0x08000000u
                                  : 0)); /* DT_FLAGS_1: NOW, NODELETE, PIE */
    ld::dynamic_entry_append(dy, &at, 0, 0);
}

/* ---- the default layout ---- */

/* lld fixSectionAlignments: a section that starts a PT_LOAD is advanced to the
 * next page at the same page offset (and PT_TLS's start to its alignment) */
uint64_t deflayout_dot(ld::Context *ctx, uint32_t oi, uint64_t d)
{
    ld::OutputSection *os = &ctx->script.sections[oi];
    uint64_t pg = ctx->options.max_page_size;

    if (ctx->dyn.dl_prev != LD_NONE) {
        ld::OutputSection *pv = &ctx->script.sections[ctx->dyn.dl_prev];
        bool split = ld::output_section_segment_flags(pv) !=
                         ld::output_section_segment_flags(os) ||
                     (!ctx->options.no_relro &&
                      ld::output_section_is_relro(ctx, ctx->dyn.dl_prev) &&
                      !ld::output_section_is_relro(ctx, oi));

        if (split) {
            if (os->flags & ld::ShfTls)
                d = common::valign_up(d, pg) +
                    common::valign_up(d % pg, os->address_alignment);
            else
                d = common::valign_up(d, pg) + d % pg;
        }
    }
    ctx->dyn.dl_prev = oi;
    return d;
}

uint8_t *isec_out(ld::Context *ctx, uint32_t si)
{
    uint32_t oi = ld::input_section_output_section(ctx, si);
    return ctx->output.image + ctx->script.sections[oi].offset +
           ctx->inputs.sections[si].offset;
}

} // namespace ld

} // extern "C++"
