/* unit-facts.cpp: questions about a unit before its functions are compiled: what the target supports of it, which
   functions have one call, and the alignment of a symbol. */
module;

#include <algorithm>
#include <math.h>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"
#include "port/sync.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* Object alignment can exceed the C type alignment. The x86-64 SysV ABI
 * gives arrays of at least 16 bytes 16-byte alignment, clang for WebAssembly too, unless the declaration
 * explicitly requests an alignment (matching Clang's aligned attribute). */
uint32_t codegen_symbol_alignment(cc::Unit *c, uint32_t s)
{
    const cc::Sym *y = &c->syms[s];
    uint32_t a = codegen_type_alignment(c, y->ty);

    common::keep_max(a, y->align);
    if ((target_is_x64(c) || target_is_wasm(c)) && !y->align &&
        codegen_type_is_array(c, y->ty) && codegen_type_size(c, y->ty) >= 16 &&
        a < 16)
        a = 16;
    return a;
}

/* SVE values live in frame slots and go through Z and P registers only inside
   inline asm (include/arm_sve.h).  What is not lowered: a sizeless argument or
   result (the vector PCS) and operators on sizeless vectors. */
bool codegen_target_supports_sve(cc::Unit *c)
{
    uint32_t loc = 0;
    const char *what = "an SVE argument or result";

    if (!pp::target_is_arm64(c->o->target))
        return true;
    for (uint32_t i = 1; i < codegen_symbol_count(c) && !loc; i++) {
        const cc::Sym *s = &c->syms[i];
        const cc::Ctype *t = ast_type(c, s->ty);

        if (s->kind != cc::AstSymbolKind::Function ||
            !(s->body || s->definition.defined))
            continue;
        if (ast_type_kind(c, t->base) == cc::AstTypeKind::SveBuiltin)
            loc = s->loc;
        for (uint32_t j = 0; j < t->n && !loc; j++)
            if (ast_type_kind(c, c->types.params[t->aux + j]) ==
                cc::AstTypeKind::SveBuiltin)
                loc = s->loc;
    }
    for (uint32_t i = 1; i < c->nnode && !loc; i++) {
        const cc::Node *n = &c->nodes[i];

        if (n->op == cc::AstNodeKind::Call)
            for (uint32_t j = 0; j < n->c && !loc; j++)
                if (ast_type_kind(c, ast_node(c, c->lists[n->b + j])->ty) ==
                    cc::AstTypeKind::SveBuiltin)
                    loc = n->loc;
        if (ast_type_kind(c, n->ty) != cc::AstTypeKind::SveBuiltin)
            continue;
        if (n->op == cc::AstNodeKind::Call || n->op == cc::AstNodeKind::VaArg)
            loc = n->loc;
        else if (n->op == cc::AstNodeKind::Binary ||
                 n->op == cc::AstNodeKind::Unary ||
                 (n->op == cc::AstNodeKind::Cast &&
                  n->cast_kind() != cc::AstCastKind::Nop))
            loc = n->loc, what = "an operator on an SVE value";
    }
    if (!loc)
        return true;
    diag::record_emit(pp::diagnostics(c->p),
                      diag::record_begin(
                          pp::diagnostics(c->p), diag::LevelError, loc,
                          "code generation for %s is not supported yet", what));
    return false;
}

/* Linux x86 and arm64 and macOS arm64 lower bit-precise values. Keep the other targets
   explicit until their runtime precision and calling conventions are checked. */
bool codegen_target_supports_bitint(cc::Unit *c)
{
    if (pp::target_is_x86_64(c->o->target) ||
        pp::target_is_arm64(c->o->target) || target_is_wasm(c))
        return true;
    for (uint32_t i = 1; i < codegen_symbol_count(c); i++) {
        const cc::Sym *s = &c->syms[i];
        const cc::Ctype *t = ast_type(c, s->ty);
        bool bad = false;

        if (s->kind != cc::AstSymbolKind::Function ||
            !(s->body || s->definition.defined))
            continue;
        bad = codegen_type_is_bitint(c, t->base);
        for (uint32_t j = 0; j < t->n && !bad; j++)
            bad = codegen_type_is_bitint(c, c->types.params[t->aux + j]);
        if (bad) {
            diag::record_emit(
                pp::diagnostics(c->p),
                diag::record_begin(
                    pp::diagnostics(c->p), diag::LevelError, s->loc,
                    "_BitInt runtime ABI is not supported on this target yet"));
            return false;
        }
    }
    return true;
}

/*
 * Per function, 1 when the TU names it exactly once and that is the callee of a
 * call: a static function clang -O2 inlines whatever its size (its only copy).
 * Every node counts, unevaluated ones and those of functions never emitted too,
 * so a count only errs high (no inlining).
 */
uint8_t *codegen_function_once_flags(cc::Unit *c,
                                     const common::vector<uint8_t> *in_data)
{
    auto *r = static_cast<uint8_t *>(
        calloc(static_cast<size_t>(codegen_symbol_count(c)) + 64,
               1)); /* refs in bits 0-1, calls in 2-3 (saturating) */

    if (!r)
        return nullptr;
    /* (C's functions, saved as VIR: that is what is copied) */
    uint32_t nodes = c->nnode;
    if (in_data) {
        nodes = 0;
        for (uint32_t s = 0; s < codegen_symbol_count(c); s++)
            if ((*in_data)[s])
                r[s] = 3;
    }
    for (uint32_t n = 1; n < nodes; n++) {
        const cc::Node *x = &c->nodes[n];
        uint32_t s = 0;

        if (x->op == cc::AstNodeKind::Variable) {
            s = x->a;
            if (s < codegen_symbol_count(c) &&
                c->syms[s].kind == cc::AstSymbolKind::Function &&
                ((r[s = codegen_symbol_canonical(c, s)] & 3) != 3))
                r[s]++;
        } else if (x->op == cc::AstNodeKind::Call) {
            const cc::Node *f = &c->nodes[x->a];

            while (f->op == cc::AstNodeKind::Cast &&
                   (f->cast_kind() == cc::AstCastKind::FunctionDecay ||
                    f->cast_kind() == cc::AstCastKind::Nop ||
                    f->cast_kind() == cc::AstCastKind::PointerToPointer))
                f = &c->nodes[f->a];
            if (f->op == cc::AstNodeKind::Variable &&
                f->a < codegen_symbol_count(c) &&
                c->syms[f->a].kind == cc::AstSymbolKind::Function &&
                ((r[s = codegen_symbol_canonical(c, f->a)] >> 2) != 3))
                r[s] += 4;
        }
    }
    /* the front end's directly built functions name theirs in VIR: a symbol
       constant is a reference (one per function), a call of it a call */
    if (c->prebuilt_functions) {
        uint32_t count = codegen_symbol_count(c);
        for (uint32_t f = 0; f < c->prebuilt_functions->symbol_span(); f++) {
            const vir::Function *g = c->prebuilt_functions->find(f);
            if (!g)
                continue;
            for (uint32_t i = 0; i < g->insn_count; i++) {
                const vir::Insn &in = g->insns[i];
                if (i < g->constant_count) {
                    if (in.op != vir::Op::Symaddr || in.a >= count)
                        continue;
                    uint32_t s = codegen_symbol_canonical(c, in.a);
                    if ((r[s] & 3) != 3)
                        r[s]++;
                    continue;
                }
                if (!vir::op_is_call(in.op) ||
                    g->insns[in.a].op != vir::Op::Symaddr || g->insns[in.a].b ||
                    g->insns[in.a].c || g->insns[in.a].a >= count)
                    continue;
                uint32_t s = codegen_symbol_canonical(c, g->insns[in.a].a);
                if ((r[s] >> 2) != 3)
                    r[s] += 4;
            }
        }
    }
    for (uint32_t s = 0; s < codegen_symbol_count(c); s++)
        if (c->syms[s].flags & cc::AstSymbolFlagAddressTaken)
            r[codegen_symbol_canonical(c, s)] |= 3; /* (not a call alone) */
    for (auto &entry : common::vspan(r, codegen_symbol_count(c)))
        entry = entry == (1 | 4);
    return r;
}

bool codegen_function_stays(CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    return !(c->syms[s].flags & cc::AstSymbolFlagAlwaysInline) &&
           codegen_math_function(unit, c, s);
}

/* -fvcc-fail-walk=NAME, for the tests: the walk of the function NAME fails as
   one that runs out of memory */
void codegen_walk_fail_named(const CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    const port::Vident *id =
        &port::intern_ents[SymbolInfo::of(c, s, false).name_id];
    const char *name = unit->options->fail_walk;

    if (strlen(name) == id->len && !memcmp(name, id->s, id->len))
        common::out_of_memory();
}

} // namespace codegen

} // extern "C++"
