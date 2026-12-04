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
#include "codegen-internal.h"

VPRIV void codegen_reference_note(codegen_context *e, uint32_t ref)
{
    if (!e->is_reachable || e->dry_run_depth)
        return;
    codegen_reference_claim(e, ref);
}

VPRIV void codegen_reference_claim(codegen_context *e, uint32_t ref)
{
    codegen_unit *E = e->unit;
    cc::Context *c = e->compile_context;

    codegen_log_append(e, CODEGEN_LOG_REFERENCE, ref);
    if (CODEGEN_REFERENCE_KIND(ref) == CODEGEN_REFERENCE_STRING) {
        uint32_t i = CODEGEN_REFERENCE_INDEX(ref);

        if (!std::atomic_load_explicit(&E->strings_done[i],
                                       std::memory_order_relaxed) &&
            !std::atomic_exchange(&E->strings_done[i], 1))
            codegen_work_enqueue(E, 0x80000000u | i);
        return;
    }
    if (CODEGEN_REFERENCE_KIND(ref) != CODEGEN_REFERENCE_SYMBOL)
        return;
    {
        uint32_t s = codegen_symbol_canonical(c, CODEGEN_REFERENCE_INDEX(ref));
        const cc::sym *y = &c->syms[s];

        /* an undefined symbol the tail names: .weak, or an explicit .hidden/.protected (clang
           marks the undefined symbol so; a definition's header says it otherwise) */
        if (!(y->flags & cc::AST_SYMBOL_FLAG_DEFINED) &&
            ((y->flags & cc::AST_SYMBOL_FLAG_WEAK) ||
             (!(y->flags & cc::AST_SYMBOL_FLAG_TENTATIVE) &&
              codegen_symbol_attributes(c, s)->visibility)) &&
            !std::atomic_load_explicit(&E->symbol_referenced[s],
                                       std::memory_order_relaxed) &&
            !std::atomic_exchange(&E->symbol_referenced[s], 1))
            e->weak_references[e->weak_reference_count++] = s;
        if (std::atomic_load_explicit(&E->claimed[s],
                                      std::memory_order_relaxed))
            return;
        if (y->kind == cc::AST_SYMBOL_FUNCTION) {
            if (y->flags & cc::AST_SYMBOL_FLAG_LAZY) [[unlikely]]
                codegen_fatal_report(e, y->loc,
                                     "internal error: '%s' is referenced but "
                                     "its body was never parsed",
                                     common::intern_ents[y->name].s);
            if (!(y->flags & cc::AST_SYMBOL_FLAG_DEFINED) || !y->body ||
                (y->sc != cc::AST_STORAGE_STATIC &&
                 !(y->flags & cc::AST_SYMBOL_FLAG_LINKONCE) &&
                 !(WASM(c) && codegen_symbol_is_inline_only(y))))
                return;
        } else if (y->kind == cc::AST_SYMBOL_VARIABLE) {
            bool local_static = y->depth > 0 && y->sc == cc::AST_STORAGE_STATIC;
            bool file_static =
                y->depth == 0 && (y->sc == cc::AST_STORAGE_STATIC ||
                                  (y->flags & cc::AST_SYMBOL_FLAG_LINKONCE));

            if (!(local_static || file_static || !y->name))
                return;
            if (!(y->flags & (cc::AST_SYMBOL_FLAG_DEFINED |
                              cc::AST_SYMBOL_FLAG_TENTATIVE)) &&
                !local_static && y->name)
                return;
        } else {
            return;
        }
        if (codegen_symbol_attributes(c, s)->alias) [[unlikely]]
            return; /* a .set in the tail (codegen_unit_emit keeps its target), not storage */
        if (!std::atomic_exchange(&E->claimed[s], 1))
            codegen_work_enqueue(E, s);
    }
}

VPRIV void codegen_function_prepass_request(codegen_context *e, uint32_t s)
{
    codegen_log_append(e, CODEGEN_LOG_WALK, s);
    codegen_function_walk_ensure(e->unit, e->compile_context, s);
}
