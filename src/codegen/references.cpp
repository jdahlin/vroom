/*
 * references.c: the reference log: which symbols and strings a function needs emitted.
 *
 * note_ref is called by the walker, the lowering and the data emitter whenever generated code or data
 * mentions a symbol; codegen_reference_claim logs it (rlog, so a later round can reuse the function) and, for a
 * static function, a static object, a string or a weak reference, queues it once for emission
 * (E->claimed, strdone and extref are atomic exchange flags: the first thread to claim queues it).
 * This is how lazily emitted statics work: a static function nobody references is never generated.
 * A referenced function whose body was never parsed is an internal error.  Nothing is noted when
 * the code is unreachable (e->reach false) or a dry run (e->dry).
 */
module;

#include <atomic>
#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

void codegen_reference_note(CodegenContext *e, uint32_t ref)
{
    if (!e->is_reachable || e->dry_run_depth)
        return;
    codegen_reference_claim(e, ref);
}

void codegen_reference_claim(CodegenContext *e, uint32_t ref)
{
    CodegenUnit *unit = e->unit;
    cc::Unit *c = e->compile_context;

    /* (what the function refers to is asked again when it is compiled) */
    if (e->saves_functions)
        return;
    codegen_log_append(e, CodegenLogReference, ref);
    if (reference_kind(ref) == CodegenReferenceString) {
        uint32_t i = reference_index(ref);

        if (!std::atomic_load_explicit(&unit->strings_done[i],
                                       std::memory_order_relaxed) &&
            !std::atomic_exchange(&unit->strings_done[i], 1))
            codegen_work_enqueue(unit, 0x80000000u | i);
        return;
    }
    if (reference_kind(ref) != CodegenReferenceSymbol)
        return;
    {
        uint32_t s = codegen_symbol_canonical(c, reference_index(ref));
        SymbolInfo y = SymbolInfo::of(c, s, false);

        /* an undefined symbol the tail names: .weak, .variant_pcs or an explicit .hidden/.protected (clang
           marks the undefined symbol so; a definition's header says it otherwise) */
        if (!(y.flags & cc::AstSymbolFlagDefined) &&
            ((y.flags & cc::AstSymbolFlagWeak) ||
             (!(y.flags & cc::AstSymbolFlagTentative) &&
              (codegen_symbol_attributes(c, s)->visibility ||
               codegen_symbol_is_variant_pcs(c, s)))) &&
            !std::atomic_load_explicit(&unit->symbol_referenced[s],
                                       std::memory_order_relaxed) &&
            !std::atomic_exchange(&unit->symbol_referenced[s], 1))
            e->weak_references[e->weak_reference_count++] = s;
        if (std::atomic_load_explicit(&unit->claimed[s],
                                      std::memory_order_relaxed))
            return;
        if (y.kind == cc::AstSymbolKind::Function) {
            if (y.flags & cc::AstSymbolFlagLazy) [[unlikely]]
                codegen_fatal_report(e, y.location,
                                     "internal error: '%s' is referenced but "
                                     "its body was never parsed",
                                     port::intern_ents[y.name_id].s);
            if (!(y.flags & cc::AstSymbolFlagDefined) || !y.has_body ||
                (y.storage != cc::AstStorageClass::Static &&
                 !(y.flags & cc::AstSymbolFlagLinkonce)))
                return;
        } else if (y.kind == cc::AstSymbolKind::Variable) {
            bool local_static =
                y.local && y.storage == cc::AstStorageClass::Static;
            bool file_static =
                !y.local && (y.storage == cc::AstStorageClass::Static ||
                             (y.flags & cc::AstSymbolFlagLinkonce));

            /* (a guard is emitted with its function, or where inlined code
               refers to it) */
            if (!(local_static || file_static || !y.name_id ||
                  codegen_symbol_attributes(c, s)->emit_owner))
                return;
            if (!(y.flags &
                  (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)) &&
                !local_static && y.name_id)
                return;
        } else {
            return;
        }
        if (codegen_symbol_attributes(c, s)->alias) [[unlikely]]
            return; /* a .set in the tail (codegen_unit_emit keeps its target), not storage */
        if (!std::atomic_exchange(&unit->claimed[s], 1)) {
            codegen_work_enqueue(unit, s);
            codegen_claim_owned(unit, s);
        }
    }
}

void codegen_claim_owned(CodegenUnit *unit, uint32_t s)
{
    for (uint32_t o = unit->owned_head[s]; o && o != UINT32_MAX;
         o = unit->owned_next[o])
        if (!std::atomic_exchange(&unit->claimed[o], 1))
            codegen_work_enqueue(unit, o);
}

void codegen_function_prepass_request(CodegenContext *e, uint32_t s)
{
    codegen_log_append(e, CodegenLogWalk, s);
    codegen_function_walk_ensure(e->unit, e->compile_context, s);
}
} // namespace codegen

} // extern "C++"
