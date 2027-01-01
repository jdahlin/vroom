/* arm64 relocation application: values into instruction fields, range checks, .rela.dyn (a part of the ELF linker, ld/internal.cppm) */
module;

#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

static void a64_ld_instruction_immediate_store(uint8_t *loc, uint32_t mask,
                                               uint32_t v)
{
    common::vbytes_store_u32(loc, (common::vbytes_load_u32(loc) & ~mask) | v);
}

int a64_ld_relocation_error_report(ld::Context *ctx, const ld::Object *o,
                                   const ld::InputSection *is,
                                   const ld::ElfRela *rl, const char *what,
                                   int64_t v)
{
    ld::error_report(ctx, "%s:(%s+0x%llx): relocation %u %s (value 0x%llx)",
                     o->path, is->name,
                     static_cast<unsigned long long>(rl->r_offset),
                     static_cast<unsigned>(rl->r_info), what,
                     static_cast<unsigned long long>(v));
    return 0;
}

bool value_fits_signed(int64_t v, int bits)
{
    return v >= -(INT64_C(1) << (bits - 1)) && v < (INT64_C(1) << (bits - 1));
}
/* checkIntUInt: representable as either signed or unsigned */
bool value_fits_signed_or_unsigned(int64_t v, int bits)
{
    return ld::value_fits_signed(v, bits) ||
           static_cast<uint64_t>(v) < (UINT64_C(1) << bits);
}

/* a thread-local's offset from the thread pointer; a weak undefined one (libc.a's setlocale) has none: 0 */
static int64_t a64_ld_tls_offset(const ld::Context *ctx,
                                 const ld::RelocationTarget &t)
{
    if (t.is_undefined)
        return 0;
    return static_cast<int64_t>(t.address - ctx->layout.tls_thread_pointer);
}

/* a thread-local access by its slot in .got: a descriptor, or the variable's offset from the
   thread pointer, to which an executable's TLSDESC sequence relaxes (lld's relaxTlsGdToIe) */
static void a64_ld_tls_slot_relocate(ld::Context *ctx, const ld::Object *o,
                                     const ld::InputSection *is,
                                     const ld::ElfRela *rl, uint8_t *loc,
                                     uint64_t p)
{
    const auto type = static_cast<uint32_t>(rl->r_info);
    const uint32_t symi = rl->r_info >> 32;
    const bool descriptor = a64_ld_tls_access(type) == TlsAccess::Descriptor;
    const bool relaxed = descriptor && !ctx->dyn.shlib;
    uint64_t index = 0;

    if (symi < o->first_global_index) {
        index =
            descriptor ? o->local_tlsgd_index[symi] : o->local_got_index[symi];
    } else {
        const ld::GlobalSymbol &s =
            ctx->symbols.globals[o->global_slots[symi - o->first_global_index]];
        index = descriptor && !relaxed ? s.tlsgd_index : s.got_index;
    }
    const uint64_t slot =
        ld::input_section_address(ctx, ctx->output.got_section, 8 * index);
    switch (type) {
    case ld::RAarch64TlsieAdrGottprelPage21:
    case ld::RAarch64TlsdescAdrPage21: {
        const auto v =
            static_cast<int64_t>((slot & ~0xfffULL) - (p & ~0xfffULL));
        if (!ld::value_fits_signed(v, 33))
            ld::a64_ld_relocation_error_report(ctx, o, is, rl, "out of range",
                                               v);
        const uint64_t imm = static_cast<uint64_t>(v) >> 12;
        a64_ld_instruction_immediate_store(
            loc, (3u << 29) | (0x7ffffu << 5),
            static_cast<uint32_t>((imm & 3) << 29 | ((imm >> 2) & 0x7ffff)
                                                        << 5));
        break;
    }
    case ld::RAarch64TlsdescLd64Lo12:
        if (relaxed)
            common::vbytes_store_u32(loc,
                                     0xf9400000u); /* ldr x0, [x0, #slot] */
        [[fallthrough]];
    case ld::RAarch64TlsieLd64GottprelLo12Nc:
        a64_ld_instruction_immediate_store(
            loc, 0xfffu << 10,
            static_cast<uint32_t>((slot & 0xfff) >> 3) << 10);
        break;
    case ld::RAarch64TlsdescAddLo12:
        if (relaxed)
            common::vbytes_store_u32(loc, 0xd503201fu);
        else
            a64_ld_instruction_immediate_store(
                loc, 0xfffu << 10, static_cast<uint32_t>(slot & 0xfff) << 10);
        break;
    default: /* RAarch64TlsdescCall */
        if (relaxed)
            common::vbytes_store_u32(loc, 0xd503201fu);
        break;
    }
}

void a64_ld_input_section_relocate(ld::Context *ctx, uint32_t si, uint8_t *buf)
{
    ld::InputSection *is = &ctx->inputs.sections[si];
    ld::Object *o = ctx->inputs.objects[is->object];
    uint64_t secva = ld::input_section_address(ctx, si, 0);
    ld::ElfRela *dyn = nullptr;
    if (ctx->relocations.rela_dyn_buffer) {
        dyn = ctx->relocations.rela_dyn_buffer + is->first_dynamic_relocation;
    } else {
        dyn = nullptr;
    }
    uint32_t nd = 0;
    bool alloc_ = is->flags & ld::ShfAlloc;
    ld::RelocationTarget t{}, t2{};
    /* lld AArch64Relaxer (safeToRelaxAdrpLdr): ADRP+LDR GOT pairs relax only if
	   every GOT_PAGE of the section is followed by its LO12 */
    bool got_relax = false;
    if (ctx->options.relax) {
        uint32_t r = 0;

        for (; r < is->rela_count; r++) {
            auto ty = static_cast<uint32_t>(is->rela[r].r_info);

            if (ty == ld::RAarch64AdrGotPage) {
                if (r + 1 < is->rela_count &&
                    static_cast<uint32_t>(is->rela[r + 1].r_info) ==
                        ld::RAarch64Ld64GotLo12Nc) {
                    r++;
                    continue;
                }
                break;
            }
            if (ty == ld::RAarch64Ld64GotLo12Nc)
                break;
        }
        got_relax = r == is->rela_count;
    }
    for (uint32_t r = 0; r < is->rela_count; r++) {
        const ld::ElfRela *rl = &is->rela[r];
        uint32_t type = static_cast<uint32_t>(rl->r_info),
                 symi = rl->r_info >> 32;
        uint8_t *loc = buf + rl->r_offset;
        uint64_t p = secva + rl->r_offset;
        if (rl->r_offset >= is->size + (type == ld::RAarch64None)) {
            ld::error_report(ctx, "%s:(%s): relocation offset out of range",
                             o->path, is->name);
            continue;
        }
        ld::relocation_target_final_find(ctx, o, symi, rl->r_addend, &t);
        if (auto dropped = ld::dropped_target_value(is, t)) {
            if (type == ld::RAarch64Abs64 || type == ld::RAarch64TlsDtprel64) {
                common::vbytes_store_u64(loc, *dropped);
                continue;
            }
            if (type == ld::RAarch64Abs32) {
                common::vbytes_store_u32(loc, static_cast<uint32_t>(*dropped));
                continue;
            }
        }
        ld::ifunc_target_set(ctx, o, symi, alloc_, rl->r_addend, &t);
        ld::GlobalSymbol *imported = ld::dyn_imported(ctx, o, symi);
        const bool call =
            type == ld::RAarch64Call26 || type == ld::RAarch64Jump26;
        if (imported && imported->needplt &&
            (call || (imported->state == ld::LdSymbolStateUndefined &&
                      type != ld::RAarch64AdrGotPage &&
                      type != ld::RAarch64Ld64GotLo12Nc))) {
            /* a call to a symbol of another module, or one it may replace: its PLT entry */
            t.is_undefined = t.is_absolute = false;
            t.symbol_address = ld::dyn_plt_va(ctx, imported);
            t.address = t.symbol_address + static_cast<uint64_t>(rl->r_addend);
        }
        int64_t v = 0;
        if (alloc_ && type != ld::RAarch64TlsDtprel64 &&
            a64_ld_tls_access(type) != TlsAccess::None &&
            (ctx->dyn.shlib || imported)) {
            a64_ld_tls_slot_relocate(ctx, o, is, rl, loc, p);
            continue;
        }
        switch (type) {
        case ld::RAarch64None:
            break;
        case ld::RAarch64Abs64:
            if (imported && alloc_ && (is->flags & ld::ShfWrite) && dyn) {
                /* symbolic: the loader's lookup */
                dyn[nd].r_offset = p;
                dyn[nd].r_info =
                    static_cast<uint64_t>(imported->dynamic_index) << 32 |
                    ld::dyn_reloc_type(ctx, ld::DynRelocKind::Abs64);
                dyn[nd].r_addend = rl->r_addend;
                nd++;
                common::vbytes_store_u64(loc, t.address);
            } else if (ctx->relocations.pic && alloc_ && !t.is_absolute) {
                dyn[nd].r_offset = p;
                dyn[nd].r_info = ld::RAarch64Relative;
                dyn[nd].r_addend = static_cast<int64_t>(t.address);
                nd++;
                if (!ctx->options.no_apply_dynamic_relocations)
                    common::vbytes_store_u64(loc, t.address);
            } else {
                common::vbytes_store_u64(loc, t.address);
            }
            break;
        case ld::RAarch64Abs32:
            v = static_cast<int64_t>(t.address);
            if (!ld::value_fits_signed_or_unsigned(v, 32))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            common::vbytes_store_u32(loc, static_cast<uint32_t>(v));
            break;
        case ld::RAarch64Abs16: {
            v = static_cast<int64_t>(t.address);
            if (!ld::value_fits_signed_or_unsigned(v, 16))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            auto x = static_cast<uint16_t>(v);
            memcpy(loc, &x, 2);
            break;
        }
        case ld::RAarch64Prel64:
            common::vbytes_store_u64(loc, t.address - p);
            break;
        case ld::RAarch64Prel32:
            v = static_cast<int64_t>(t.address - p);
            if (!ld::value_fits_signed_or_unsigned(v, 32))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            common::vbytes_store_u32(loc, static_cast<uint32_t>(v));
            break;
        case ld::RAarch64Prel16: {
            v = static_cast<int64_t>(t.address - p);
            if (!ld::value_fits_signed_or_unsigned(v, 16))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            auto x = static_cast<uint16_t>(v);
            memcpy(loc, &x, 2);
            break;
        }
        case ld::RAarch64Call26:
        case ld::RAarch64Jump26: {
            uint32_t th = 0;
            if (is->thunked) {
                th = ld::a64_ld_thunk_relocation_find(ctx, si, r);
            } else {
                th = LD_NONE;
            }
            uint64_t dst = 0;
            if (th != LD_NONE) {
                dst = ld::a64_ld_thunk_address(ctx, th);
            } else {
                dst = t.address;
            }
            if (t.is_undefined && th == LD_NONE)
                dst = p + 4; /* undefined weak: next instruction */
            v = static_cast<int64_t>(dst - p);
            if (v & 3)
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "misaligned branch", v);
            if (!ld::value_fits_signed(v, 28))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            a64_ld_instruction_immediate_store(
                loc, 0x03ffffff, (static_cast<uint64_t>(v) & 0x0ffffffc) >> 2);
            break;
        }
        case ld::RAarch64AdrPrelPgHi21: {
            if (ctx->options.relax && r + 1 < is->rela_count) {
                const ld::ElfRela *r2 = &is->rela[r + 1];
                if (static_cast<uint32_t>(r2->r_info) ==
                        ld::RAarch64AddAbsLo12Nc &&
                    rl->r_offset + 4 == r2->r_offset &&
                    (rl->r_info >> 32) == (r2->r_info >> 32) &&
                    rl->r_addend == 0 && r2->r_addend == 0) {
                    uint32_t adrp = common::vbytes_load_u32(loc),
                             add = common::vbytes_load_u32(buf + r2->r_offset);
                    uint32_t rd = adrp & 0x1f;
                    if ((adrp & 0x9f000000) == 0x90000000 &&
                        (add & 0xffc00000) == 0x91000000 &&
                        rd == (add & 0x1f) && rd == ((add >> 5) & 0x1f)) {
                        ld::relocation_target_final_find(
                            ctx, o, r2->r_info >> 32, 0, &t2);
                        ld::ifunc_target_set(ctx, o, r2->r_info >> 32, alloc_,
                                             0, &t2);
                        auto d = static_cast<int64_t>(t2.symbol_address -
                                                      (secva + r2->r_offset));
                        if (d >= -1024 * 1024 && d < 1024 * 1024 &&
                            !t2.is_undefined) {
                            common::vbytes_store_u32(loc, 0xd503201f);
                            uint32_t adr = 0x10000000 | rd;
                            adr |= (static_cast<uint32_t>(d) & 3) << 29;
                            adr |= ((static_cast<uint32_t>(d >> 2)) & 0x7ffff)
                                   << 5;
                            common::vbytes_store_u32(buf + r2->r_offset, adr);
                            r++;
                            break;
                        }
                    }
                }
            }
            v = static_cast<int64_t>((t.address & ~0xfffULL) - (p & ~0xfffULL));
            if (!ld::value_fits_signed(v, 33))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            uint64_t imm = static_cast<uint64_t>(v) >> 12;
            a64_ld_instruction_immediate_store(
                loc, (3u << 29) | (0x7ffffu << 5),
                static_cast<uint32_t>((imm & 3) << 29 | ((imm >> 2) & 0x7ffff)
                                                            << 5));
            break;
        }
        case ld::RAarch64AdrGotPage:
            /* lld tryRelaxAdrpLdr: adrp+ldr of a non-preemptible symbol's slot ->
			 * adrp+add, then tryRelaxAdrpAdd: nop+adr when within 1 MB.  Under
			 * -shared a global is preemptible unless -Bsymbolic (the kernel's
			 * vmlinux and vDSO links; hidden globals are not relaxed there yet) */
            if (got_relax &&
                (!ctx->options.shared || ctx->options.bsymbolic ||
                 !t.is_global) &&
                r + 1 < is->rela_count) {
                const ld::ElfRela *r2 = &is->rela[r + 1];
                uint32_t adrp = common::vbytes_load_u32(loc),
                         ldr = rl->r_offset + 4 < is->size
                                   ? common::vbytes_load_u32(loc + 4)
                                   : 0;
                uint32_t rd = adrp & 0x1f;
                if (static_cast<uint32_t>(r2->r_info) ==
                        ld::RAarch64Ld64GotLo12Nc &&
                    rl->r_offset + 4 == r2->r_offset &&
                    (rl->r_info >> 32) == (r2->r_info >> 32) &&
                    rl->r_addend == 0 && r2->r_addend == 0 && !t.is_undefined &&
                    !t.is_absolute && (ldr & 0xffc00000) == 0xf9400000 &&
                    rd == (ldr & 0x1f) && rd == ((ldr >> 5) & 0x1f)) {
                    auto pg = static_cast<int64_t>((t.address & ~0xfffULL) -
                                                   (p & ~0xfffULL));
                    auto d = static_cast<int64_t>(t.address - (p + 4));
                    if (ld::value_fits_signed(pg, 33)) {
                        if (d >= -1024 * 1024 && d < 1024 * 1024) {
                            common::vbytes_store_u32(loc, 0xd503201f);
                            common::vbytes_store_u32(
                                loc + 4,
                                0x10000000 | rd |
                                    (static_cast<uint32_t>(d) & 3) << 29 |
                                    ((static_cast<uint32_t>(d >> 2)) & 0x7ffff)
                                        << 5);
                        } else {
                            uint64_t imm = static_cast<uint64_t>(pg) >> 12;
                            common::vbytes_store_u32(
                                loc, 0x90000000 | rd |
                                         static_cast<uint32_t>(
                                             (imm & 3) << 29 |
                                             ((imm >> 2) & 0x7ffff) << 5));
                            common::vbytes_store_u32(
                                loc + 4,
                                0x91000000 | rd | rd << 5 |
                                    static_cast<uint32_t>(t.address & 0xfff)
                                        << 10);
                        }
                        r++;
                        break;
                    }
                }
            }
            [[fallthrough]];
        case ld::RAarch64Ld64GotLo12Nc: {
            uint64_t selected = 0;
            if (symi < o->first_global_index) {
                selected = o->local_got_index[symi];
            } else {
                selected =
                    ctx->symbols
                        .globals[o->global_slots[symi - o->first_global_index]]
                        .got_index;
            }
            uint64_t slot = ld::input_section_address(
                ctx, ctx->output.got_section, 8 * selected);
            if (type == ld::RAarch64Ld64GotLo12Nc) {
                a64_ld_instruction_immediate_store(
                    loc, 0xfffu << 10,
                    static_cast<uint32_t>((slot & 0xfff) >> 3) << 10);
                break;
            }
            v = static_cast<int64_t>((slot & ~0xfffULL) - (p & ~0xfffULL));
            if (!ld::value_fits_signed(v, 33))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            uint64_t imm = static_cast<uint64_t>(v) >> 12;
            a64_ld_instruction_immediate_store(
                loc, (3u << 29) | (0x7ffffu << 5),
                static_cast<uint32_t>((imm & 3) << 29 | ((imm >> 2) & 0x7ffff)
                                                            << 5));
            break;
        }
        case ld::RAarch64AdrPrelLo21:
            v = static_cast<int64_t>(t.address - p);
            if (!ld::value_fits_signed(v, 21))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            a64_ld_instruction_immediate_store(
                loc, (3u << 29) | (0x7ffffu << 5),
                static_cast<uint32_t>(
                    (static_cast<uint64_t>(v) & 3) << 29 |
                    ((static_cast<uint64_t>(v) >> 2) & 0x7ffff) << 5));
            break;
        /* a thread-local's offset in the thread block (-g's location) */
        case ld::RAarch64TlsDtprel64:
            common::vbytes_store_u64(loc, t.address - ctx->layout.tls_start);
            break;
        case ld::RAarch64TlsleAddTprelHi12:
            v = a64_ld_tls_offset(ctx, t);
            if (!ctx->layout.has_tls || v < 0 || v >= 1 << 24)
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "out of range (TLS offset)", v);
            a64_ld_instruction_immediate_store(
                loc, 0xfffu << 10,
                static_cast<uint32_t>((v >> 12) & 0xfff) << 10);
            break;
        case ld::RAarch64TlsleAddTprelLo12:
        case ld::RAarch64TlsleAddTprelLo12Nc:
            v = a64_ld_tls_offset(ctx, t);
            if (type == ld::RAarch64TlsleAddTprelLo12 &&
                (v < 0 || v >= 1 << 12))
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "out of range (TLS offset)", v);
            a64_ld_instruction_immediate_store(
                loc, 0xfffu << 10, static_cast<uint32_t>(v & 0xfff) << 10);
            break;
        /* lld relaxTlsIeToLe / relaxTlsGdToLe: movz/movk of the offset, nops */
        case ld::RAarch64TlsieAdrGottprelPage21:
            v = a64_ld_tls_offset(ctx, t);
            common::vbytes_store_u32(
                loc, 0xd2a00000u | (common::vbytes_load_u32(loc) & 0x1f) |
                         static_cast<uint32_t>((v >> 16) & 0xffff) << 5);
            break;
        case ld::RAarch64TlsieLd64GottprelLo12Nc:
            v = a64_ld_tls_offset(ctx, t);
            common::vbytes_store_u32(
                loc, 0xf2800000u | (common::vbytes_load_u32(loc) & 0x1f) |
                         static_cast<uint32_t>(v & 0xffff) << 5);
            break;
        case ld::RAarch64TlsdescAdrPage21: /* movz x0, #hi, lsl 16 */
            v = a64_ld_tls_offset(ctx, t);
            common::vbytes_store_u32(
                loc, 0xd2a00000u | static_cast<uint32_t>((v >> 16) & 0xffff)
                                       << 5);
            break;
        case ld::RAarch64TlsdescLd64Lo12: /* movk x0, #lo */
            v = a64_ld_tls_offset(ctx, t);
            common::vbytes_store_u32(
                loc, 0xf2800000u | static_cast<uint32_t>(v & 0xffff) << 5);
            break;
        case ld::RAarch64TlsdescAddLo12:
        case ld::RAarch64TlsdescCall:
            common::vbytes_store_u32(loc, 0xd503201fu);
            break;
        case ld::RAarch64AddAbsLo12Nc:
        case ld::RAarch64Ldst8AbsLo12Nc:
            a64_ld_instruction_immediate_store(
                loc, 0xfffu << 10,
                static_cast<uint32_t>(t.address & 0xfff) << 10);
            break;
        case ld::RAarch64Ldst16AbsLo12Nc:
        case ld::RAarch64Ldst32AbsLo12Nc:
        case ld::RAarch64Ldst64AbsLo12Nc:
        case ld::RAarch64Ldst128AbsLo12Nc: {
            int sh = 0;
            if (type == ld::RAarch64Ldst16AbsLo12Nc) {
                sh = 1;
            } else if (type == ld::RAarch64Ldst32AbsLo12Nc) {
                sh = 2;
            } else if (type == ld::RAarch64Ldst64AbsLo12Nc) {
                sh = 3;
            } else {
                sh = 4;
            }
            if (t.address & ((1u << sh) - 1))
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "improper alignment",
                    static_cast<int64_t>(t.address));
            a64_ld_instruction_immediate_store(
                loc, 0xfffu << 10,
                static_cast<uint32_t>((t.address & 0xfff) >> sh) << 10);
            break;
        }
        case ld::RAarch64LdPrelLo19:
            v = static_cast<int64_t>(t.address - p);
            if (v & 3)
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "improper alignment", v);
            if (!ld::value_fits_signed(v, 21))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            a64_ld_instruction_immediate_store(
                loc, 0x7ffffu << 5,
                static_cast<uint32_t>((static_cast<uint64_t>(v) & 0x1ffffc)
                                      << 3));
            break;
        default:
            break;
        }
    }
    /* entries are sorted by offset within the section */
    for (uint32_t a = 1; a < nd; a++) {
        ld::ElfRela x = dyn[a];
        uint32_t b = a;
        while (b > 0 && dyn[b - 1].r_offset > x.r_offset) {
            dyn[b] = dyn[b - 1];
            b--;
        }
        dyn[b] = x;
    }
}

} // namespace ld

} // extern "C++"
