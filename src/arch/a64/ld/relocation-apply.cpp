/* arm64 relocation application: values into instruction fields, range checks, .rela.dyn (a part of the ELF linker, ld/ld-internal.h) */

#include "../../../ld/ld-internal.h"

namespace ld
{

static void a64_ld_instruction_immediate_store(uint8_t *loc, uint32_t mask,
                                               uint32_t v)
{
    ld::u32_store(loc, (ld::u32_load(loc) & ~mask) | v);
}

VPRIV int a64_ld_relocation_error_report(ld::Context *ctx, const ld::Object *o,
                                         const ld::InputSection *is,
                                         const ld::ElfRela *rl,
                                         const char *what, int64_t v)
{
    ld::error_report(ctx, "%s:(%s+0x%llx): relocation %u %s (value 0x%llx)",
                     o->path, is->name,
                     static_cast<unsigned long long>(rl->r_offset),
                     static_cast<unsigned>(rl->r_info), what,
                     static_cast<unsigned long long>(v));
    return 0;
}

VPRIV bool value_fits_signed(int64_t v, int bits)
{
    return v >= -(INT64_C(1) << (bits - 1)) && v < (INT64_C(1) << (bits - 1));
}
/* checkIntUInt: representable as either signed or unsigned */
static bool value_fits_signed_or_unsigned(int64_t v, int bits)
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

/* a reference to an ifunc defined in the link goes to its PLT entry */
static void a64_ld_ifunc_target(ld::Context *ctx, const ld::Object *o,
                                uint32_t symi, bool alloc, int64_t addend,
                                ld::RelocationTarget *t)
{
    uint64_t plt = 0;

    if (!alloc || !ctx->dyn.ifuncs.n)
        return;
    if (symi < o->first_global_index) {
        plt = ld::a64_ifunc_plt_local(ctx, o, symi);
    } else {
        plt = ld::a64_ifunc_plt_global(
            ctx, o->global_slots[symi - o->first_global_index]);
    }
    if (!plt)
        return;
    t->is_undefined = t->is_absolute = false;
    t->symbol_address = plt;
    t->address = plt + static_cast<uint64_t>(addend);
}

VPRIV void a64_ld_input_section_relocate(ld::Context *ctx, uint32_t si,
                                         uint8_t *buf)
{
    ld::InputSection *is = &ctx->inputs.sections.v[si];
    ld::Object *o = ctx->inputs.objects.v[is->object];
    uint64_t secva = ld::input_section_address(ctx, si, 0);
    ld::ElfRela *dyn;
    if (ctx->relocations.rela_dyn_buffer) {
        dyn = ctx->relocations.rela_dyn_buffer + is->first_dynamic_relocation;
    } else {
        dyn = nullptr;
    }
    uint32_t nd = 0;
    bool alloc_ = is->flags & ld::ShfAlloc;
    ld::RelocationTarget t, t2;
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
        uint64_t P = secva + rl->r_offset;
        if (rl->r_offset >= is->size + (type == ld::RAarch64None)) {
            ld::error_report(ctx, "%s:(%s): relocation offset out of range",
                             o->path, is->name);
            continue;
        }
        ld::relocation_target_final_find(ctx, o, symi, rl->r_addend, &t);
        a64_ld_ifunc_target(ctx, o, symi, alloc_, rl->r_addend, &t);
        ld::GlobalSymbol *imported = ld::dyn_imported(ctx, o, symi);
        if (imported && imported->state == ld::LdSymbolStateUndefined &&
            imported->needplt && type != ld::RAarch64AdrGotPage &&
            type != ld::RAarch64Ld64GotLo12Nc) {
            /* a call to a symbol of a shared object: its PLT entry */
            t.is_undefined = t.is_absolute = false;
            t.symbol_address = ld::dyn_plt_va(ctx, imported);
            t.address = t.symbol_address + static_cast<uint64_t>(rl->r_addend);
        }
        int64_t v;
        switch (type) {
        case ld::RAarch64None:
            break;
        case ld::RAarch64Abs64:
            if (imported && alloc_ && (is->flags & ld::ShfWrite) && dyn) {
                /* symbolic: the loader's lookup */
                dyn[nd].r_offset = P;
                dyn[nd].r_info =
                    static_cast<uint64_t>(imported->dynamic_index) << 32 |
                    ld::dyn_reloc_type(ctx, ld::DynRelocKind::Abs64);
                dyn[nd].r_addend = rl->r_addend;
                nd++;
                ld::u64_store(loc, t.address);
            } else if (ctx->relocations.pic && alloc_ && !t.is_absolute) {
                dyn[nd].r_offset = P;
                dyn[nd].r_info = ld::RAarch64Relative;
                dyn[nd].r_addend = static_cast<int64_t>(t.address);
                nd++;
                if (!ctx->options.no_apply_dynamic_relocations)
                    ld::u64_store(loc, t.address);
            } else {
                ld::u64_store(loc, t.address);
            }
            break;
        case ld::RAarch64Abs32:
            v = static_cast<int64_t>(t.address);
            if (!ld::value_fits_signed_or_unsigned(v, 32))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            ld::u32_store(loc, static_cast<uint32_t>(v));
            break;
        case ld::RAarch64Abs16: {
            v = static_cast<int64_t>(t.address);
            auto x = static_cast<uint16_t>(v);
            memcpy(loc, &x, 2);
            break;
        }
        case ld::RAarch64Prel64:
            ld::u64_store(loc, t.address - P);
            break;
        case ld::RAarch64Prel32:
            v = static_cast<int64_t>(t.address - P);
            if (!ld::value_fits_signed_or_unsigned(v, 32))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            ld::u32_store(loc, static_cast<uint32_t>(v));
            break;
        case ld::RAarch64Prel16: {
            v = static_cast<int64_t>(t.address - P);
            auto x = static_cast<uint16_t>(v);
            memcpy(loc, &x, 2);
            break;
        }
        case ld::RAarch64Call26:
        case ld::RAarch64Jump26: {
            uint32_t th;
            if (is->thunked) {
                th = ld::a64_ld_thunk_relocation_find(ctx, si, r);
            } else {
                th = LD_NONE;
            }
            uint64_t dst;
            if (th != LD_NONE) {
                dst = ld::a64_ld_thunk_address(ctx, th);
            } else {
                dst = t.address;
            }
            if (t.is_undefined && th == LD_NONE)
                dst = P + 4; /* undefined weak: next instruction */
            v = static_cast<int64_t>(dst - P);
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
                    uint32_t adrp = ld::u32_load(loc),
                             add = ld::u32_load(buf + r2->r_offset);
                    uint32_t rd = adrp & 0x1f;
                    if ((adrp & 0x9f000000) == 0x90000000 &&
                        (add & 0xffc00000) == 0x91000000 &&
                        rd == (add & 0x1f) && rd == ((add >> 5) & 0x1f)) {
                        ld::relocation_target_final_find(
                            ctx, o, r2->r_info >> 32, 0, &t2);
                        a64_ld_ifunc_target(ctx, o, r2->r_info >> 32, alloc_, 0,
                                            &t2);
                        auto d = static_cast<int64_t>(t2.symbol_address -
                                                      (secva + r2->r_offset));
                        if (d >= -1024 * 1024 && d < 1024 * 1024 &&
                            !t2.is_undefined) {
                            ld::u32_store(loc, 0xd503201f);
                            uint32_t adr = 0x10000000 | rd;
                            adr |= (static_cast<uint32_t>(d) & 3) << 29;
                            adr |= ((static_cast<uint32_t>(d >> 2)) & 0x7ffff)
                                   << 5;
                            ld::u32_store(buf + r2->r_offset, adr);
                            r++;
                            break;
                        }
                    }
                }
            }
            v = static_cast<int64_t>((t.address & ~0xfffULL) - (P & ~0xfffULL));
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
                uint32_t adrp = ld::u32_load(loc),
                         ldr = rl->r_offset + 4 < is->size
                                   ? ld::u32_load(loc + 4)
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
                                                   (P & ~0xfffULL));
                    auto d = static_cast<int64_t>(t.address - (P + 4));
                    if (ld::value_fits_signed(pg, 33)) {
                        if (d >= -1024 * 1024 && d < 1024 * 1024) {
                            ld::u32_store(loc, 0xd503201f);
                            ld::u32_store(
                                loc + 4,
                                0x10000000 | rd |
                                    (static_cast<uint32_t>(d) & 3) << 29 |
                                    ((static_cast<uint32_t>(d >> 2)) & 0x7ffff)
                                        << 5);
                        } else {
                            uint64_t imm = static_cast<uint64_t>(pg) >> 12;
                            ld::u32_store(loc,
                                          0x90000000 | rd |
                                              static_cast<uint32_t>(
                                                  (imm & 3) << 29 |
                                                  ((imm >> 2) & 0x7ffff) << 5));
                            ld::u32_store(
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
            uint64_t selected;
            if (symi < o->first_global_index) {
                selected = o->local_got_index[symi];
            } else {
                selected =
                    ctx->symbols
                        .globals[o->global_slots[symi - o->first_global_index]]
                        .got_index;
            }
            uint64_t slot =
                ld::input_section_address(ctx, ctx->output.got_section,
                                          8 * static_cast<uint64_t>(selected));
            if (type == ld::RAarch64Ld64GotLo12Nc) {
                a64_ld_instruction_immediate_store(
                    loc, 0xfffu << 10,
                    static_cast<uint32_t>((slot & 0xfff) >> 3) << 10);
                break;
            }
            v = static_cast<int64_t>((slot & ~0xfffULL) - (P & ~0xfffULL));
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
            v = static_cast<int64_t>(t.address - P);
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
            ld::u64_store(loc, t.address - ctx->layout.tls_start);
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
            ld::u32_store(loc, 0xd2a00000u | (ld::u32_load(loc) & 0x1f) |
                                   static_cast<uint32_t>((v >> 16) & 0xffff)
                                       << 5);
            break;
        case ld::RAarch64TlsieLd64GottprelLo12Nc:
            v = a64_ld_tls_offset(ctx, t);
            ld::u32_store(loc, 0xf2800000u | (ld::u32_load(loc) & 0x1f) |
                                   static_cast<uint32_t>(v & 0xffff) << 5);
            break;
        case ld::RAarch64TlsdescAdrPage21: /* movz x0, #hi, lsl 16 */
            v = a64_ld_tls_offset(ctx, t);
            ld::u32_store(loc, 0xd2a00000u |
                                   static_cast<uint32_t>((v >> 16) & 0xffff)
                                       << 5);
            break;
        case ld::RAarch64TlsdescLd64Lo12: /* movk x0, #lo */
            v = a64_ld_tls_offset(ctx, t);
            ld::u32_store(loc, 0xf2800000u | static_cast<uint32_t>(v & 0xffff)
                                                 << 5);
            break;
        case ld::RAarch64TlsdescAddLo12:
        case ld::RAarch64TlsdescCall:
            ld::u32_store(loc, 0xd503201fu);
            break;
        case ld::RAarch64AddAbsLo12Nc:
            a64_ld_instruction_immediate_store(
                loc, 0xfffu << 10,
                static_cast<uint32_t>(t.address & 0xfff) << 10);
            break;
        case ld::RAarch64Ldst8AbsLo12Nc:
            a64_ld_instruction_immediate_store(
                loc, 0xfffu << 10,
                static_cast<uint32_t>(t.address & 0xfff) << 10);
            break;
        case ld::RAarch64Ldst16AbsLo12Nc:
        case ld::RAarch64Ldst32AbsLo12Nc:
        case ld::RAarch64Ldst64AbsLo12Nc:
        case ld::RAarch64Ldst128AbsLo12Nc: {
            int sh;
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
            v = static_cast<int64_t>(t.address - P);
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
