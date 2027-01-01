/*
 * arm64 dynamic executables and shared objects (glibc): what a relocation
 * against a symbol of another module, or one it may replace, needs (a PLT entry, a copy, a dynamic relocation) and the
 * PLT itself, as lld's AArch64 target writes it.  Part of ld/ld.cpp; the
 * shared machinery (.dynsym, versions, .dynamic, copies) is
 * ld/dynamic-executable.cpp.
 */
module;

#include <atomic>
#include <stdint.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* what a relocation against an imported symbol needs; returns its dynamic relocations (an ABS64 in writable data) */
uint32_t a64_dyn_scan_reloc(ld::Context *ctx, const ld::Object *o,
                            const ld::InputSection *is, const ld::ElfRela *rl)
{
    auto type = static_cast<uint32_t>(rl->r_info);
    uint32_t symi = rl->r_info >> 32;
    ld::GlobalSymbol *s = ld::dyn_imported(ctx, o, symi);

    if (!(is->flags & ld::ShfAlloc))
        return 0;
    ld::ifunc_reference_note(ctx, o, symi);
    if (!s)
        return 0;
    bool func = s->type == ld::SttFunc || s->type == 10 /* STT_GNU_IFUNC */;

    if (ctx->dyn.shlib)
        switch (type) {
        case ld::RAarch64Call26:
        case ld::RAarch64Jump26:
            std::atomic_store_explicit(&s->needplt, 1,
                                       std::memory_order_relaxed);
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
        case ld::RAarch64LdPrelLo19:
            ld::error_report(
                ctx,
                "%s:(%s+0x%llx): relocation %u against %s cannot be used in a "
                "shared object; recompile with -fPIC",
                o->path, is->name,
                static_cast<unsigned long long>(rl->r_offset), type,
                ld::global_name(ctx,
                                o->global_slots[symi - o->first_global_index]));
            return 0;
        default:
            return 0; /* the GOT and TLS relocations: the scan's; an address's low bits: with its page */
        }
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
        return 0; /* the GOT relocations: the scan's needs_got, a GLOB_DAT or TPREL64 */
    }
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
void a64_dyn_plt_write(ld::Context *ctx)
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
        common::vbytes_store_u32(p, a64_stp_x16_x30);
        common::vbytes_store_u32(p + 4, a64_adrp_x16(gva + 16, pva + 4));
        common::vbytes_store_u32(p + 8, a64_ldr_x17(gva + 16));
        common::vbytes_store_u32(p + 12, a64_add_x16(gva + 16));
        common::vbytes_store_u32(p + 16, a64_br_x17);
        common::vbytes_store_u32(p + 20, a64_nop);
        common::vbytes_store_u32(p + 24, a64_nop);
        common::vbytes_store_u32(p + 28, a64_nop);
    }
    for (uint32_t i = 0; i < ctx->dyn.plts.size(); i++) {
        uint64_t off = ld::dyn_plt_offset(ctx, i), eva = pva + off,
                 slot = gva + 8 * (reserved + static_cast<uint64_t>(i));
        uint8_t *e = p + off;

        common::vbytes_store_u32(e, a64_adrp_x16(slot, eva));
        common::vbytes_store_u32(e + 4, a64_ldr_x17(slot));
        common::vbytes_store_u32(e + 8, a64_add_x16(slot));
        common::vbytes_store_u32(e + 12, a64_br_x17);
        common::vbytes_store_u64(gp + 8 * (reserved + static_cast<uint64_t>(i)),
                                 pva);
        jr[i].r_offset = slot;
        jr[i].r_info = static_cast<uint64_t>(
                           ctx->symbols.globals[ctx->dyn.plts[i]].dynamic_index)
                           << 32 |
                       ld::dyn_reloc_type(ctx, ld::DynRelocKind::JumpSlot);
        jr[i].r_addend = 0;
    }
    /* the ifuncs: the same entry, its slot filled by an IRELATIVE relocation (addend: the resolver) */
    for (uint32_t k = 0; k < ctx->dyn.ifuncs.size(); k++) {
        uint32_t i = ctx->dyn.plts.size() + k;
        uint64_t off = ld::dyn_plt_offset(ctx, i), eva = pva + off,
                 slot = gva + 8 * (reserved + static_cast<uint64_t>(i));
        uint8_t *e = p + off;

        common::vbytes_store_u32(e, a64_adrp_x16(slot, eva));
        common::vbytes_store_u32(e + 4, a64_ldr_x17(slot));
        common::vbytes_store_u32(e + 8, a64_add_x16(slot));
        common::vbytes_store_u32(e + 12, a64_br_x17);
        ld::ifunc_slot_write(ctx, ctx->dyn.ifuncs[k],
                             gp + 8 * (reserved + static_cast<uint64_t>(i)),
                             slot, &jr[i]);
    }
}

} // namespace ld

} // extern "C++"
