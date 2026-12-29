/* vcc front end: __atomic_*, __c11_atomic_* and __sync_* calls; see builtin-table.c for where a builtin's other facts live */
#include <algorithm>
#include "common/keep-extremum.h"

#include "common/indexed-table.h"
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

/*
 * GNU __atomic_* calls.  Argument layout (P: pointer to the atomic object
 * of type AST_TYPE, size 1/2/4/8/16; M: memory order, converted to int):
 *   load_n(P, M) -> AST_TYPE            store_n(P, AST_TYPE, M)          exchange_n(P, AST_TYPE, M) -> AST_TYPE
 *   compare_exchange_n(P, AST_TYPE *expected, AST_TYPE desired, bool weak, M, M) -> bool
 *   load(P, AST_TYPE *ret, M)           store(P, AST_TYPE *val, M)       exchange(P, AST_TYPE *val, AST_TYPE *ret, M)
 *   compare_exchange(P, AST_TYPE *expected, AST_TYPE *desired, bool weak, M, M) -> bool
 *   fetch_op / op_fetch(P, AST_TYPE, M) -> AST_TYPE (integers; pointers: bytes, as GCC)
 */
/* the number of arguments the builtin's node has (the orders included) */
static int atomic_arguments(int id)
{
    // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
    static constexpr auto nargs = common::indexed_table<
        uint8_t, (cc::CcBuiltinAtomicCmpxchg - cc::CcBuiltinAtomicLoadN) + 1>(
        {{cc::CcBuiltinAtomicLoadN - cc::CcBuiltinAtomicLoadN, 2},
         {cc::CcBuiltinAtomicStoreN - cc::CcBuiltinAtomicLoadN, 3},
         {cc::CcBuiltinAtomicExchangeN - cc::CcBuiltinAtomicLoadN, 3},
         {cc::CcBuiltinAtomicCmpxchgN - cc::CcBuiltinAtomicLoadN, 6},
         {cc::CcBuiltinAtomicLoad - cc::CcBuiltinAtomicLoadN, 3},
         {cc::CcBuiltinAtomicStore - cc::CcBuiltinAtomicLoadN, 3},
         {cc::CcBuiltinAtomicExchange - cc::CcBuiltinAtomicLoadN, 4},
         {cc::CcBuiltinAtomicCmpxchg - cc::CcBuiltinAtomicLoadN, 6}});
    if (id <= cc::CcBuiltinAtomicCmpxchg)
        return nargs[id - cc::CcBuiltinAtomicLoadN];
    if (id == cc::CcBuiltinSyncValCas || id == cc::CcBuiltinSyncBoolCas)
        return 4;
    if (id == cc::CcBuiltinSyncSynchronize)
        return 1;
    if (id == cc::CcBuiltinAtomicTestAndSet || id == cc::CcBuiltinAtomicClear)
        return 2;
    return 3;
}

/* whether b is one of the calls cc_builtin_atomic_build makes */
CC_PRIVATE bool builtin_is_atomic(const cc::Builtin *b)
{
    int id = b->id;
    return (id >= cc::CcBuiltinAtomicLoadN &&
            id <= cc::CcBuiltinAtomicMinFetch) ||
           id == cc::CcBuiltinAtomicTestAndSet ||
           id == cc::CcBuiltinAtomicClear || id == cc::CcBuiltinSyncValCas ||
           id == cc::CcBuiltinSyncBoolCas ||
           id == cc::CcBuiltinSyncLockRelease ||
           id == cc::CcBuiltinSyncSynchronize;
}

/* the arguments of a call of b as written, and what it returns: 0 void, 1
   bool, 2 the type pointed to by the first argument, 3 int, 4 unsigned */
CC_PRIVATE void builtin_atomic_shape(const cc::Builtin *b, int *written,
                                     int *result)
{
    int id = b->id;
    *written = atomic_arguments(id);
    if (b->sig[0] == 's')
        (*written)--;
    if (b->sig[1] == 'c')
        (*written)--;
    if (id == cc::CcBuiltinSyncLockRelease)
        *written = 1;
    switch (id) {
    case cc::CcBuiltinAtomicCmpxchgN:
    case cc::CcBuiltinAtomicCmpxchg:
    case cc::CcBuiltinSyncBoolCas:
    case cc::CcBuiltinAtomicTestAndSet:
        *result = 1;
        break;
    case cc::CcBuiltinAtomicStoreN:
    case cc::CcBuiltinAtomicLoad:
    case cc::CcBuiltinAtomicStore:
    case cc::CcBuiltinAtomicExchange:
    case cc::CcBuiltinAtomicClear:
    case cc::CcBuiltinSyncLockRelease:
    case cc::CcBuiltinSyncSynchronize:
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

CC_PRIVATE uint32_t builtin_atomic_build(cc::Context *c, const cc::Builtin *b,
                                         uint32_t loc)
{
    cc::IdList args;

    cc::builtin_arguments_parse(c, &args);
    if (b->sig[0] == 's' && (b->id == cc::CcBuiltinAtomicFetchNand ||
                             b->id == cc::CcBuiltinAtomicNandFetch)) {
        diag::Span r = {
            .b = loc,
            .e = pp::token_end_find(c->p, loc)}; /* the builtin's name */

        cc::report_warning(
            c, "sync-fetch-and-nand-semantics-changed", true, nullptr,
            c->args_rp, &r, 1, nullptr, 0,
            "the semantics of this intrinsic changed with GCC version 4.4 - "
            "the newer semantics are provided here");
    }
    return cc::builtin_atomic_apply(c, b, &args, loc);
}

/* the call of b with the arguments parsed (or built by another front end):
   their conversions and the node */
CC_PRIVATE uint32_t builtin_atomic_apply(cc::Context *c, const cc::Builtin *b,
                                         cc::IdList *argument_list,
                                         uint32_t loc)
{
    int id = b->id, want = atomic_arguments(id);
    cc::IdList &args = *argument_list;
    cc::AstQualifiedType pt = 0, t = 0, rt = cc::type_basic(cc::AstTypeVoid),
                         tp = 0;

    for (auto &arg : args)
        arg = cc::conversion_decay(c, arg);
    if (id ==
        cc::CcBuiltinSyncSynchronize) { /* a full barrier: __atomic_thread_fence(seq_cst) */
        if (!args.empty())
            cc::builtin_arity_check(c, loc, 0, &args);
        args.clear();
        cc::id_list_append(
            &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
        return cc::builtin_node_new(c, cc::CcBuiltinAtomicThreadFence,
                                    cc::type_basic(cc::AstTypeVoid), loc,
                                    &args);
    }
    if (id == cc::CcBuiltinSyncLockRelease &&
        args.size() == 1) { /* __atomic_store_n(p, 0, release) */
        cc::id_list_append(
            &args,
            cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc));
        cc::id_list_append(
            &args,
            cc::node_integer_new(c, 3, cc::type_basic(cc::AstTypeInt), loc));
        id = cc::CcBuiltinAtomicStoreN;
    }
    if (b->sig[0] == 's' &&
        static_cast<int>(args.size()) ==
            want - 1) /* __sync_*: sequentially consistent */
        cc::id_list_append(
            &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
    if (b->sig[1] == 'c' &&
        args.size() ==
            5) { /* __c11_atomic_compare_exchange_*: weak goes before the orders */
        cc::id_list_append(&args, args[4]);
        args[4] = args[3];
        args[3] =
            cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    if (static_cast<int>(args.size()) != want) {
        cc::builtin_arity_check(c, loc, static_cast<unsigned>(want), &args);
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    pt = AST_NODE(args[0])->ty;
    if (!cc::type_is_pointer(c, pt)) {
        diag::Span r = cc::node_range(c, args[0]);

        cc::report(c, "error", loc, &r, 1, nullptr, 0,
                   "address argument to atomic builtin must be a pointer ('%s' "
                   "invalid)",
                   cc::tyname(c, pt));
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    if (b->sig[1] == 'i' ||
        b->sig[1] ==
            'u') { /* __sync_fetch_and_{,u}{max,min}: volatile int * / unsigned * */
        int selected = 0;
        if (b->sig[1] == 'i') {
            selected = cc::AstTypeInt;
        } else {
            selected = cc::AstTypeUnsignedInt;
        }
        cc::AstQualifiedType it = cc::type_basic(selected);

        args[0] = cc::conversion_apply(
            c, args[0], cc::type_pointer(c, (it | cc::AstQualifierVolatile)));
        pt = AST_NODE(args[0])->ty;
    }
    if (id == cc::CcBuiltinAtomicTestAndSet || id == cc::CcBuiltinAtomicClear) {
        /* (p, order) on the byte at p: __atomic_exchange_n(p, 1, o) != 0 / __atomic_store_n(p, 0, o) */
        cc::AstQualifiedType bt = cc::type_basic(cc::AstTypeUnsignedChar);
        uint32_t r = 0;
        cc::IdList a;

        cc::id_list_init(c, &a);
        cc::id_list_append(
            &a, cc::cast_insert(
                    c, args[0],
                    cc::type_pointer(c, (bt | (AST_QUALIFIED_TYPE_QUALIFIERS(
                                                   AST_TYPE(c, pt)->base) &
                                               cc::AstQualifierVolatile))),
                    cc::AstCastNop));
        I128 selected_2 = 0;
        if (id == cc::CcBuiltinAtomicClear) {
            selected_2 = 0;
        } else {
            selected_2 = 1;
        }
        cc::id_list_append(&a, cc::node_integer_new(c, selected_2, bt, loc));
        cc::id_list_append(&a, cc::conversion_apply(
                                   c, args[1], cc::type_basic(cc::AstTypeInt)));
        if (id == cc::CcBuiltinAtomicClear)
            return cc::builtin_node_new(c, cc::CcBuiltinAtomicStoreN,
                                        cc::type_basic(cc::AstTypeVoid), loc,
                                        &a);
        r = cc::builtin_node_new(c, cc::CcBuiltinAtomicExchangeN, bt, loc, &a);
        return cc::conversion_apply(c, r, cc::type_basic(cc::AstTypeBool));
    }
    t = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, pt)->base);
    tp = cc::type_pointer(c, t);
    if (!(AST_TYPE(c, t)->size == 1 || AST_TYPE(c, t)->size == 2 ||
          AST_TYPE(c, t)->size == 4 || AST_TYPE(c, t)->size == 8 ||
          AST_TYPE(c, t)->size == 16) &&
        !(((id >= cc::CcBuiltinAtomicLoad &&
            id <= cc::CcBuiltinAtomicCmpxchg) ||
           !strncmp(b->name, "__c11_atomic_", 13)) &&
          cc::type_size(c, t))) {
        cc::report_error(c, loc,
                         "address argument to atomic builtin must be a pointer "
                         "to 1,2,4,8 or 16 byte type ('%s' invalid)",
                         cc::tyname(c, pt));
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc);
    }
    switch (id) {
    case cc::CcBuiltinAtomicLoadN:
        rt = t;
        break;
    case cc::CcBuiltinAtomicStoreN:
        args[1] = cc::conversion_apply(c, args[1], t);
        break;
    case cc::CcBuiltinAtomicExchangeN:
        args[1] = cc::conversion_apply(c, args[1], t);
        rt = t;
        break;
    case cc::CcBuiltinAtomicCmpxchgN:
        args[1] = cc::conversion_apply(c, args[1], tp);
        args[2] = cc::conversion_apply(c, args[2], t);
        args[3] =
            cc::conversion_apply(c, args[3], cc::type_basic(cc::AstTypeBool));
        rt = cc::type_basic(cc::AstTypeBool);
        break;
    case cc::CcBuiltinAtomicLoad:
    case cc::CcBuiltinAtomicStore:
        args[1] = cc::conversion_apply(c, args[1], tp);
        break;
    case cc::CcBuiltinAtomicExchange:
        args[1] = cc::conversion_apply(c, args[1], tp);
        args[2] = cc::conversion_apply(c, args[2], tp);
        break;
    case cc::CcBuiltinAtomicCmpxchg:
        args[1] = cc::conversion_apply(c, args[1], tp);
        args[2] = cc::conversion_apply(c, args[2], tp);
        args[3] =
            cc::conversion_apply(c, args[3], cc::type_basic(cc::AstTypeBool));
        rt = cc::type_basic(cc::AstTypeBool);
        break;
    case cc::CcBuiltinSyncValCas:
    case cc::
        CcBuiltinSyncBoolCas: /* (p, old, new) -> previous *p, or whether it was old */
        if (!cc::type_is_integer(c, t) && !cc::type_is_pointer(c, t))
            cc::report_error(c, loc,
                             "address argument to atomic operation must be a "
                             "pointer to integer or pointer ('%s' invalid)",
                             cc::tyname(c, pt));
        args[1] = cc::conversion_apply(c, args[1], t);
        args[2] = cc::conversion_apply(c, args[2], t);
        if (id == cc::CcBuiltinSyncValCas) {
            rt = t;
        } else {
            rt = cc::type_basic(cc::AstTypeBool);
        }
        break;
    case cc::CcBuiltinAtomicFetchMax:
    case cc::CcBuiltinAtomicFetchMin:
    case cc::CcBuiltinAtomicMaxFetch:
    case cc::CcBuiltinAtomicMinFetch:
        if (!cc::type_is_integer(c, t) ||
            AST_TYPE_KIND(c, t) ==
                cc::AstTypeBool) /* floating max/min: not supported yet */
            cc::report_error(c, loc,
                             "address argument to atomic operation must be a "
                             "pointer to integer");
        args[1] = cc::conversion_apply(c, args[1], t);
        rt = t;
        break;
    case cc::CcBuiltinAtomicFetchNand:
    case cc::CcBuiltinAtomicNandFetch:
        if (!cc::type_is_integer(c, t))
            cc::report_error(c, loc,
                             "address argument to atomic operation must be a "
                             "pointer to integer");
        args[1] = cc::conversion_apply(c, args[1], t);
        rt = t;
        break;
    default: /* fetch_op / op_fetch */
        if (!cc::type_is_integer(c, t) && !cc::type_is_pointer(c, t))
            cc::report_error(c, loc,
                             "address argument to atomic operation must be a "
                             "pointer to integer or pointer ('%s' invalid)",
                             cc::tyname(c, pt));
        args[1] = cc::conversion_apply(
            c, args[1], cc::type_is_pointer(c, t) ? c->t_ptrdiff : t);
        if (cc::type_is_pointer(c, t) &&
            !strncmp(b->name, "__c11_atomic_", 13)) {
            /* clang: the C11 forms add a number of elements, as pointer
               arithmetic does; GNU's __atomic_* and __sync_* a number of
               bytes */
            uint64_t size = cc::type_size(c, AST_TYPE(c, t)->base);
            if (size > 1)
                args[1] = cc::node_binary_new(
                    c, lex::LexTokenStar, c->t_ptrdiff, args[1],
                    cc::node_integer_new(c, size, c->t_ptrdiff, loc), loc);
        }
        rt = t;
        break;
    }
    for (int i = want - (id == cc::CcBuiltinAtomicCmpxchgN ||
                                 id == cc::CcBuiltinAtomicCmpxchg
                             ? 2
                             : 1);
         i < want; i++)
        args[i] =
            cc::conversion_apply(c, args[i], cc::type_basic(cc::AstTypeInt));
    if (((id >= cc::CcBuiltinAtomicLoadN &&
          id <= cc::CcBuiltinAtomicMinFetch) ||
         id == cc::CcBuiltinSyncValCas || id == cc::CcBuiltinSyncBoolCas) &&
        (cc::atomic_wide_type_is_wide(c, t) ||
         /* a record's value operands and results are objects: the generic
            forms with temporaries, as for a wide type */
         (id <= cc::CcBuiltinAtomicCmpxchgN && cc::type_is_record(c, t))))
        return cc::atomic_wide_builtin_build(c, id, t, &args, loc);
    return cc::builtin_node_new(c, id, rt, loc, &args);
}

/* The always query is a constant expression; its pointer is unevaluated.
 * Only widths emitted as native atomic operations are guaranteed lock-free.
 * In particular, Linux 16-byte accesses currently use libatomic. */
CC_PRIVATE uint32_t builtin_atomic_lock_free_build(cc::Context *c,
                                                   const cc::Builtin *b,
                                                   uint32_t loc)
{
    cc::IdList args;
    cc::builtin_arguments_parse(c, &args);
    return cc::builtin_atomic_lock_free_apply(c, b, &args, loc);
}

/* the query with its arguments parsed (or built by another front end) */
CC_PRIVATE uint32_t builtin_atomic_lock_free_apply(cc::Context *c,
                                                   const cc::Builtin *b,
                                                   cc::IdList *argument_list,
                                                   uint32_t loc)
{
    cc::IdList &args = *argument_list;
    unsigned want = 2;
    if (!strcmp(b->name, "__c11_atomic_is_lock_free"))
        want = 1;
    if (args.size() != want) {
        cc::builtin_arity_check(c, loc, want, &args);
        return cc::node_error_new(c, loc);
    }
    bool always = !strcmp(b->name, "__atomic_always_lock_free");
    uint32_t size =
        cc::conversion_apply(c, cc::conversion_decay(c, args[0]), c->t_size);
    uint32_t pointer = 0;
    if (want == 2) {
        pointer = cc::conversion_decay(c, args[1]);
    } else {
        pointer = cc::node_integer_new(c, 0, c->t_size, loc);
    }
    uint64_t alignment = 0;
    if (cc::type_is_pointer(c, AST_NODE(pointer)->ty)) {
        alignment =
            cc::type_alignment(c, AST_TYPE(c, AST_NODE(pointer)->ty)->base);
    } else {
        alignment = 1;
    }
    cc::Value cv{}, pv{};
    bool constant = cc::constant_eval(c, size, &cv) &&
                    cv.kind == cc::CcValueInteger && cv.ice &&
                    !cc::builtin_has_effects(c, size, true);
    if (cc::constant_eval(c, pointer, &pv) &&
        (pv.kind == cc::CcValueInteger || pv.kind == cc::CcValueAddress)) {
        if (pv.kind == cc::CcValueInteger ||
            (!pv.sym && !pv.str && !pv.label && !pv.sublabel)) {
            alignment = pv.i ? static_cast<uint64_t>(pv.i) &
                                   (0 - static_cast<uint64_t>(pv.i))
                             : UINT64_MAX;
        } else if (pv.sym) {
            alignment = cc::type_alignment(c, c->syms[pv.sym].ty);
            alignment = std::max<uint64_t>(c->syms[pv.sym].align, alignment);
            if (pv.i) {
                uint64_t offset_align = static_cast<uint64_t>(pv.i) &
                                        (0 - static_cast<uint64_t>(pv.i));
                common::keep_min(alignment, offset_align);
            }
        }
    }
    uint32_t address = pointer;
    while (AST_NODE(address)->op == cc::AstNodeCast)
        address = AST_NODE(address)->a;
    if (AST_NODE(address)->op == cc::AstNodeAddress &&
        AST_NODE(AST_NODE(address)->a)->op == cc::AstNodeMember) {
        const cc::Node *member = AST_NODE(AST_NODE(address)->a);
        uint64_t member_align = c->types.tags[member->b].f[member->c].align;
        common::keep_min(alignment, member_align);
    }
    pointer = cc::conversion_apply(
        c, pointer,
        cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid) |
                                cc::AstQualifierConst |
                                cc::AstQualifierVolatile));
    bool native = constant &&
                  (cv.i == 1 || cv.i == 2 || cv.i == 4 || cv.i == 8) &&
                  alignment >= static_cast<uint64_t>(cv.i);
    if (always) {
        if (!constant)
            cc::report_error(
                c, loc, "argument to '%s' must be a constant integer", b->name);
        return cc::node_integer_new(c, native, cc::type_basic(cc::AstTypeBool),
                                    loc);
    }
    /* Like GCC/Clang, a query resolved from size/alignment does not
	 * evaluate the optional pointer. The runtime path evaluates it once. */
    if (native)
        return cc::node_integer_new(c, 1, cc::type_basic(cc::AstTypeBool), loc);
    args.clear();
    cc::id_list_append(&args, size);
    cc::id_list_append(&args, pointer);
    if (c->o->target == pp::PpLinuxAarch64 || c->o->target == pp::PpWinArm64 ||
        CC_X86_64(c) || pp::target_is_wasm(c->o->target))
        return cc::atomic_wide_lock_free_runtime_build(c, &args, loc);
    return cc::builtin_node_new(c, cc::CcBuiltinAtomicLockFree,
                                cc::type_basic(cc::AstTypeBool), loc, &args);
}

} // namespace cc
