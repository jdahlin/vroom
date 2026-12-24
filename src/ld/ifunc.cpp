/*
 * ifunc.cpp: ifuncs (STT_GNU_IFUNC) defined in the link, x86-64's and
 * arm64's.  The symbol's address is its resolver's; the function's is known
 * when the program starts.  So every reference goes to a PLT entry whose
 * slot gets an IRELATIVE relocation: ld.so, or a static program's start-up
 * code (__rela_iplt_start), stores what the resolver returns there.  The PLT
 * entry is the function's one address, in calls, data and .got alike.
 */
#include "ld-internal.h"

namespace ld
{

static constexpr uint8_t stt_gnu_ifunc = 10;

/* a relocation of O names its symbol SYMI: an ifunc defined here needs a PLT entry */
VPRIV void ifunc_reference_note(ld::Context *ctx, const ld::Object *o,
                                uint32_t symi)
{
    if (symi < o->first_global_index) {
        if (o->local_ifunc &&
            (o->symbols[symi].st_info & 15) == stt_gnu_ifunc &&
            o->symbols[symi].st_shndx != ld::ShnUndef)
            std::atomic_store_explicit(&o->local_ifunc[symi], 1,
                                       std::memory_order_relaxed);
        return;
    }
    ld::GlobalSymbol *d =
        &ctx->symbols.globals[o->global_slots[symi - o->first_global_index]];

    if (d->state == ld::LdSymbolStateObject && d->type == stt_gnu_ifunc &&
        !d->demoted)
        std::atomic_store_explicit(&d->needplt, 1, std::memory_order_relaxed);
}

/* a global with such an entry; one another module may define instead has an
   imported function's (its slot is the dynamic linker's to fill by name) */
static bool ifunc_has_entry(ld::Context *ctx, const ld::GlobalSymbol *s)
{
    return s->state == ld::LdSymbolStateObject && s->type == stt_gnu_ifunc &&
           !s->demoted && s->needplt && !ld::symbol_is_preemptible(ctx, s);
}

/* ifuncs defined here get their PLT entries after the imported functions' */
VPRIV void ifunc_assign(ld::Context *ctx)
{
    uint32_t count = 0;

    for (auto entry : ctx->symbols.order) {
        const ld::GlobalSymbol *s = &ctx->symbols.globals[entry];

        if (ifunc_has_entry(ctx, s))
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

        if (!ifunc_has_entry(ctx, s))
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
VPRIV void ifunc_static_finish(ld::Context *ctx)
{
    uint32_t n = ctx->dyn.ifuncs.n;

    if (!n) {
        ld::drop_isec(ctx, ctx->dyn.plt_isec);
        ld::drop_isec(ctx, ctx->dyn.relaplt_isec);
        /* (x86-64: _GLOBAL_OFFSET_TABLE_ is the start of .got.plt) */
        if (!ctx->inputs.x86 || ctx->dyn.reserved_g[1] == LD_NONE)
            ld::drop_isec(ctx, ctx->dyn.gotplt_isec);
        /* (nor an empty output section where they were) */
        ld::output_sections_adjust(ctx);
        return;
    }
    ctx->inputs.sections.v[ctx->dyn.plt_isec].size =
        16 * static_cast<uint64_t>(n);
    ctx->inputs.sections.v[ctx->dyn.gotplt_isec].size =
        8 * static_cast<uint64_t>(n);
    ctx->inputs.sections.v[ctx->dyn.relaplt_isec].size =
        static_cast<uint64_t>(n) * sizeof(ld::ElfRela);
}

/* a linker script's link: no section is made for the entries, and a call would reach the
   resolver in the function's place */
VPRIV void ifunc_refuse(ld::Context *ctx)
{
    ld::ifunc_assign(ctx);
    for (const ld::DynIfunc &f : ctx->dyn.ifuncs) {
        const char *name = nullptr;

        if (f.object == LD_NONE) {
            name = ld::global_name(ctx, f.symbol);
        } else {
            const ld::Object *o = ctx->inputs.objects.v[f.object];

            name = o->string_table + o->symbols[f.symbol].st_name;
        }
        ld::error_report(ctx,
                         "ifunc %s cannot be used in a link with a linker "
                         "script",
                         name);
    }
    ctx->dyn.ifuncs.n = 0;
}

static uint64_t ifunc_plt_address(ld::Context *ctx, uint32_t index)
{
    return ld::input_section_address(ctx, ctx->dyn.plt_isec,
                                     ld::dyn_plt_offset(ctx, index));
}

/* the PLT entry that stands for the ifunc global G, or 0 when G is none or unused */
VPRIV uint64_t ifunc_plt_global(ld::Context *ctx, uint32_t g)
{
    const ld::GlobalSymbol *s = &ctx->symbols.globals[g];

    if (ctx->dyn.ifuncs.n && ifunc_has_entry(ctx, s))
        return ifunc_plt_address(ctx, s->pltidx);
    return 0;
}

VPRIV uint64_t ifunc_plt_local(ld::Context *ctx, const ld::Object *o,
                               uint32_t symi)
{
    if (ctx->dyn.ifuncs.n && o->local_ifunc_index && o->local_ifunc[symi])
        return ifunc_plt_address(ctx, o->local_ifunc_index[symi]);
    return 0;
}

/* a reference to an ifunc defined in the link goes to its PLT entry */
VPRIV void ifunc_target_set(ld::Context *ctx, const ld::Object *o,
                            uint32_t symi, bool alloc, int64_t addend,
                            ld::RelocationTarget *t)
{
    uint64_t plt = 0;

    if (!alloc || !ctx->dyn.ifuncs.n)
        return;
    if (symi < o->first_global_index) {
        plt = ld::ifunc_plt_local(ctx, o, symi);
    } else {
        plt = ld::ifunc_plt_global(
            ctx, o->global_slots[symi - o->first_global_index]);
    }
    if (!plt)
        return;
    t->is_undefined = t->is_absolute = false;
    t->symbol_address = plt;
    t->address = plt + static_cast<uint64_t>(addend);
}

/* the .got.plt slot of an ifunc at address SLOT, and its relocation (addend: the resolver) */
VPRIV void ifunc_slot_write(ld::Context *ctx, const ld::DynIfunc &f,
                            uint8_t *data, uint64_t slot, ld::ElfRela *rela)
{
    uint64_t resolver = 0;

    if (f.object == LD_NONE) {
        resolver = ld::global_symbol_address(ctx, f.symbol);
    } else {
        const ld::Object *o = ctx->inputs.objects.v[f.object];

        resolver = ld::input_section_address(
            ctx, o->first_input_section + o->symbols[f.symbol].st_shndx,
            o->symbols[f.symbol].st_value);
    }
    ld::u64_store(data, 0);
    rela->r_offset = slot;
    rela->r_info = ld::dyn_reloc_type(ctx, ld::DynRelocKind::Irelative);
    rela->r_addend = static_cast<int64_t>(resolver);
}

} // namespace ld
