/* arm64 relocation scan: which relocations are supported, which need a dynamic relocation (a part of the ELF linker, ld/internal.cppm) */
module;

#include <atomic>
#include <stddef.h>
#include <stdint.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- relocation scan ---------------- */

/* ld_relocation_target_find()'s abs/undef/discarded without computing the address */
void a64_ld_relocation_target_classify(ld::Context *ctx, const ld::Object *o,
                                       uint32_t symidx, ld::RelocationTarget *t)
{
    t->is_undefined = t->discarded = false;
    if (symidx >= o->first_global_index) {
        uint32_t g = o->global_slots[symidx - o->first_global_index];
        ld::GlobalSymbol *s = &ctx->symbols.globals[g];
        if (s->state == ld::LdSymbolStateUndefined || s->demoted) {
            t->is_undefined = t->is_absolute = true;
            return;
        }
        t->is_absolute = ld::global_symbol_is_absolute(ctx, g);
        return;
    }
    const ld::ElfSymbol *y = &o->symbols[symidx];
    if (y->st_shndx == ld::ShnAbs) {
        t->is_absolute = true;
        return;
    }
    if (!ld::symbol_is_in_section(y)) {
        t->is_undefined = t->is_absolute = true;
        return;
    }
    uint32_t sec = o->first_input_section + ld::symbol_section(o, y);
    uint32_t os = ld::input_section_output_section(ctx, sec);
    t->is_absolute = false;
    t->discarded = !ctx->inputs.sections[sec].eh_frame_start &&
                   (ctx->inputs.sections[sec].kind == ld::LdSectionKindNone ||
                    os == LD_OUTPUT_SECTION_DISCARD || os == LD_NONE);
}

/* a weak reference: left undefined, its thread-local offset is 0 */
static bool a64_ld_symbol_is_weak(ld::Context *ctx, const ld::Object *o,
                                  uint32_t symi)
{
    if (symi < o->first_global_index)
        return false;
    return ctx->symbols.globals[o->global_slots[symi - o->first_global_index]]
               .binding == ld::StbWeak;
}

/* the .got slot a thread-local access of a dynamic image goes by */
static void a64_ld_tls_slot_note(ld::Context *ctx, ld::Object *o, uint32_t symi,
                                 uint32_t type)
{
    const bool descriptor =
        ctx->dyn.shlib && a64_ld_tls_access(type) == TlsAccess::Descriptor;
    if (symi < o->first_global_index) {
        std::atomic<uint8_t> *needs = o->local_needs_got;
        if (descriptor)
            needs = o->local_needs_tlsgd;
        std::atomic_store_explicit(&needs[symi], 1, std::memory_order_relaxed);
        return;
    }
    ld::GlobalSymbol *s =
        &ctx->symbols.globals[o->global_slots[symi - o->first_global_index]];
    if (descriptor)
        std::atomic_store(&s->needs_tlsgd, 1);
    else
        std::atomic_store(&s->needs_got, 1);
}

void a64_ld_relocation_scan(void *arg, size_t i)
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
    uint32_t n = 0;
    ld::RelocationTarget t{};
    for (const auto &rela : is->rela_range()) {
        const ld::ElfRela *rl = &rela;
        uint32_t type = static_cast<uint32_t>(rl->r_info),
                 symi = rl->r_info >> 32;
        if (symi >= o->symbol_count) {
            ld::error_report(ctx, "%s: bad symbol index in relocation",
                             o->path);
            continue;
        }
        ld::a64_ld_relocation_target_classify(ctx, o, symi, &t);
        if (symi >= o->first_global_index && (is->flags & ld::ShfAlloc) &&
            ctx->symbols.globals[o->global_slots[symi - o->first_global_index]]
                .demoted)
            /* lld: its winning definition is in a dropped COMDAT member or /DISCARD/ */
            ld::error_report(
                ctx,
                "relocation refers to a symbol in a discarded section: %s\n>>> "
                "defined in %s\n>>> referenced by %s",
                ld::global_name(ctx,
                                o->global_slots[symi - o->first_global_index]),
                ctx->inputs
                    .objects[ctx->symbols
                                 .globals[o->global_slots
                                              [symi - o->first_global_index]]
                                 .object]
                    ->path,
                o->path);
        else if (t.discarded && (is->flags & ld::ShfAlloc))
            ld::error_report(
                ctx, "%s:(%s+0x%llx): relocation refers to a discarded section",
                o->path, is->name,
                static_cast<unsigned long long>(rl->r_offset));
        uint32_t symbolic = 0;
        if (ctx->dyn.dynexe || ctx->dyn.deflayout)
            symbolic = ld::a64_dyn_scan_reloc(ctx, o, is, rl);
        n += symbolic;
        switch (type) {
        case ld::RAarch64Abs64:
            if (ctx->relocations.pic && (is->flags & ld::ShfAlloc) &&
                !t.is_absolute && !symbolic) {
                if (ctx->dyn.dynexe && !(is->flags & ld::ShfWrite))
                    ld::error_report(
                        ctx,
                        "%s:(%s+0x%llx): relocation R_AARCH64_ABS64 cannot be "
                        "used in a read-only section of a PIE; recompile with "
                        "-fPIC",
                        o->path, is->name,
                        static_cast<unsigned long long>(rl->r_offset));
                n++;
            }
            break;
        case ld::RAarch64Abs32:
        case ld::RAarch64Abs16:
            if (ctx->relocations.pic && (is->flags & ld::ShfAlloc) &&
                !t.is_absolute && !t.is_undefined)
                ld::error_report(
                    ctx,
                    "%s:(%s+0x%llx): relocation R_AARCH64_ABS32/16 "
                    "cannot be used against "
                    "a non-absolute symbol; recompile with -fPIC",
                    o->path, is->name,
                    static_cast<unsigned long long>(rl->r_offset));
            break;
        case ld::RAarch64None:
        case ld::RAarch64Prel64:
        case ld::RAarch64Prel32:
        case ld::RAarch64Prel16:
        case ld::RAarch64Call26:
        case ld::RAarch64Jump26:
        case ld::RAarch64AdrPrelPgHi21:
        case ld::RAarch64AdrPrelLo21:
        case ld::RAarch64AddAbsLo12Nc:
        case ld::RAarch64Ldst8AbsLo12Nc:
        case ld::RAarch64Ldst16AbsLo12Nc:
        case ld::RAarch64Ldst32AbsLo12Nc:
        case ld::RAarch64Ldst64AbsLo12Nc:
        case ld::RAarch64Ldst128AbsLo12Nc:
        case ld::RAarch64LdPrelLo19:
            break;
        case ld::RAarch64AdrGotPage:
        case ld::RAarch64Ld64GotLo12Nc:
            if (symi < o->first_global_index)
                std::atomic_store_explicit(&o->local_needs_got[symi], 1,
                                           std::memory_order_relaxed);
            else
                std::atomic_store(
                    &ctx->symbols
                         .globals[o->global_slots[symi - o->first_global_index]]
                         .needs_got,
                    1);
            break;
        /* TLS in a shared object: a descriptor, or the offset from the thread pointer, in .got.
           In an executable: local-exec, and initial-exec/TLSDESC relaxed to it; a shared
           object's variable by initial-exec, which TLSDESC relaxes to (as lld) */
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
            if (type != ld::RAarch64TlsDtprel64 &&
                ((ctx->options.shared && !ctx->dyn.shlib) ||
                 ctx->options.relocatable ||
                 (ctx->options.shared &&
                  a64_ld_tls_access(type) == TlsAccess::LocalExec)))
                ld::error_report(
                    ctx,
                    "%s:(%s+0x%llx): TLS relocation %u cannot be used in a "
                    "shared object; recompile with -fPIC",
                    o->path, is->name,
                    static_cast<unsigned long long>(rl->r_offset), type);
            else if (type != ld::RAarch64TlsDtprel64 &&
                     (ctx->dyn.shlib || ld::dyn_imported(ctx, o, symi)))
                a64_ld_tls_slot_note(ctx, o, symi, type);
            else if (t.is_undefined && !ld::dyn_imported(ctx, o, symi) &&
                     !a64_ld_symbol_is_weak(ctx, o, symi))
                ld::error_report(ctx,
                                 "%s:(%s+0x%llx): TLS relocation against an "
                                 "undefined symbol",
                                 o->path, is->name,
                                 static_cast<unsigned long long>(rl->r_offset));
            break;
        default:
            ld::error_report(
                ctx, "%s:(%s+0x%llx): unsupported relocation type %u", o->path,
                is->name, static_cast<unsigned long long>(rl->r_offset), type);
        }
    }
    is->dynamic_relocation_count = n;
}

} // namespace ld

} // extern "C++"
