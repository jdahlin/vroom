/* The simplifier's driver and the pass that gives each access its own address. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "lowering-driver.h"
#include "common/span.h"
#include "common/checked-arithmetic.h"

/*
 * base + constant as an address is the load's or store's own operand on the CPU, but the
 * lowering folds only a ptradd that its one user follows directly; numbering gives a
 * block's accesses to one field a shared ptradd, which then costs an instruction and a
 * register.  So each such access gets its own copy just before it (the shared one dies
 * when nothing else reads it).  Only offsets every CPU here encodes: -256..255, or a
 * multiple of the access size up to 4095 of them.
 */
static void virbuild_address_offsets_fold(CodegenContext *e,
                                          VirbuildSimplifyState *S)
{
    VirbuildContext *V = e->vir_builder;

    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];

        for (uint32_t q = V->blocks[b].first_insn, pq = 0; q;
             pq = q, q = V->insns[q].next) {
            vir::Insn in = V->insns[q].insn;
            uint32_t a, n, w = 1u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags);
            int64_t k;

            if ((in.op != vir::Op::Load && in.op != vir::Op::Store) ||
                q >= S->constant_start || virbuild_value_resolve(V, q) != q ||
                virbuild_promote_store_is_dead(V, q) ||
                (in.op == vir::Op::Load && !S->use_counts[q] &&
                 !(in.flags & vir::VirInsnFlagVol)))
                continue;
            a = virbuild_value_resolve(V, in.a);
            if (a >= S->constant_start ||
                V->insns[a].insn.op != vir::Op::Ptradd ||
                V->insns[a].block == VIRBUILD_BLOCK_NONE ||
                !virbuild_value_integer_constant(
                    V, virbuild_value_resolve(V, V->insns[a].insn.b), &k) ||
                !((k >= -256 && k <= 255) ||
                  (k > 0 && !(k % w) && k / w <= 4095)))
                continue;
            if (a == pq && S->use_counts[a] == 1)
                continue; /* (its own already) */
            n = virbuild_preir_insn_add(
                e, vir::Op::Ptradd, vir::Type::Ptr, V->insns[a].insn.flags,
                virbuild_value_resolve(V, V->insns[a].insn.a),
                virbuild_value_resolve(V, V->insns[a].insn.b), 0, b);
            V->insns[n].location = V->insns[q].location;
            V->insns[n].next = q;
            if (pq)
                V->insns[pq].next = n;
            else
                V->blocks[b].first_insn = n;
            V->insns[q].insn.a = n;
            virbuild_use_count_decrement(V, S, a),
                virbuild_use_count_increment(V, S, V->insns[n].insn.a);
        }
    }
}

/* A single-use memcmp result tested against zero needs only byte equality.
 * Replace the call at its own position so intervening stores cannot move
 * ahead of the read. The compared word is exactly the requested length. */
static void virbuild_literal_memcmp_fold(CodegenContext *e,
                                         const VirbuildSimplifyState *S,
                                         uint32_t q)
{
    VirbuildContext *V = e->vir_builder;
    vir::Insn cmp = V->insns[q].insn;
    int64_t zero, size;
    bool branch = cmp.op == vir::Op::Brif;
    if (!branch && (cmp.flags > 1 ||
                    !virbuild_value_integer_constant(V, cmp.b, &zero) || zero))
        return;
    uint32_t trunc = virbuild_value_resolve(V, cmp.a);
    if (trunc >= S->constant_start || S->use_counts[trunc] != 1 ||
        V->insns[trunc].insn.op != vir::Op::Trunc ||
        V->insns[trunc].insn.type != vir::Type::I32 ||
        V->insns[trunc].insn.flags)
        return;
    uint32_t id = virbuild_value_resolve(V, V->insns[trunc].insn.a);
    vir::Insn call = V->insns[id].insn;
    if (id >= S->constant_start || S->use_counts[id] != 1 ||
        call.op != vir::Op::Call || call.type != vir::Type::I64 ||
        V->extra[call.c] != 3)
        return;
    vir::Insn fn = V->insns[call.a].insn;
    if (fn.op != vir::Op::Symaddr ||
        CODEGEN_REFERENCE_KIND(fn.a) != CodegenReferenceSymbol || fn.b || fn.c)
        return;
    cc::Context *c = e->compile_context;
    uint32_t symid = CODEGEN_REFERENCE_INDEX(fn.a);
    const cc::Sym *y = &c->syms[symid];
    if (!CODEGEN_IDENTIFIER_IS(y->name, "memcmp") ||
        y->kind != cc::AstSymbolFunction || y->body ||
        y->sc == cc::AstStorageStatic ||
        !(y->flags & cc::AstSymbolFlagGlobal) ||
        codegen_symbol_attributes(c, symid)->asmname ||
        e->unit->options->no_builtin)
        return;
    for (auto disabled_builtin : e->unit->options->disabled_builtins)
        if (disabled_builtin)
            return;
    const cc::Ctype *ft = T(c, y->ty);
    if (ft->kind != cc::AstTypeFunction || ft->n != 3 ||
        (ft->flags & (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) ||
        KIND(c, ft->base) != cc::AstTypeInt ||
        !codegen_type_is_pointer(c, c->params[ft->aux]) ||
        !codegen_type_is_pointer(c, c->params[ft->aux + 1]) ||
        KIND(c, T(c, c->params[ft->aux])->base) != cc::AstTypeVoid ||
        KIND(c, T(c, c->params[ft->aux + 1])->base) != cc::AstTypeVoid ||
        KIND(c, c->params[ft->aux + 2]) != (CODEGEN_IS_WIN64(c)
                                                ? cc::AstTypeUnsignedLongLong
                                                : cc::AstTypeUnsignedLong) ||
        !virbuild_value_integer_constant(V, V->extra[call.c + 3], &size) ||
        (size != 1 && size != 2 && size != 4 && size != 8))
        return;
    for (unsigned side = 0; side < 2; side++) {
        uint32_t ptr = V->extra[call.c + 1 + side];
        vir::Insn literal = V->insns[V->extra[call.c + 2 - side]].insn;
        if (V->insns[ptr].insn.type != vir::Type::Ptr ||
            literal.op != vir::Op::Symaddr ||
            CODEGEN_REFERENCE_KIND(literal.a) != CodegenReferenceString ||
            literal.b || literal.c)
            continue;
        const Cstr *str = &c->strs[CODEGEN_REFERENCE_INDEX(literal.a)];
        if (str->esz != 1 || size > str->n)
            continue;
        uint64_t bits = 0;
        for (int i = 0; i < size; i++)
            bits |= static_cast<uint64_t>(static_cast<unsigned char>(str->s[i]))
                    << (8 * i);
        vir::Type type;
        if (size == 8) {
            type = vir::Type::I64;
        } else {
            type = vir::Type::I32;
        }
        uint32_t value =
            virbuild_constant_integer(e, type, static_cast<int64_t>(bits));
        V->insns[id].insn = VCC_LITERAL(vir::Insn, vir::Op::Load, type,
                                        (uint16_t)(size == 8   ? 3
                                                   : size == 4 ? 2
                                                               : size == 2),
                                        ptr, 0, 0);
        if (branch) {
            V->insns[trunc].insn = VCC_LITERAL(vir::Insn, vir::Op::Icmp,
                                               vir::Type::I32, 1, id, value, 0);
        } else {
            V->insns[trunc].insn = VCC_LITERAL(vir::Insn, vir::Op::Nop,
                                               vir::Type::Void, 0, 0, 0, 0);
            V->insns[q].insn.a = id;
            V->insns[q].insn.b = value;
        }
        return;
    }
}

/* the C library function a call's callee names, NULL if it may be the
 * program's own (defined here, static, an asm label, -fno-builtin) */
static const char *virbuild_library_callee(CodegenContext *e,
                                           const vir::Insn *fn)
{
    cc::Context *c = e->compile_context;

    if (fn->op != vir::Op::Symaddr || fn->b || fn->c)
        return nullptr;
    uint32_t index = CODEGEN_REFERENCE_INDEX(fn->a);

    if (CODEGEN_REFERENCE_KIND(fn->a) == CodegenReferenceName) {
        if (index >= 0x8000000u)
            return nullptr;
        const char *name = cc::builtin_name_get(index);

        if (!strncmp(name, "__builtin_", 10))
            name += 10;
        return name;
    }
    if (CODEGEN_REFERENCE_KIND(fn->a) != CodegenReferenceSymbol)
        return nullptr;
    const cc::Sym *y = &c->syms[index];

    /* (a definition in this unit is what runs after inlining, as clang) */
    if ((y->flags & cc::AstSymbolFlagDefined) || y->body ||
        y->kind != cc::AstSymbolFunction || y->sc == cc::AstStorageStatic ||
        !(y->flags & cc::AstSymbolFlagGlobal) ||
        codegen_symbol_attributes(c, index)->asmname ||
        e->unit->options->no_builtin)
        return nullptr;
    for (auto disabled_builtin : e->unit->options->disabled_builtins)
        if (disabled_builtin)
            return nullptr;
    if (CODEGEN_IDENTIFIER_IS(y->name, "strlen"))
        return "strlen";
    if (CODEGEN_IDENTIFIER_IS(y->name, "strcpy"))
        return "strcpy";
    return nullptr;
}

/* the string literal a pointer points into, its length from there in *length;
 * false if it is not one of bytes with a terminator after it */
static bool virbuild_literal_string(CodegenContext *e, uint32_t v,
                                    uint64_t *length)
{
    VirbuildContext *V = e->vir_builder;
    const vir::Insn *at = &V->insns[v].insn;

    if (at->op != vir::Op::Symaddr ||
        CODEGEN_REFERENCE_KIND(at->a) != CodegenReferenceString)
        return false;
    const Cstr *str = &e->compile_context->strs[CODEGEN_REFERENCE_INDEX(at->a)];
    uint64_t offset =
        static_cast<uint64_t>(at->b) | static_cast<uint64_t>(at->c) << 32;

    if (str->esz != 1 || offset >= str->n)
        return false;
    const char *end =
        static_cast<const char *>(memchr(str->s + offset, 0, str->n - offset));

    if (!end)
        return false;
    *length = static_cast<uint64_t>(end - (str->s + offset));
    return true;
}

/* strlen of a string literal is its length, and strcpy of a short one whose
 * result nothing reads is a copy of its bytes: what an inlined argument makes
 * known only here (std::string("abc")). */
static void virbuild_literal_string_call_fold(CodegenContext *e,
                                              const VirbuildSimplifyState *S,
                                              uint32_t q)
{
    VirbuildContext *V = e->vir_builder;
    vir::Insn call = V->insns[q].insn;

    if (q >= S->constant_start || V->extra[call.c] < 1 || V->extra[call.c] > 2)
        return;
    const char *name = virbuild_library_callee(e, &V->insns[call.a].insn);

    if (!name)
        return;
    uint32_t arguments = V->extra[call.c];
    uint32_t source = virbuild_value_resolve(V, V->extra[call.c + arguments]);
    uint64_t length;

    if (arguments == 1 && !strcmp(name, "strlen") &&
        call.type == vir::Type::I64 &&
        virbuild_literal_string(e, source, &length)) {
        V->forward[q] = virbuild_constant_integer(e, vir::Type::I64,
                                                  static_cast<int64_t>(length));
        V->insns[q].insn =
            VCC_LITERAL(vir::Insn, vir::Op::Nop, vir::Type::Void, 0, 0, 0, 0);
    } else if (arguments == 2 && !strcmp(name, "strcpy") && !S->use_counts[q] &&
               virbuild_literal_string(e, source, &length) && length < 128) {
        uint32_t destination = virbuild_value_resolve(V, V->extra[call.c + 1]);
        /* (an argument passed as an integer, a pointer local read from its slot: memcpy takes a ptr) */
        if (V->insns[destination].insn.type != vir::Type::Ptr)
            return;
        uint32_t bytes = virbuild_constant_integer(
            e, vir::Type::I64, static_cast<int64_t>(length) + 1);

        V->insns[q].insn =
            VCC_LITERAL(vir::Insn, vir::Op::Memcpy, vir::Type::Void, 0,
                        destination, source, bytes);
    }
}

/* Size the workspace before assigning pointers: growth may move the backing allocation.
 * Every table except the trailing byte flags has four-byte alignment. */
static size_t virbuild_simplify_layout(CodegenContext *e,
                                       VirbuildSimplifyState *S, char *base,
                                       size_t kc, size_t hc)
{
    VirbuildContext *V = e->vir_builder;
    size_t nv = static_cast<size_t>(V->insn_count) + 1,
           block_count = static_cast<size_t>(V->block_count) + 1,
           nr = static_cast<size_t>(V->block_order_count) + 1;
    size_t used = 0;

#define VIRBUILD_TABLE(field, count)                                           \
    do {                                                                       \
        size_t bytes;                                                          \
        if (base)                                                              \
            S->field = static_cast<__typeof__(S->field)>(                      \
                static_cast<void *>(base + used));                             \
        if (!common::checked_multiply((size_t)(count), sizeof *S->field,       \
                                      &bytes) ||                               \
            !common::checked_add(used, bytes, &used))                          \
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));                 \
    } while (0)
    VIRBUILD_TABLE(stack, nv > 2 * block_count ? nv : 2 * block_count);
    VIRBUILD_TABLE(table_log, 2 * nv);
    VIRBUILD_TABLE(end_generations, block_count);
    VIRBUILD_TABLE(immediate_dominators, block_count);
    VIRBUILD_TABLE(dominator_first_child, block_count);
    VIRBUILD_TABLE(dominator_next_sibling, block_count);
    VIRBUILD_TABLE(reverse_postorder_index, block_count);
    VIRBUILD_TABLE(writers, nv);
    VIRBUILD_TABLE(loop_innermost, nr);
    VIRBUILD_TABLE(loop_start, nr);
    VIRBUILD_TABLE(loop_end, nr);
    VIRBUILD_TABLE(loop_parent, nr);
    VIRBUILD_TABLE(value_entries, 2 * nv + 1);
    /* Only this suffix needs zeroing on reuse. */
    size_t clear = used;
    VIRBUILD_TABLE(value_table, hc);
    VIRBUILD_TABLE(constant_table, kc);
    VIRBUILD_TABLE(use_counts, 2 * nv);
    VIRBUILD_TABLE(positions, nv);
    VIRBUILD_TABLE(block_end_positions, block_count);
    VIRBUILD_TABLE(loop_is_merged, nr);
#undef VIRBUILD_TABLE
    if (base)
        memset(base + clear, 0, used - clear);
    return used;
}

VPRIV void virbuild_function_simplify(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    VirbuildSimplifyState S = {.stack = nullptr};
    uint32_t *stk, ns = 0;
    bool has_memcmp = false;

    uint64_t hc = 16, kc = 16, nonconst = 0;

    S.constant_start = V->insn_count;
    for (uint32_t i = 0; i < V->insn_count; i++)
        nonconst += V->insns[i].block != VIRBUILD_BLOCK_NONE;
    while (kc < 2 * (static_cast<uint64_t>(V->insn_count) + 64))
        kc *= 2;
    while (hc < 2 * nonconst + 2)
        hc *= 2;
    if (kc > UINT32_MAX || hc > UINT32_MAX)
        virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
    S.constant_table_mask = static_cast<uint32_t>(kc - 1);
    S.value_table_mask = static_cast<uint32_t>(hc - 1);
    size_t need = virbuild_simplify_layout(e, &S, nullptr, kc, hc);
    void *buf = virbuild_pass_scratch_get(e, need);
    virbuild_simplify_layout(e, &S, static_cast<char *>(buf), kc, hc);
    stk = S.stack;
    uint32_t *pointer_copies = S.use_counts + S.constant_start + 1;
    /* uses */
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];

        for (uint32_t p = V->blocks[b].first_parameter; p; p = V->insns[p].next)
            if (V->forward[p] == p)
                VIRBUILD_FOR_EACH_OPERAND(
                    V, p, o,
                    virbuild_use_count_increment(
                        V, &S, virbuild_value_resolve(V, *o)));
        for (uint32_t q = V->blocks[b].first_insn;; q = V->insns[q].next) {
            uint32_t x;
            if (q) {
                x = q;
            } else {
                x = V->blocks[b].terminator;
            }

            if (!x)
                break;
            if (virbuild_value_resolve(V, x) == x &&
                !virbuild_promote_store_is_dead(V, x)) {
                VIRBUILD_FOR_EACH_OPERAND(
                    V, x, o,
                    virbuild_use_count_increment(
                        V, &S, virbuild_value_resolve(V, *o)));
                if (!has_memcmp && V->insns[x].insn.op == vir::Op::Call) {
                    vir::Insn fn =
                        V->insns[virbuild_value_resolve(V, V->insns[x].insn.a)]
                            .insn;
                    if (fn.op == vir::Op::Symaddr &&
                        CODEGEN_REFERENCE_KIND(fn.a) == CodegenReferenceSymbol)
                        has_memcmp = CODEGEN_IDENTIFIER_IS(
                            e->compile_context
                                ->syms[CODEGEN_REFERENCE_INDEX(fn.a)]
                                .name,
                            "memcmp");
                }
                if (V->insns[x].insn.op == vir::Op::I2p)
                    pointer_copies[virbuild_value_resolve(
                        V, V->insns[x].insn.a)]++;
            }
            if (!q)
                break;
        }
    }
    /* Pointer-only views need no separately allocated integer carrier. */
    for (uint32_t q = 0; q < S.constant_start; q++) {
        vir::Insn *in = &V->insns[q].insn;
        if (in->op == vir::Op::Load && in->type == vir::Type::I64 &&
            !(in->flags & (vir::VirInsnFlagVol | vir::VirInsnFlagMs)) &&
            VIR_INSN_FLAG_WIDTH_LOG2(in->flags) == 3 && pointer_copies[q] &&
            pointer_copies[q] == S.use_counts[q])
            in->type = vir::Type::Ptr;
    }
    /* rewriting and numbering over the dominator tree */
    virbuild_block_dominators_compute(e, &S);
    virbuild_far_load_init(e, &S);
    {
        uint32_t top = 0, *bst = S.stack;

        bst[top++] = V->block_order[0], bst[top++] = 0;
        while (top) {
            uint32_t ph = bst[--top], b = bst[--top];

            if (ph) { /* leaving b: its entries go */
                while (S.table_log_count > ph - 1) {
                    S.table_log_count--;
                    S.value_table[S.table_log[S.table_log_count]] = 0;
                    S.value_entry_count--;
                }
                continue;
            }
            bst[top++] = b, bst[top++] = S.table_log_count + 1;
            if (V->blocks[b].predecessor_count == 1) {
                S.memory_generation =
                    S.end_generations
                        [V->predecessors[V->blocks[b].predecessor_first]];
            } else {
                S.memory_generation = ++S.block_generations;
            }
            S.block = ++S.block_generations;
            virbuild_block_values_number(e, &S, b);
            /* a terminator that writes (an invoke: a call that may unwind)
               ends the memory state too: no successor reuses it */
            uint32_t end = V->blocks[b].terminator;
            if (end && (vir::opcode_info(V->insns[end].insn.op).effects &
                        (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)))
                S.memory_generation = ++S.block_generations;
            S.end_generations[b] = S.memory_generation;
            for (uint32_t c = S.dominator_first_child[b];
                 c != VIRBUILD_BLOCK_NONE; c = S.dominator_next_sibling[c])
                bst[top++] = c, bst[top++] = 0;
        }
    }
    virbuild_address_offsets_fold(e, &S);
    /* what nothing reads */
    for (uint32_t i = 0; i < V->block_order_count; i++)
        for (uint32_t q = V->blocks[V->block_order[i]].first_insn; q;
             q = V->insns[q].next)
            if (q < S.constant_start && virbuild_value_resolve(V, q) == q &&
                !S.use_counts[q])
                stk[ns++] = q;
    while (ns) {
        uint32_t q = stk[--ns];
        vir::Op op = V->insns[q].insn.op;
        uint32_t eff = vir::opcode_info(op).effects;

        if (virbuild_value_resolve(V, q) != q || S.use_counts[q] ||
            V->insns[q].block == VIRBUILD_BLOCK_NONE)
            continue;
        if (op == vir::Op::Load
                ? (V->insns[q].insn.flags & vir::VirInsnFlagVol) != 0
                : ((eff & static_cast<uint32_t>(
                              ~(vir::VirEffectUf | vir::VirEffectF))) !=
                       vir::VirEffectP ||
                   op == vir::Op::Bparam ||
                   op ==
                       vir::Op::
                           Param)) /* (FP status flags are not kept: no FENV_ACCESS) */
            continue;
        VIRBUILD_FOR_EACH_OPERAND(V, q, o, {
            uint32_t x = virbuild_value_resolve(V, *o);

            virbuild_use_count_decrement(V, &S, x);
            if (x < S.constant_start &&
                V->insns[x].block != VIRBUILD_BLOCK_NONE && !S.use_counts[x] &&
                V->insns[x].insn.op != vir::Op::Bparam)
                stk[ns++] = x;
        });
        V->forward[q] =
            virbuild_simplify_undefined_value(e, &S, V->insns[q].insn.type);
    }
    for (auto entry : V->block_order_range())
        for (uint32_t q = V->blocks[entry].first_insn; q; q = V->insns[q].next)
            if (V->insns[q].insn.op == vir::Op::Call && V->forward[q] == q)
                virbuild_literal_string_call_fold(e, &S, q);
    for (uint32_t i = 0; has_memcmp && i < V->block_order_count; i++) {
        const VirbuildPreirBlock *block = &V->blocks[V->block_order[i]];
        for (uint32_t q = block->first_insn; q; q = V->insns[q].next)
            if (V->insns[q].insn.op == vir::Op::Icmp && V->forward[q] == q)
                virbuild_literal_memcmp_fold(e, &S, q);
        uint32_t term = block->terminator;
        if (term && V->insns[term].insn.op == vir::Op::Brif)
            virbuild_literal_memcmp_fold(e, &S, term);
    }
}

namespace codegen
{

/* ---- what the simplifier on VIR asks the compiler (vir::SimplifyHost) ---- */

/* the symbol fn names is memcmp, declared int memcmp(const void *, const void *, size_t) and
   the C library's (not defined here, static, an asm label, -fno-builtin) */
static bool virbuild_memcmp_callee(CodegenContext *e, const vir::Insn *fn)
{
    cc::Context *c = e->compile_context;

    if (fn->op != vir::Op::Symaddr ||
        CODEGEN_REFERENCE_KIND(fn->a) != CodegenReferenceSymbol || fn->b ||
        fn->c)
        return false;
    uint32_t symid = CODEGEN_REFERENCE_INDEX(fn->a);
    const cc::Sym *y = &c->syms[symid];
    if (!CODEGEN_IDENTIFIER_IS(y->name, "memcmp") ||
        y->kind != cc::AstSymbolFunction || y->body ||
        y->sc == cc::AstStorageStatic ||
        !(y->flags & cc::AstSymbolFlagGlobal) ||
        codegen_symbol_attributes(c, symid)->asmname ||
        e->unit->options->no_builtin)
        return false;
    for (auto disabled_builtin : e->unit->options->disabled_builtins)
        if (disabled_builtin)
            return false;
    const cc::Ctype *ft = T(c, y->ty);
    auto size_kind = cc::AstTypeUnsignedLong;

    if (CODEGEN_IS_WIN64(c))
        size_kind = cc::AstTypeUnsignedLongLong;
    return ft->kind == cc::AstTypeFunction && ft->n == 3 &&
           !(ft->flags &
             (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) &&
           KIND(c, ft->base) == cc::AstTypeInt &&
           codegen_type_is_pointer(c, c->params[ft->aux]) &&
           codegen_type_is_pointer(c, c->params[ft->aux + 1]) &&
           KIND(c, T(c, c->params[ft->aux])->base) == cc::AstTypeVoid &&
           KIND(c, T(c, c->params[ft->aux + 1])->base) == cc::AstTypeVoid &&
           KIND(c, c->params[ft->aux + 2]) == size_kind;
}

static vir::LibraryFunction virbuild_host_library_function(const void *host,
                                                           const vir::Insn *fn)
{
    auto *e = static_cast<CodegenContext *>(const_cast<void *>(host));

    if (virbuild_memcmp_callee(e, fn))
        return vir::LibraryFunction::Memcmp;
    const char *name = virbuild_library_callee(e, fn);

    if (name && !strcmp(name, "strlen"))
        return vir::LibraryFunction::Strlen;
    if (name && !strcmp(name, "strcpy"))
        return vir::LibraryFunction::Strcpy;
    return vir::LibraryFunction::None;
}

static bool virbuild_host_named_memcmp(const void *host, const vir::Insn *fn)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    return fn->op == vir::Op::Symaddr &&
           CODEGEN_REFERENCE_KIND(fn->a) == CodegenReferenceSymbol &&
           CODEGEN_IDENTIFIER_IS(
               e->compile_context->syms[CODEGEN_REFERENCE_INDEX(fn->a)].name,
               "memcmp");
}

static const char *
virbuild_host_string_bytes(const void *host, uint32_t reference, uint64_t *size)
{
    const auto *e = static_cast<const CodegenContext *>(host);

    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceString)
        return nullptr;
    const Cstr *str =
        &e->compile_context->strs[CODEGEN_REFERENCE_INDEX(reference)];

    if (str->esz != 1)
        return nullptr;
    *size = str->n;
    return str->s;
}

static bool virbuild_host_returns_twice(const void *host,
                                        const vir::Insn *callee)
{
    return virbuild_call_returns_twice(
        static_cast<CodegenContext *>(const_cast<void *>(host)), callee);
}

VPRIV vir::SimplifyHost virbuild_simplify_host(CodegenContext *e)
{
    return vir::SimplifyHost{.host = e,
                             .library_function = virbuild_host_library_function,
                             .named_memcmp = virbuild_host_named_memcmp,
                             .string_bytes = virbuild_host_string_bytes,
                             .returns_twice = virbuild_host_returns_twice,
                             .x86_operator_is = ::x64_x86_operator_is,
                             .x86_operator_code = ::x64_x86_operator_code,
                             .x86_shift_immediate_code =
                                 x64_x86_shift_immediate_code};
}

} // namespace codegen
