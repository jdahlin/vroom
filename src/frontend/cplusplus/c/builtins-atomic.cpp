/* vcc front end: __atomic_*, __c11_atomic_* and __sync_* calls; see builtin-table.c for where a builtin's other facts live */
module;

#include <algorithm>
#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/*
 * GNU __atomic_* calls.  Argument layout (P: pointer to the atomic object
 * of type T, size 1/2/4/8/16; M: memory order, converted to int):
 *   load_n(P, M) -> T            store_n(P, T, M)          exchange_n(P, T, M) -> T
 *   compare_exchange_n(P, T *expected, T desired, bool weak, M, M) -> bool
 *   load(P, T *ret, M)           store(P, T *val, M)       exchange(P, T *val, T *ret, M)
 *   compare_exchange(P, T *expected, T *desired, bool weak, M, M) -> bool
 *   fetch_op / op_fetch(P, T, M) -> T (integers; pointers: bytes, as GCC)
 */
/* the number of arguments the builtin's node has (the orders included) */
static int atomic_arguments(int id)
{
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto nargs = common::indexed_table<
        uint8_t, (CcBuiltinAtomicCmpxchg - CcBuiltinAtomicLoadN) + 1>(
        {{CcBuiltinAtomicLoadN - CcBuiltinAtomicLoadN, 2},
         {CcBuiltinAtomicStoreN - CcBuiltinAtomicLoadN, 3},
         {CcBuiltinAtomicExchangeN - CcBuiltinAtomicLoadN, 3},
         {CcBuiltinAtomicCmpxchgN - CcBuiltinAtomicLoadN, 6},
         {CcBuiltinAtomicLoad - CcBuiltinAtomicLoadN, 3},
         {CcBuiltinAtomicStore - CcBuiltinAtomicLoadN, 3},
         {CcBuiltinAtomicExchange - CcBuiltinAtomicLoadN, 4},
         {CcBuiltinAtomicCmpxchg - CcBuiltinAtomicLoadN, 6}});
    if (id <= CcBuiltinAtomicCmpxchg)
        return nargs[id - CcBuiltinAtomicLoadN];
    if (id == CcBuiltinSyncValCas || id == CcBuiltinSyncBoolCas)
        return 4;
    if (id == CcBuiltinSyncSynchronize)
        return 1;
    if (id == CcBuiltinAtomicTestAndSet || id == CcBuiltinAtomicClear)
        return 2;
    return 3;
}

/* whether b is one of the calls cc_builtin_atomic_build makes */
bool builtin_is_atomic(const Builtin *b)
{
    int id = b->id;
    return (id >= CcBuiltinAtomicLoadN && id <= CcBuiltinAtomicMinFetch) ||
           id == CcBuiltinAtomicTestAndSet || id == CcBuiltinAtomicClear ||
           id == CcBuiltinSyncValCas || id == CcBuiltinSyncBoolCas ||
           id == CcBuiltinSyncLockRelease || id == CcBuiltinSyncSynchronize;
}

/* the arguments of a call of b as written, and what it returns: 0 void, 1
   bool, 2 the type pointed to by the first argument, 3 int, 4 unsigned */
void builtin_atomic_shape(const Builtin *b, int *written, int *result)
{
    int id = b->id;
    *written = atomic_arguments(id);
    if (b->sig[0] == 's')
        (*written)--;
    if (b->sig[1] == 'c')
        (*written)--;
    if (id == CcBuiltinSyncLockRelease)
        *written = 1;
    switch (id) {
    case CcBuiltinAtomicCmpxchgN:
    case CcBuiltinAtomicCmpxchg:
    case CcBuiltinSyncBoolCas:
    case CcBuiltinAtomicTestAndSet:
        *result = 1;
        break;
    case CcBuiltinAtomicStoreN:
    case CcBuiltinAtomicLoad:
    case CcBuiltinAtomicStore:
    case CcBuiltinAtomicExchange:
    case CcBuiltinAtomicClear:
    case CcBuiltinSyncLockRelease:
    case CcBuiltinSyncSynchronize:
        *result = 0;
        break;
    default:
        *result = 2;
        if (b->sig[1] == 'i')
            *result = 3;
        if (b->sig[1] == 'u')
            *result = 4;
        break;
    }
}

uint32_t builtin_atomic_build(Context *c, const Builtin *b, uint32_t loc)
{
    IdList args;

    builtin_arguments_parse(c, &args);
    if (b->sig[0] == 's' && (b->id == CcBuiltinAtomicFetchNand ||
                             b->id == CcBuiltinAtomicNandFetch)) {
        diag::Span r = {
            .b = loc,
            .e = pp::token_end_find(c->p, loc)}; /* the builtin's name */

        report_warning(
            c, "sync-fetch-and-nand-semantics-changed", true, {}, c->args_rp,
            common::vspan(&r, 1), {},
            "the semantics of this intrinsic changed with GCC version 4.4 - "
            "the newer semantics are provided here");
    }
    return builtin_atomic_apply(c, b, &args, loc);
}

/* the call of b with the arguments parsed (or built by another front end):
   their conversions and the node */
uint32_t builtin_atomic_apply(Context *c, const Builtin *b,
                              IdList *argument_list, uint32_t loc)
{
    int id = b->id, want = atomic_arguments(id);
    IdList &args = *argument_list;
    AstQualifiedType pt = 0, t = 0, rt = type_basic(AstTypeVoid), tp = 0;

    for (auto &arg : args)
        arg = conversion_decay(c, arg);
    if (id ==
        CcBuiltinSyncSynchronize) { /* a full barrier: __atomic_thread_fence(seq_cst) */
        if (!args.empty())
            builtin_arity_check(c, loc, 0, &args);
        args.clear();
        id_list_append(&args,
                       node_integer_new(c, 5, type_basic(AstTypeInt), loc));
        return builtin_node_new(c, CcBuiltinAtomicThreadFence,
                                type_basic(AstTypeVoid), loc, &args);
    }
    if (id == CcBuiltinSyncLockRelease &&
        args.size() == 1) { /* __atomic_store_n(p, 0, release) */
        id_list_append(&args,
                       node_integer_new(c, 0, type_basic(AstTypeInt), loc));
        id_list_append(&args,
                       node_integer_new(c, 3, type_basic(AstTypeInt), loc));
        id = CcBuiltinAtomicStoreN;
    }
    if (b->sig[0] == 's' &&
        static_cast<int>(args.size()) ==
            want - 1) /* __sync_*: sequentially consistent */
        id_list_append(&args,
                       node_integer_new(c, 5, type_basic(AstTypeInt), loc));
    if (b->sig[1] == 'c' &&
        args.size() ==
            5) { /* __c11_atomic_compare_exchange_*: weak goes before the orders */
        id_list_append(&args, args[4]);
        args[4] = args[3];
        args[3] = node_integer_new(c, 0, type_basic(AstTypeInt), loc);
    }
    if (static_cast<int>(args.size()) != want) {
        builtin_arity_check(c, loc, static_cast<unsigned>(want), &args);
        return node_integer_new(c, 0, type_basic(AstTypeInt), loc);
    }
    pt = node_at(c, args[0])->ty;
    if (!type_is_pointer(c, pt)) {
        diag::Span r = node_range(c, args[0]);

        report(c, "error", loc, common::vspan(&r, 1), {},
               "address argument to atomic builtin must be a pointer ('%s' "
               "invalid)",
               tyname(c, pt));
        return node_integer_new(c, 0, type_basic(AstTypeInt), loc);
    }
    if (b->sig[1] == 'i' ||
        b->sig[1] ==
            'u') { /* __sync_fetch_and_{,u}{max,min}: volatile int * / unsigned * */
        int selected = 0;
        if (b->sig[1] == 'i') {
            selected = AstTypeInt;
        } else {
            selected = AstTypeUnsignedInt;
        }
        AstQualifiedType it = type_basic(selected);

        args[0] = conversion_apply(
            c, args[0], type_pointer(c, (it | AstQualifierVolatile)));
        pt = node_at(c, args[0])->ty;
    }
    if (id == CcBuiltinAtomicTestAndSet || id == CcBuiltinAtomicClear) {
        /* (p, order) on the byte at p: __atomic_exchange_n(p, 1, o) != 0 / __atomic_store_n(p, 0, o) */
        AstQualifiedType bt = type_basic(AstTypeUnsignedChar);
        uint32_t r = 0;
        IdList a;

        id_list_init(c, &a);
        id_list_append(
            &a, cast_insert(c, args[0],
                            type_pointer(c, (bt | (ast_type_qualifiers(
                                                       type_at(c, pt)->base) &
                                                   AstQualifierVolatile))),
                            AstCastNop));
        I128 selected_2 = 0;
        if (id == CcBuiltinAtomicClear) {
            selected_2 = 0;
        } else {
            selected_2 = 1;
        }
        id_list_append(&a, node_integer_new(c, selected_2, bt, loc));
        id_list_append(&a,
                       conversion_apply(c, args[1], type_basic(AstTypeInt)));
        if (id == CcBuiltinAtomicClear)
            return builtin_node_new(c, CcBuiltinAtomicStoreN,
                                    type_basic(AstTypeVoid), loc, &a);
        r = builtin_node_new(c, CcBuiltinAtomicExchangeN, bt, loc, &a);
        return conversion_apply(c, r, type_basic(AstTypeBool));
    }
    t = ast_type_unqualified(type_at(c, pt)->base);
    tp = type_pointer(c, t);
    if (!(type_at(c, t)->size == 1 || type_at(c, t)->size == 2 ||
          type_at(c, t)->size == 4 || type_at(c, t)->size == 8 ||
          type_at(c, t)->size == 16) &&
        !(((id >= CcBuiltinAtomicLoad && id <= CcBuiltinAtomicCmpxchg) ||
           !strncmp(b->name, "__c11_atomic_", 13)) &&
          type_size(c, t))) {
        report_error(c, loc,
                     "address argument to atomic builtin must be a pointer "
                     "to 1,2,4,8 or 16 byte type ('%s' invalid)",
                     tyname(c, pt));
        return node_integer_new(c, 0, type_basic(AstTypeInt), loc);
    }
    switch (id) {
    case CcBuiltinAtomicLoadN:
        rt = t;
        break;
    case CcBuiltinAtomicStoreN:
        args[1] = conversion_apply(c, args[1], t);
        break;
    case CcBuiltinAtomicExchangeN:
        args[1] = conversion_apply(c, args[1], t);
        rt = t;
        break;
    case CcBuiltinAtomicCmpxchgN:
        args[1] = conversion_apply(c, args[1], tp);
        args[2] = conversion_apply(c, args[2], t);
        args[3] = conversion_apply(c, args[3], type_basic(AstTypeBool));
        rt = type_basic(AstTypeBool);
        break;
    case CcBuiltinAtomicLoad:
    case CcBuiltinAtomicStore:
        args[1] = conversion_apply(c, args[1], tp);
        break;
    case CcBuiltinAtomicExchange:
        args[1] = conversion_apply(c, args[1], tp);
        args[2] = conversion_apply(c, args[2], tp);
        break;
    case CcBuiltinAtomicCmpxchg:
        args[1] = conversion_apply(c, args[1], tp);
        args[2] = conversion_apply(c, args[2], tp);
        args[3] = conversion_apply(c, args[3], type_basic(AstTypeBool));
        rt = type_basic(AstTypeBool);
        break;
    case CcBuiltinSyncValCas:
    case cc::
        CcBuiltinSyncBoolCas: /* (p, old, new) -> previous *p, or whether it was old */
        if (!type_is_integer(c, t) && !type_is_pointer(c, t))
            report_error(c, loc,
                         "address argument to atomic operation must be a "
                         "pointer to integer or pointer ('%s' invalid)",
                         tyname(c, pt));
        args[1] = conversion_apply(c, args[1], t);
        args[2] = conversion_apply(c, args[2], t);
        if (id == CcBuiltinSyncValCas) {
            rt = t;
        } else {
            rt = type_basic(AstTypeBool);
        }
        break;
    case CcBuiltinAtomicFetchMax:
    case CcBuiltinAtomicFetchMin:
    case CcBuiltinAtomicMaxFetch:
    case CcBuiltinAtomicMinFetch:
        if (!type_is_integer(c, t) ||
            type_kind(c, t) ==
                AstTypeBool) /* floating max/min: not supported yet */
            report_error(c, loc,
                         "address argument to atomic operation must be a "
                         "pointer to integer");
        args[1] = conversion_apply(c, args[1], t);
        rt = t;
        break;
    case CcBuiltinAtomicFetchNand:
    case CcBuiltinAtomicNandFetch:
        if (!type_is_integer(c, t))
            report_error(c, loc,
                         "address argument to atomic operation must be a "
                         "pointer to integer");
        args[1] = conversion_apply(c, args[1], t);
        rt = t;
        break;
    default: /* fetch_op / op_fetch */
        if (!type_is_integer(c, t) && !type_is_pointer(c, t))
            report_error(c, loc,
                         "address argument to atomic operation must be a "
                         "pointer to integer or pointer ('%s' invalid)",
                         tyname(c, pt));
        args[1] = conversion_apply(c, args[1],
                                   type_is_pointer(c, t) ? c->t_ptrdiff : t);
        if (type_is_pointer(c, t) && !strncmp(b->name, "__c11_atomic_", 13)) {
            /* clang: the C11 forms add a number of elements, as pointer
               arithmetic does; GNU's __atomic_* and __sync_* a number of
               bytes */
            uint64_t size = type_size(c, type_at(c, t)->base);
            if (size > 1)
                args[1] = node_binary_new(
                    c, lex::LexTokenStar, c->t_ptrdiff, args[1],
                    node_integer_new(c, size, c->t_ptrdiff, loc), loc);
        }
        rt = t;
        break;
    }
    for (int i = want -
                 (id == CcBuiltinAtomicCmpxchgN || id == CcBuiltinAtomicCmpxchg
                      ? 2
                      : 1);
         i < want; i++)
        args[i] = conversion_apply(c, args[i], type_basic(AstTypeInt));
    if (((id >= CcBuiltinAtomicLoadN && id <= CcBuiltinAtomicMinFetch) ||
         id == CcBuiltinSyncValCas || id == CcBuiltinSyncBoolCas) &&
        (atomic_wide_type_is_wide(c, t) ||
         /* a record's value operands and results are objects: the generic
            forms with temporaries, as for a wide type */
         (id <= CcBuiltinAtomicCmpxchgN && type_is_record(c, t))))
        return atomic_wide_builtin_build(c, id, t, &args, loc);
    return builtin_node_new(c, id, rt, loc, &args);
}

/* The always query is a constant expression; its pointer is unevaluated.
 * Only widths emitted as native atomic operations are guaranteed lock-free.
 * In particular, Linux 16-byte accesses currently use libatomic. */
uint32_t builtin_atomic_lock_free_build(Context *c, const Builtin *b,
                                        uint32_t loc)
{
    IdList args;
    builtin_arguments_parse(c, &args);
    return builtin_atomic_lock_free_apply(c, b, &args, loc);
}

/* the query with its arguments parsed (or built by another front end) */
uint32_t builtin_atomic_lock_free_apply(Context *c, const Builtin *b,
                                        IdList *argument_list, uint32_t loc)
{
    IdList &args = *argument_list;
    unsigned want = 2;
    if (!strcmp(b->name, "__c11_atomic_is_lock_free"))
        want = 1;
    if (args.size() != want) {
        builtin_arity_check(c, loc, want, &args);
        return node_error_new(c, loc);
    }
    bool always = !strcmp(b->name, "__atomic_always_lock_free");
    uint32_t size =
        conversion_apply(c, conversion_decay(c, args[0]), c->t_size);
    uint32_t pointer = 0;
    if (want == 2) {
        pointer = conversion_decay(c, args[1]);
    } else {
        pointer = node_integer_new(c, 0, c->t_size, loc);
    }
    uint64_t alignment = 0;
    if (type_is_pointer(c, node_at(c, pointer)->ty)) {
        alignment =
            type_alignment(c, type_at(c, node_at(c, pointer)->ty)->base);
    } else {
        alignment = 1;
    }
    Value cv{}, pv{};
    bool constant = constant_eval(c, size, &cv) && cv.kind == CcValueInteger &&
                    cv.ice && !builtin_has_effects(c, size, true);
    if (constant_eval(c, pointer, &pv) &&
        (pv.kind == CcValueInteger || pv.kind == CcValueAddress)) {
        if (pv.kind == CcValueInteger ||
            (!pv.sym && !pv.str && !pv.label && !pv.sublabel)) {
            alignment = pv.i ? static_cast<uint64_t>(pv.i) &
                                   (0 - static_cast<uint64_t>(pv.i))
                             : UINT64_MAX;
        } else if (pv.sym) {
            alignment = type_alignment(c, c->syms[pv.sym].ty);
            alignment = std::max<uint64_t>(c->syms[pv.sym].align, alignment);
            if (pv.i) {
                uint64_t offset_align = static_cast<uint64_t>(pv.i) &
                                        (0 - static_cast<uint64_t>(pv.i));
                common::keep_min(alignment, offset_align);
            }
        }
    }
    uint32_t address = pointer;
    while (node_at(c, address)->op == AstNodeCast)
        address = node_at(c, address)->a;
    if (node_at(c, address)->op == AstNodeAddress &&
        node_at(c, node_at(c, address)->a)->op == AstNodeMember) {
        const Node *member = node_at(c, node_at(c, address)->a);
        uint64_t member_align = c->types.tags[member->b].f[member->c].align;
        common::keep_min(alignment, member_align);
    }
    pointer = conversion_apply(c, pointer,
                               type_pointer(c, type_basic(AstTypeVoid) |
                                                   AstQualifierConst |
                                                   AstQualifierVolatile));
    bool native = constant &&
                  (cv.i == 1 || cv.i == 2 || cv.i == 4 || cv.i == 8) &&
                  alignment >= static_cast<uint64_t>(cv.i);
    if (always) {
        if (!constant)
            report_error(c, loc, "argument to '%s' must be a constant integer",
                         b->name);
        return node_integer_new(c, native, type_basic(AstTypeBool), loc);
    }
    /* Like GCC/Clang, a query resolved from size/alignment does not
	 * evaluate the optional pointer. The runtime path evaluates it once. */
    if (native)
        return node_integer_new(c, 1, type_basic(AstTypeBool), loc);
    args.clear();
    id_list_append(&args, size);
    id_list_append(&args, pointer);
    if (c->o->target == pp::PpLinuxAarch64 || c->o->target == pp::PpWinArm64 ||
        target_is_x86_64(c) || pp::target_is_wasm(c->o->target))
        return atomic_wide_lock_free_runtime_build(c, &args, loc);
    return builtin_node_new(c, CcBuiltinAtomicLockFree, type_basic(AstTypeBool),
                            loc, &args);
}

} // namespace cc

} // extern "C++"
