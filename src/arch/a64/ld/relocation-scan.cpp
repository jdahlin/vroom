/* arm64 relocation scan: which relocations are supported, which need a dynamic relocation (a part of the ELF linker, ld/ld-internal.h) */

#include "../../../ld/ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- relocation scan ---------------- */

/* ld_relocation_target_find()'s abs/undef/discarded without computing the address */
VPRIV void a64_ld_relocation_target_classify(ld::Context *ctx,
                                             const ld::Object *o,
                                             uint32_t symidx,
                                             ld::RelocationTarget *t)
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
    if (y->st_shndx == ld::ShnUndef || y->st_shndx >= 0xff00) {
        t->is_undefined = t->is_absolute = true;
        return;
    }
    uint32_t sec = o->first_input_section + y->st_shndx;
    uint32_t os = ld::input_section_output_section(ctx, sec);
    t->is_absolute = false;
    t->discarded = !ctx->inputs.sections.v[sec].eh_frame_start &&
                   (ctx->inputs.sections.v[sec].kind == ld::LdSectionKindNone ||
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

VPRIV void a64_ld_relocation_scan(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::InputSection *is = &ctx->inputs.sections.v[i];
    if (!is->rela_count || is->kind == ld::LdSectionKindNone ||
        is->object == LD_NONE)
        return;
    uint32_t os =
        ld::input_section_output_section(ctx, static_cast<uint32_t>(i));
    if (os == LD_OUTPUT_SECTION_DISCARD || os == LD_NONE)
        return;
    ld::Object *o = ctx->inputs.objects.v[is->object];
    uint32_t n = 0;
    ld::RelocationTarget t;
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
                ctx->inputs.objects
                    .v[ctx->symbols
                           .globals[o->global_slots[symi -
                                                    o->first_global_index]]
                           .object]
                    ->path,
                o->path);
        else if (t.discarded && (is->flags & ld::ShfAlloc))
            ld::error_report(
                ctx, "%s:(%s+0x%llx): relocation refers to a discarded section",
                o->path, is->name,
                static_cast<unsigned long long>(rl->r_offset));
        if (ctx->dyn.dynexe || ctx->dyn.deflayout)
            n += ld::a64_dyn_scan_reloc(ctx, o, is, rl);
        switch (type) {
        case ld::RAarch64Abs64:
            if (ctx->relocations.pic && (is->flags & ld::ShfAlloc) &&
                !t.is_absolute)
                n++;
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
        /* TLS: local-exec, and initial-exec/TLSDESC relaxed to it (an executable, as lld) */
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
            if (ctx->options.shared || ctx->options.relocatable)
                ld::error_report(
                    ctx,
                    "%s:(%s+0x%llx): TLS relocation %u in a shared "
                    "object is not supported",
                    o->path, is->name,
                    static_cast<unsigned long long>(rl->r_offset), type);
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
