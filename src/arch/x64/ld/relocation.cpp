/*
 * x86-64 relocations for vlink (static executables, as ld.lld -static): the
 * scan (GOT slots, what is supported), relaxations and the application.
 * Part of the ELF linker.  lld's decisions:
 *   - PLT32 and PC32 resolve directly (no PLT in a static link, but for an
 *     ifunc's entry: ld/ifunc.cpp);
 *   - [REX_]GOTPCRELX with addend -4 against a defined, non-absolute
 *     symbol relaxes: mov -> lea, call/jmp * -> addr32 call / jmp + nop,
 *     test and the ALU ops (with REX, not PIC) -> their immediate forms;
 *     anything else gets a .got slot;
 *   - initial-exec GOTTPOFF, general-dynamic TLSGD and local-dynamic TLSLD
 *     relax to local-exec (GOTTPOFF and TLSGD of a shared object's variable
 *     to initial-exec);
 *     the thread pointer is the TLS block's end rounded to its alignment
 *     (variant 2): tpoff = va - tls_thread_pointer, dtpoff = va - the block's start.
 */
module;

#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* a [REX_]GOTPCRELX that relaxes, as lld's adjustGotPcExpr (0: no, 1: rip form, 2: immediate form) */
static int x64_ld_got_relaxation_kind(ld::Context *ctx, const ld::Object *o,
                                      const ld::InputSection *is,
                                      const ld::ElfRela *rl,
                                      const ld::RelocationTarget *t)
{
    auto type = static_cast<uint32_t>(rl->r_info);

    if (!ctx->options.relax || rl->r_addend != -4 ||
        (type != RX8664Gotpcrelx && type != RX8664RexGotpcrelx))
        return 0;
    if (t->is_undefined || t->is_absolute || t->discarded || rl->r_offset < 2)
        return 0;
    if (ld::dyn_imported(ctx, o, static_cast<uint32_t>(rl->r_info >> 32)))
        return 0; /* a copy or canonical PLT keeps the GOT slot assigned by the scan */
    {
        const uint8_t *p = is->data + rl->r_offset;
        uint8_t op = p[-2], modrm = p[-1];

        if (op == 0x8b)
            return 1;
        if (op == 0xff && (modrm == 0x15 || modrm == 0x25))
            return 1;
        if (type == RX8664Gotpcrelx || rl->r_offset < 3)
            return 0; /* (the immediate form rewrites the REX byte too) */
        if (ctx->relocations.pic) {
            return 0;
        }
        return 2;
    }
}

/* an initial-exec access that keeps its GOT slot, the variable's offset from
   the thread pointer: another module's variable, and in a shared object its own
   too, whose TLS block the dynamic linker places (lld: only an executable's
   becomes local-exec) */
static bool x64_ld_initial_exec_is_kept(ld::Context *ctx, const ld::Object *o,
                                        uint32_t symi)
{
    return ctx->dyn.shlib || ld::dyn_imported(ctx, o, symi);
}

static bool x64_ld_relocation_needs_got(ld::Context *ctx, const ld::Object *o,
                                        const ld::InputSection *is,
                                        const ld::ElfRela *rl)
{
    auto type = static_cast<uint32_t>(rl->r_info);
    ld::RelocationTarget t{};

    /* lld keeps .got (empty if need be) once a GD/LD sequence is relaxed */
    if (type == RX8664Tlsgd || type == RX8664Tlsld)
        return true;
    if (type == RX8664Gottpoff)
        return x64_ld_initial_exec_is_kept(
            ctx, o, static_cast<uint32_t>(rl->r_info >> 32));
    if (type != RX8664Gotpcrel && type != RX8664Gotpcrelx &&
        type != RX8664RexGotpcrelx)
        return false;
    ld::a64_ld_relocation_target_classify(
        ctx, o, static_cast<uint32_t>(rl->r_info >> 32), &t);
    return !x64_ld_got_relaxation_kind(ctx, o, is, rl, &t);
}

void x64_ld_got_find(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    const ld::InputSection *is = &ctx->inputs.sections[i];

    if (is->kind == ld::LdSectionKindNone || is->object == LD_NONE ||
        std::atomic_load_explicit(&ctx->relocations.got_seen,
                                  std::memory_order_relaxed))
        return;
    for (const auto &rela : is->rela_range())
        if (x64_ld_relocation_needs_got(ctx, ctx->inputs.objects[is->object],
                                        is, &rela)) {
            std::atomic_store(&ctx->relocations.got_seen, true);
            return;
        }
}

void x64_ld_relocation_scan(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::InputSection *is = &ctx->inputs.sections[i];
    if (!is->rela_count || is->kind == ld::LdSectionKindNone ||
        is->object == LD_NONE)
        return;
    uint32_t os =
        ld::input_section_output_section(ctx, static_cast<uint32_t>(i));
    if (os == LD_OUTPUT_SECTION_DISCARD || os == LD_NONE)
        return;
    ld::Object *o = ctx->inputs.objects[is->object];
    ld::RelocationTarget t{};
    uint32_t nd = 0;

    for (uint32_t r = 0; r < is->rela_count; r++) {
        const ld::ElfRela *rl = &is->rela[r];
        uint32_t type = static_cast<uint32_t>(rl->r_info),
                 symi = rl->r_info >> 32;

        if (symi >= o->symbol_count) {
            ld::error_report(ctx, "%s: bad symbol index in relocation",
                             o->path);
            continue;
        }
        ld::a64_ld_relocation_target_classify(ctx, o, symi, &t);
        ld::discarded_reference_check(ctx, is, *rl, t);
        if (is->flags & ld::ShfAlloc)
            ld::ifunc_reference_note(ctx, o, symi);
        if (ctx->dyn.dynexe || ctx->relocations.pic)
            nd += ld::dyn_scan_reloc(ctx, o, is, rl, &t);
        switch (type) {
        case RX8664None:
        case RX866464:
        case RX8664Pc32:
        case RX8664Plt32:
        case RX866432:
        case RX866432s:
        case RX866416:
        case RX8664Pc16:
        case RX86648:
        case RX8664Pc8:
        case RX8664Pc64:
        case RX8664Tpoff32:
        case RX8664Tpoff64:
        case RX8664Dtpoff32:
        case RX8664Dtpoff64:
        case RX8664Gottpoff:
        case RX8664Tlsgd:
        case RX8664Tlsld:
        case RX8664Size32:
        case RX8664Size64:
            if (type == RX8664Gottpoff && symi < o->first_global_index &&
                x64_ld_initial_exec_is_kept(ctx, o, symi)) {
                std::atomic_store(&o->local_needs_got[symi], 1);
                break;
            }
            /* (an executable's general-dynamic access becomes initial-exec) */
            if ((type == RX8664Gottpoff &&
                 x64_ld_initial_exec_is_kept(ctx, o, symi)) ||
                (type == RX8664Tlsgd && !ctx->options.shared &&
                 ld::dyn_imported(ctx, o, symi))) {
                std::atomic_store(
                    &ctx->symbols
                         .globals[o->global_slots[symi - o->first_global_index]]
                         .needs_got,
                    1);
                break;
            }
            if (ctx->options.shared && type == RX8664Tlsgd) {
                /* general dynamic: a pair of .got slots the dynamic linker
                   fills (DTPMOD64, DTPOFF64), and the call to
                   __tls_get_addr stays */
                if (symi < o->first_global_index) {
                    if (o->local_needs_tlsgd)
                        std::atomic_store(&o->local_needs_tlsgd[symi], 1);
                } else {
                    std::atomic_store(
                        &ctx->symbols
                             .globals[o->global_slots[symi -
                                                      o->first_global_index]]
                             .needs_tlsgd,
                        1);
                }
            } else if (ctx->options.shared && type == RX8664Tlsld) {
                std::atomic_store(&ctx->output.tls_ld_needed, 1);
            } else if (ctx->options.shared && type == RX8664Gottpoff)
                ld::error_report(
                    ctx,
                    "%s:(%s+0x%llx): TLS relocation %u in a shared "
                    "object is not supported",
                    o->path, is->name,
                    static_cast<unsigned long long>(rl->r_offset), type);
            break;
        case RX8664Gotpcrel:
        case RX8664Gotpcrelx:
        case RX8664RexGotpcrelx:
            if (x64_ld_relocation_needs_got(ctx, o, is, rl)) {
                if (symi < o->first_global_index)
                    std::atomic_store_explicit(&o->local_needs_got[symi], 1,
                                               std::memory_order_relaxed);
                else
                    std::atomic_store(
                        &ctx->symbols
                             .globals[o->global_slots[symi -
                                                      o->first_global_index]]
                             .needs_got,
                        1);
            }
            break;
        default:
            ld::error_report(
                ctx, "%s:(%s+0x%llx): unsupported relocation type %u", o->path,
                is->name, static_cast<unsigned long long>(rl->r_offset), type);
        }
    }
    is->dynamic_relocation_count = nd;
}

void x64_ld_input_section_relocate(ld::Context *ctx, uint32_t si, uint8_t *buf)
{
    ld::InputSection *is = &ctx->inputs.sections[si];
    ld::Object *o = ctx->inputs.objects[is->object];
    uint64_t secva = ld::input_section_address(ctx, si, 0);
    ld::RelocationTarget t{};
    ld::ElfRela *dyn = nullptr;
    if (ctx->relocations.rela_dyn_buffer && is->dynamic_relocation_count) {
        dyn = ctx->relocations.rela_dyn_buffer + is->first_dynamic_relocation;
    } else {
        dyn = nullptr;
    }
    uint32_t nd = 0;

    for (uint32_t r = 0; r < is->rela_count; r++) {
        const ld::ElfRela *rl = &is->rela[r];
        uint32_t type = static_cast<uint32_t>(rl->r_info),
                 symi = rl->r_info >> 32;
        uint8_t *loc = buf + rl->r_offset;
        uint64_t p = secva + rl->r_offset;
        int64_t v = 0;

        if (rl->r_offset >= is->size + (type == RX8664None)) {
            ld::error_report(ctx, "%s:(%s): relocation offset out of range",
                             o->path, is->name);
            continue;
        }
        ld::relocation_target_final_find(ctx, o, symi, rl->r_addend, &t);
        if (auto dropped = ld::dropped_target_value(is, t)) {
            if (type == RX866464 || type == RX8664Dtpoff64) {
                common::vbytes_store_u64(loc, *dropped);
                continue;
            }
            if (type == RX866432 || type == RX8664Dtpoff32) {
                common::vbytes_store_u32(loc, static_cast<uint32_t>(*dropped));
                continue;
            }
        }
        ld::ifunc_target_set(ctx, o, symi, is->flags & ld::ShfAlloc,
                             rl->r_addend, &t);
        {
            ld::GlobalSymbol *im = ld::dyn_imported(ctx, o, symi);

            if (im && im->needplt &&
                (im->state == ld::LdSymbolStateUndefined ||
                 type == RX8664Plt32)) {
                t.is_undefined = t.is_absolute = false;
                t.symbol_address = ld::dyn_plt_va(ctx, im);
                t.address =
                    t.symbol_address + static_cast<uint64_t>(rl->r_addend);
            }
        }
        if (ctx->options.shared &&
            (type == RX8664Tlsgd || type == RX8664Tlsld)) {
            /* the pair of .got slots the dynamic linker fills */
            uint32_t slot = ctx->output.tls_ld_index;

            if (type == RX8664Tlsgd && symi < o->first_global_index)
                slot = o->local_tlsgd_index[symi];
            else if (type == RX8664Tlsgd)
                slot =
                    ctx->symbols
                        .globals[o->global_slots[symi - o->first_global_index]]
                        .tlsgd_index;
            common::vbytes_store_u32(
                loc, static_cast<uint32_t>(
                         ld::input_section_address(ctx, ctx->output.got_section,
                                                   8 * slot) +
                         static_cast<uint64_t>(rl->r_addend) - p));
            continue;
        }
        switch (type) {
        case RX8664None:
            break;
        case RX866464:
            common::vbytes_store_u64(loc, t.address);
            if (dyn)
                ld::dyn_reloc64(ctx, o, is, rl, &t, p, dyn, &nd);
            break;
        case RX8664Pc64:
            common::vbytes_store_u64(loc, t.address - p);
            break;
        case RX866432:
            if (t.address > UINT32_MAX)
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "out of range",
                    static_cast<int64_t>(t.address));
            common::vbytes_store_u32(loc, static_cast<uint32_t>(t.address));
            break;
        case RX866432s:
            if (!ld::value_fits_signed(static_cast<int64_t>(t.address), 32))
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "out of range",
                    static_cast<int64_t>(t.address));
            common::vbytes_store_u32(loc, static_cast<uint32_t>(t.address));
            break;
        case RX866416:
        case RX8664Pc16: {
            v = static_cast<int64_t>(t.address);
            bool fits = ld::value_fits_signed_or_unsigned(v, 16);
            if (type == RX8664Pc16) {
                v = static_cast<int64_t>(t.address - p);
                fits = ld::value_fits_signed(v, 16);
            }
            if (!fits)
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            auto x = static_cast<uint16_t>(v);
            memcpy(loc, &x, 2);
            break;
        }
        case RX86648:
        case RX8664Pc8: {
            v = static_cast<int64_t>(t.address);
            bool fits = ld::value_fits_signed_or_unsigned(v, 8);
            if (type == RX8664Pc8) {
                v = static_cast<int64_t>(t.address - p);
                fits = ld::value_fits_signed(v, 8);
            }
            if (!fits)
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            *loc = static_cast<uint8_t>(v);
            break;
        }
        case RX8664Pc32:
        case RX8664Plt32:
            v = static_cast<int64_t>(t.address - p);
            if (!ld::value_fits_signed(v, 32))
                ld::a64_ld_relocation_error_report(ctx, o, is, rl,
                                                   "out of range", v);
            common::vbytes_store_u32(loc, static_cast<uint32_t>(v));
            break;
        case RX8664Size32:
        case RX8664Size64: {
            uint64_t sz = 0;
            if (symi < o->first_global_index) {
                sz = o->symbols[symi].st_size;
            } else {
                sz = ctx->symbols
                         .globals[o->global_slots[symi - o->first_global_index]]
                         .size;
            }

            if (type == RX8664Size32)
                common::vbytes_store_u32(
                    loc, static_cast<uint32_t>(
                             sz + static_cast<uint64_t>(rl->r_addend)));
            else
                common::vbytes_store_u64(
                    loc, sz + static_cast<uint64_t>(rl->r_addend));
            break;
        }
        case RX8664Gotpcrel:
        case RX8664Gotpcrelx:
        case RX8664RexGotpcrelx: {
            int k = x64_ld_got_relaxation_kind(ctx, o, is, rl, &t);

            if (k == 1) {
                uint8_t op = loc[-2], modrm = loc[-1];

                v = static_cast<int64_t>(t.address - p);
                if (op == 0x8b) {
                    loc[-2] = 0x8d; /* mov -> lea */
                    common::vbytes_store_u32(loc, static_cast<uint32_t>(v));
                } else if (modrm == 0x15) {
                    loc[-2] = 0x67, loc[-1] = 0xe8; /* addr32 call */
                    common::vbytes_store_u32(loc, static_cast<uint32_t>(v));
                } else {
                    loc[-2] = 0xe9, loc[3] = 0x90; /* jmp, nop */
                    common::vbytes_store_u32(loc - 1,
                                             static_cast<uint32_t>(v + 1));
                }
            } else if (k == 2) {
                /* test/binop sym@GOTPCREL(%rip), %reg -> $sym (absolute: the -4 compensated) */
                uint8_t op = loc[-2], modrm = loc[-1], rex = loc[-3];
                uint64_t a = t.address + 4;

                if (op == 0x85) {
                    loc[-1] = static_cast<uint8_t>(0xc0 | (modrm & 0x38) >> 3);
                    loc[-2] = 0xf7;
                } else {
                    loc[-1] = static_cast<uint8_t>(0xc0 | (modrm & 0x38) >> 3 |
                                                   (op & 0x3c));
                    loc[-2] = 0x81;
                }
                loc[-3] = static_cast<uint8_t>((rex & ~0x4) | (rex & 0x4) >> 2);
                common::vbytes_store_u32(loc, static_cast<uint32_t>(a));
            } else {
                uint64_t selected_3 = 0;
                if (symi < o->first_global_index) {
                    selected_3 = o->local_got_index[symi];
                } else {
                    selected_3 =
                        ctx->symbols
                            .globals[o->global_slots[symi -
                                                     o->first_global_index]]
                            .got_index;
                }
                uint64_t slot = ld::input_section_address(
                    ctx, ctx->output.got_section, 8 * selected_3);

                v = static_cast<int64_t>(
                    slot + static_cast<uint64_t>(rl->r_addend) - p);
                common::vbytes_store_u32(loc, static_cast<uint32_t>(v));
            }
            break;
        }
        case RX8664Tpoff32:
        case RX8664Tpoff64:
            v = static_cast<int64_t>(t.address -
                                     ctx->layout.tls_thread_pointer);
            if (type == RX8664Tpoff64) {
                common::vbytes_store_u64(loc, static_cast<uint64_t>(v));
                break;
            }
            if (!ld::value_fits_signed(v, 32))
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "out of range (TLS offset)", v);
            common::vbytes_store_u32(loc, static_cast<uint32_t>(v));
            break;
        case RX8664Dtpoff32:
        case RX8664Dtpoff64:
            /* In an executable the TLSLD sequence leaves the thread pointer
             * in %rax, so offsets in code and data count from there; debug
             * information keeps the offset in the TLS block. */
            if ((is->flags & ld::ShfAlloc) && !ctx->options.shared)
                v = static_cast<int64_t>(t.address -
                                         ctx->layout.tls_thread_pointer);
            else
                v = static_cast<int64_t>(t.address - ctx->layout.tls_start);
            if (type == RX8664Dtpoff64) {
                common::vbytes_store_u64(loc, static_cast<uint64_t>(v));
                break;
            }
            if (!ld::value_fits_signed(v, 32))
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "out of range (TLS offset)", v);
            common::vbytes_store_u32(loc, static_cast<uint32_t>(v));
            break;
        case RX8664Gottpoff: {
            if (x64_ld_initial_exec_is_kept(ctx, o, symi)) {
                uint32_t index = 0;
                if (symi < o->first_global_index)
                    index = o->local_got_index[symi];
                else
                    index = ctx->symbols
                                .globals[o->global_slots[symi -
                                                         o->first_global_index]]
                                .got_index;
                uint64_t slot = ld::input_section_address(
                    ctx, ctx->output.got_section, uint64_t{8} * index);

                common::vbytes_store_u32(
                    loc, static_cast<uint32_t>(
                             slot + static_cast<uint64_t>(rl->r_addend) - p));
                break;
            }
            /* initial-exec -> local-exec (lld's relaxTlsIeToLe) */
            uint8_t *in = loc - 3, reg = 0;

            if (rl->r_offset < 3) {
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "GOTTPOFF at the start of a section", 0);
                break;
            }
            reg = static_cast<uint8_t>((loc[-1] >> 3) & 7);
            if (in[0] == 0x48 && in[1] == 0x03 && in[2] == 0x25)
                in[0] = 0x48, in[1] = 0x81, in[2] = 0xc4;
            else if (in[0] == 0x4c && in[1] == 0x03 && in[2] == 0x25)
                in[0] = 0x49, in[1] = 0x81, in[2] = 0xc4;
            else if (in[0] == 0x4c && in[1] == 0x03)
                in[0] = 0x4d, in[1] = 0x8d,
                loc[-1] = static_cast<uint8_t>(0x80 | reg << 3 | reg);
            else if (in[0] == 0x48 && in[1] == 0x03)
                in[0] = 0x48, in[1] = 0x8d,
                loc[-1] = static_cast<uint8_t>(0x80 | reg << 3 | reg);
            else if (in[0] == 0x4c && in[1] == 0x8b)
                in[0] = 0x49, in[1] = 0xc7,
                loc[-1] = static_cast<uint8_t>(0xc0 | reg);
            else if (in[0] == 0x48 && in[1] == 0x8b)
                in[0] = 0x48, in[1] = 0xc7,
                loc[-1] = static_cast<uint8_t>(0xc0 | reg);
            else
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl,
                    "R_X86_64_GOTTPOFF must be used in MOVQ or ADDQ "
                    "instructions only",
                    0);
            common::vbytes_store_u32(
                loc, static_cast<uint32_t>(t.address -
                                           ctx->layout.tls_thread_pointer + 4));
            break;
        }
        case RX8664Tlsgd: {
            /* general dynamic -> local-exec: mov %fs:0, %rax; lea x@tpoff(%rax), %rax (lld's relaxTlsGdToLe) */
            static constexpr uint8_t in[16] = {
                0x64, 0x48, 0x8b, 0x04, 0x25, 0, 0, 0,
                0,    0x48, 0x8d, 0x80, 0,    0, 0, 0};

            if (rl->r_offset < 4 || rl->r_offset + 12 > is->size) {
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "malformed TLSGD sequence", 0);
                break;
            }
            if (ld::GlobalSymbol *im = ld::dyn_imported(ctx, o, symi)) {
                /* -> initial-exec: mov %fs:0, %rax;
                   add x@gottpoff(%rip), %rax (lld's relaxTlsGdToIe) */
                static constexpr std::array<uint8_t, 16> initial_exec = {
                    0x64, 0x48, 0x8b, 0x04, 0x25, 0, 0, 0,
                    0,    0x48, 0x03, 0x05, 0,    0, 0, 0};
                uint64_t slot = ld::input_section_address(
                    ctx, ctx->output.got_section, 8 * im->got_index);

                memcpy(loc - 4, initial_exec.data(), sizeof initial_exec);
                common::vbytes_store_u32(
                    loc + 8, static_cast<uint32_t>(slot - (p + 12)));
                r++; /* (the call to __tls_get_addr is gone) */
                break;
            }
            memcpy(loc - 4, in, sizeof in);
            common::vbytes_store_u32(
                loc + 8, static_cast<uint32_t>(
                             t.address - ctx->layout.tls_thread_pointer + 4));
            r++; /* (the call to __tls_get_addr is gone) */
            break;
        }
        case RX8664Tlsld: {
            /* local dynamic -> local-exec: mov %fs:0, %rax, padded with
             * prefixes over lea and call (lld's relaxTlsLdToLe) */
            static constexpr uint8_t in[13] = {0x66, 0x66, 0x66, 0x66, 0x64,
                                               0x48, 0x8b, 0x04, 0x25, 0,
                                               0,    0,    0};
            size_t length = 12; /* call rel32 */

            if (rl->r_offset + 5 < is->size && loc[4] == 0xff && loc[5] == 0x15)
                length = 13; /* call *rel32(%rip) */
            else if (rl->r_offset + 4 >= is->size || loc[4] != 0xe8)
                length = 0;
            if (rl->r_offset < 3 || !length ||
                rl->r_offset - 3 + length > is->size) {
                ld::a64_ld_relocation_error_report(
                    ctx, o, is, rl, "malformed TLSLD sequence", 0);
                break;
            }
            memcpy(loc - 3, in + (sizeof in - length), length);
            r++; /* (the call to __tls_get_addr is gone) */
            break;
        }
        default:
            break;
        }
    }
}

} // namespace ld

} // extern "C++"
