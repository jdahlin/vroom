/*
 * arm64 dynamic executables (glibc): what a relocation against a symbol of a
 * shared object needs (a PLT entry, a copy, a dynamic relocation) and the
 * PLT itself, as lld's AArch64 target writes it.  Part of ld/ld.cpp; the
 * shared machinery (.dynsym, versions, .dynamic, copies) is
 * ld/dynamic-executable.cpp.
 */

#include "../../../ld/ld-internal.h"

namespace ld
{

/* what a relocation against an imported symbol needs; returns its dynamic relocations (an ABS64 in writable data) */
VPRIV uint32_t a64_dyn_scan_reloc(ld::Context *ctx, const ld::Object *o,
                                  const ld::InputSection *is,
                                  const ld::ElfRela *rl)
{
    auto type = static_cast<uint32_t>(rl->r_info);
    uint32_t symi = rl->r_info >> 32;
    ld::GlobalSymbol *s = ld::dyn_imported(ctx, o, symi);

    if (!(is->flags & ld::ShfAlloc))
        return 0;
    /* an ifunc defined here: every reference is to its PLT entry, whose slot gets an IRELATIVE relocation */
    if (symi < o->first_global_index) {
        if (o->local_ifunc && (o->symbols[symi].st_info & 15) == 10 &&
            o->symbols[symi].st_shndx != ld::ShnUndef)
            std::atomic_store_explicit(&o->local_ifunc[symi], 1,
                                       std::memory_order_relaxed);
    } else {
        ld::GlobalSymbol *d =
            &ctx->symbols
                 .globals[o->global_slots[symi - o->first_global_index]];

        if (d->state == ld::LdSymbolStateObject && d->type == 10 && !d->demoted)
            std::atomic_store_explicit(&d->needplt, 1,
                                       std::memory_order_relaxed);
    }
    if (!s)
        return 0;
    bool func = s->type == ld::SttFunc || s->type == 10 /* STT_GNU_IFUNC */;

    switch (type) {
    case ld::RAarch64Call26:
    case ld::RAarch64Jump26:
        std::atomic_store_explicit(&s->needplt, 1, std::memory_order_relaxed);
        return 0;
    case ld::RAarch64Abs64:
        if (is->flags & ld::ShfWrite)
            return 1; /* symbolic */
        [[fallthrough]];
    case ld::RAarch64Abs32:
    case ld::RAarch64Abs16:
    case ld::RAarch64Prel64:
    case ld::RAarch64Prel32:
    case ld::RAarch64Prel16:
    case ld::RAarch64AdrPrelPgHi21:
    case ld::RAarch64AdrPrelLo21:
    case ld::RAarch64AddAbsLo12Nc:
    case ld::RAarch64Ldst8AbsLo12Nc:
    case ld::RAarch64Ldst16AbsLo12Nc:
    case ld::RAarch64Ldst32AbsLo12Nc:
    case ld::RAarch64Ldst64AbsLo12Nc:
    case ld::RAarch64Ldst128AbsLo12Nc:
    case ld::RAarch64LdPrelLo19:
        if (func) {
            /* the address of a function of a shared object: its PLT entry stands for it everywhere */
            std::atomic_store_explicit(&s->needplt, 1,
                                       std::memory_order_relaxed);
            std::atomic_store_explicit(&s->canon, 1, std::memory_order_relaxed);
        } else {
            std::atomic_store_explicit(&s->needcopy, 1,
                                       std::memory_order_relaxed);
        }
        return 0;
    case ld::RAarch64TlsleAddTprelHi12:
    case ld::RAarch64TlsleAddTprelLo12:
    case ld::RAarch64TlsleAddTprelLo12Nc:
    case ld::RAarch64TlsieAdrGottprelPage21:
    case ld::RAarch64TlsieLd64GottprelLo12Nc:
    case ld::RAarch64TlsdescAdrPage21:
    case ld::RAarch64TlsdescLd64Lo12:
    case ld::RAarch64TlsdescAddLo12:
    case ld::RAarch64TlsdescCall:
    case ld::RAarch64TlsDtprel64:
        ld::error_report(
            ctx,
            "%s:(%s+0x%llx): TLS relocation %u against %s, defined in a "
            "shared object, is not supported",
            o->path, is->name, static_cast<unsigned long long>(rl->r_offset),
            type,
            ld::global_name(ctx,
                            o->global_slots[symi - o->first_global_index]));
        return 0;
    default:
        return 0; /* the GOT relocations: the scan's needs_got, a GLOB_DAT */
    }
}

/* ifuncs defined here get their PLT entries after the imported functions' */
VPRIV void a64_ifunc_assign(ld::Context *ctx)
{
    uint32_t count = 0;

    for (auto entry : ctx->symbols.order) {
        const ld::GlobalSymbol *s = &ctx->symbols.globals[entry];

        if (s->state == ld::LdSymbolStateObject && s->type == 10 &&
            !s->demoted && s->needplt)
            count++;
    }
    for (auto *o : ctx->inputs.objects)
        for (uint32_t k = 0; o->local_ifunc && k < o->first_global_index; k++)
            if (o->local_ifunc[k])
                count++;
    ctx->dyn.ifuncs.n = 0;
    if (!count)
        return;
    ctx->dyn.ifuncs.v = static_cast<ld::DynIfunc *>(
        ld::region_alloc(static_cast<size_t>(count) * sizeof(ld::DynIfunc)));
    ctx->dyn.ifuncs.cap = count;

    uint32_t next = ctx->dyn.plts.n;

    for (auto entry : ctx->symbols.order) {
        uint32_t g = entry;
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];

        if (s->state != ld::LdSymbolStateObject || s->type != 10 ||
            s->demoted || !s->needplt)
            continue;
        s->pltidx = next++;
        ctx->dyn.ifuncs.v[ctx->dyn.ifuncs.n++] =
            VCC_LITERAL(ld::DynIfunc, .object = LD_NONE, .symbol = g);
    }
    for (uint32_t i = 0; i < ctx->inputs.objects.n; i++) {
        ld::Object *o = ctx->inputs.objects.v[i];

        if (!o->local_ifunc)
            continue;
        for (uint32_t k = 0; k < o->first_global_index; k++)
            if (o->local_ifunc[k]) {
                if (!o->local_ifunc_index)
                    o->local_ifunc_index =
                        static_cast<uint32_t *>(ld::region_alloc(
                            o->first_global_index * sizeof(uint32_t)));
                o->local_ifunc_index[k] = next++;
                ctx->dyn.ifuncs.v[ctx->dyn.ifuncs.n++] =
                    VCC_LITERAL(ld::DynIfunc, .object = i, .symbol = k);
            }
    }
}

/* a static executable: sized by the ifuncs alone, or gone */
VPRIV void a64_ifunc_static_finish(ld::Context *ctx)
{
    uint32_t n = ctx->dyn.ifuncs.n;

    if (!n) {
        ld::drop_isec(ctx, ctx->dyn.plt_isec);
        ld::drop_isec(ctx, ctx->dyn.gotplt_isec);
        ld::drop_isec(ctx, ctx->dyn.relaplt_isec);
        return;
    }
    ctx->inputs.sections.v[ctx->dyn.plt_isec].size =
        16 * static_cast<uint64_t>(n);
    ctx->inputs.sections.v[ctx->dyn.gotplt_isec].size =
        8 * static_cast<uint64_t>(n);
    ctx->inputs.sections.v[ctx->dyn.relaplt_isec].size =
        static_cast<uint64_t>(n) * sizeof(ld::ElfRela);
}

static uint64_t a64_ifunc_plt_address(ld::Context *ctx, uint32_t index)
{
    return ld::input_section_address(ctx, ctx->dyn.plt_isec,
                                     ld::dyn_plt_offset(ctx, index));
}

/* the PLT entry that stands for the ifunc global G, or 0 when G is none or unused */
VPRIV uint64_t a64_ifunc_plt_global(ld::Context *ctx, uint32_t g)
{
    const ld::GlobalSymbol *s = &ctx->symbols.globals[g];

    if (ctx->dyn.ifuncs.n && s->state == ld::LdSymbolStateObject &&
        s->type == 10 && s->needplt)
        return a64_ifunc_plt_address(ctx, s->pltidx);
    return 0;
}

VPRIV uint64_t a64_ifunc_plt_local(ld::Context *ctx, const ld::Object *o,
                                   uint32_t symi)
{
    if (ctx->dyn.ifuncs.n && o->local_ifunc_index && o->local_ifunc[symi])
        return a64_ifunc_plt_address(ctx, o->local_ifunc_index[symi]);
    return 0;
}

/* encodings of the PLT's instructions (lld AArch64::writePltHeader, writePlt) */
static constexpr uint32_t a64_stp_x16_x30 =
    0xa9bf7bf0; /* stp x16, x30, [sp, #-16]! */
static constexpr uint32_t a64_nop = 0xd503201f;
static constexpr uint32_t a64_br_x17 = 0xd61f0220;

static uint32_t a64_adrp_x16(uint64_t target, uint64_t place)
{
    auto pages =
        static_cast<int64_t>((target & ~0xfffULL) - (place & ~0xfffULL));
    auto imm = static_cast<uint64_t>(pages) >> 12;

    return 0x90000010u |
           static_cast<uint32_t>((imm & 3) << 29 | ((imm >> 2) & 0x7ffff) << 5);
}

/* ldr x17, [x16, #off] and add x16, x16, #off, off the slot's page offset */
static uint32_t a64_ldr_x17(uint64_t slot)
{
    return 0xf9400211u | static_cast<uint32_t>((slot & 0xfff) >> 3) << 10;
}

static uint32_t a64_add_x16(uint64_t slot)
{
    return 0x91000210u | static_cast<uint32_t>(slot & 0xfff) << 10;
}

/* .plt, .got.plt's lazy slots (the PLT header's address: ld.so adds the load bias) and .rela.plt */
VPRIV void a64_dyn_plt_write(ld::Context *ctx)
{
    uint64_t gva = ld::input_section_address(ctx, ctx->dyn.gotplt_isec, 0),
             pva = ld::input_section_address(ctx, ctx->dyn.plt_isec, 0);
    uint8_t *p = ld::isec_out(ctx, ctx->dyn.plt_isec),
            *gp = ld::isec_out(ctx, ctx->dyn.gotplt_isec);
    uint32_t reserved = 0; /* .got.plt's header slots: a dynamic executable's */
    uint32_t relaplt = ctx->dyn.relaplt_isec;
    auto *jr = static_cast<ld::ElfRela *>(
        static_cast<void *>(ld::isec_out(ctx, relaplt)));

    if (ctx->dyn.dynexe) {
        reserved = 3;
        ld::u32_store(p, a64_stp_x16_x30);
        ld::u32_store(p + 4, a64_adrp_x16(gva + 16, pva + 4));
        ld::u32_store(p + 8, a64_ldr_x17(gva + 16));
        ld::u32_store(p + 12, a64_add_x16(gva + 16));
        ld::u32_store(p + 16, a64_br_x17);
        ld::u32_store(p + 20, a64_nop);
        ld::u32_store(p + 24, a64_nop);
        ld::u32_store(p + 28, a64_nop);
    }
    for (uint32_t i = 0; i < ctx->dyn.plts.n; i++) {
        uint64_t off = ld::dyn_plt_offset(ctx, i), eva = pva + off,
                 slot = gva + 8 * (reserved + static_cast<uint64_t>(i));
        uint8_t *e = p + off;

        ld::u32_store(e, a64_adrp_x16(slot, eva));
        ld::u32_store(e + 4, a64_ldr_x17(slot));
        ld::u32_store(e + 8, a64_add_x16(slot));
        ld::u32_store(e + 12, a64_br_x17);
        ld::u64_store(gp + 8 * (reserved + static_cast<uint64_t>(i)), pva);
        jr[i].r_offset = slot;
        jr[i].r_info =
            static_cast<uint64_t>(
                ctx->symbols.globals[ctx->dyn.plts.v[i]].dynamic_index)
                << 32 |
            ld::dyn_reloc_type(ctx, ld::DynRelocKind::JumpSlot);
        jr[i].r_addend = 0;
    }
    /* the ifuncs: the same entry, its slot filled by an IRELATIVE relocation (addend: the resolver) */
    for (uint32_t k = 0; k < ctx->dyn.ifuncs.n; k++) {
        const ld::DynIfunc &f = ctx->dyn.ifuncs.v[k];
        uint32_t i = ctx->dyn.plts.n + k;
        uint64_t off = ld::dyn_plt_offset(ctx, i), eva = pva + off,
                 slot = gva + 8 * (reserved + static_cast<uint64_t>(i)),
                 resolver = 0;
        uint8_t *e = p + off;

        if (f.object == LD_NONE) {
            resolver = ld::global_symbol_address(ctx, f.symbol);
        } else {
            const ld::Object *o = ctx->inputs.objects.v[f.object];

            resolver = ld::input_section_address(
                ctx, o->first_input_section + o->symbols[f.symbol].st_shndx,
                o->symbols[f.symbol].st_value);
        }
        ld::u32_store(e, a64_adrp_x16(slot, eva));
        ld::u32_store(e + 4, a64_ldr_x17(slot));
        ld::u32_store(e + 8, a64_add_x16(slot));
        ld::u32_store(e + 12, a64_br_x17);
        ld::u64_store(gp + 8 * (reserved + static_cast<uint64_t>(i)), 0);
        jr[i].r_offset = slot;
        jr[i].r_info = ld::dyn_reloc_type(ctx, ld::DynRelocKind::Irelative);
        jr[i].r_addend = static_cast<int64_t>(resolver);
    }
}

} // namespace ld
