/* vcc front end: __atomic_*, __c11_atomic_* and __sync_* calls; see builtin-table.c for where a builtin's other facts live */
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
    static const uint8_t nargs[] = {
        [cc::CC_BUILTIN_ATOMIC_LOAD_N - cc::CC_BUILTIN_ATOMIC_LOAD_N] = 2,
        [cc::CC_BUILTIN_ATOMIC_STORE_N - cc::CC_BUILTIN_ATOMIC_LOAD_N] = 3,
        [cc::CC_BUILTIN_ATOMIC_EXCHANGE_N - cc::CC_BUILTIN_ATOMIC_LOAD_N] = 3,
        [cc::CC_BUILTIN_ATOMIC_CMPXCHG_N - cc::CC_BUILTIN_ATOMIC_LOAD_N] = 6,
        [cc::CC_BUILTIN_ATOMIC_LOAD - cc::CC_BUILTIN_ATOMIC_LOAD_N] = 3,
        [cc::CC_BUILTIN_ATOMIC_STORE - cc::CC_BUILTIN_ATOMIC_LOAD_N] = 3,
        [cc::CC_BUILTIN_ATOMIC_EXCHANGE - cc::CC_BUILTIN_ATOMIC_LOAD_N] = 4,
        [cc::CC_BUILTIN_ATOMIC_CMPXCHG - cc::CC_BUILTIN_ATOMIC_LOAD_N] = 6,
    };
    if (id <= cc::CC_BUILTIN_ATOMIC_CMPXCHG)
        return nargs[id - cc::CC_BUILTIN_ATOMIC_LOAD_N];
    if (id == cc::CC_BUILTIN_SYNC_VAL_CAS || id == cc::CC_BUILTIN_SYNC_BOOL_CAS)
        return 4;
    if (id == cc::CC_BUILTIN_SYNC_SYNCHRONIZE)
        return 1;
    if (id == cc::CC_BUILTIN_ATOMIC_TEST_AND_SET ||
        id == cc::CC_BUILTIN_ATOMIC_CLEAR)
        return 2;
    return 3;
}

/* whether b is one of the calls cc_builtin_atomic_build makes */
CC_PRIVATE bool builtin_is_atomic(const cc::Builtin *b)
{
    int id = b->id;
    return (id >= cc::CC_BUILTIN_ATOMIC_LOAD_N &&
            id <= cc::CC_BUILTIN_ATOMIC_MIN_FETCH) ||
           id == cc::CC_BUILTIN_ATOMIC_TEST_AND_SET ||
           id == cc::CC_BUILTIN_ATOMIC_CLEAR ||
           id == cc::CC_BUILTIN_SYNC_VAL_CAS ||
           id == cc::CC_BUILTIN_SYNC_BOOL_CAS ||
           id == cc::CC_BUILTIN_SYNC_LOCK_RELEASE ||
           id == cc::CC_BUILTIN_SYNC_SYNCHRONIZE;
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
    if (id == cc::CC_BUILTIN_SYNC_LOCK_RELEASE)
        *written = 1;
    switch (id) {
    case cc::CC_BUILTIN_ATOMIC_CMPXCHG_N:
    case cc::CC_BUILTIN_ATOMIC_CMPXCHG:
    case cc::CC_BUILTIN_SYNC_BOOL_CAS:
    case cc::CC_BUILTIN_ATOMIC_TEST_AND_SET:
        *result = 1;
        break;
    case cc::CC_BUILTIN_ATOMIC_STORE_N:
    case cc::CC_BUILTIN_ATOMIC_LOAD:
    case cc::CC_BUILTIN_ATOMIC_STORE:
    case cc::CC_BUILTIN_ATOMIC_EXCHANGE:
    case cc::CC_BUILTIN_ATOMIC_CLEAR:
    case cc::CC_BUILTIN_SYNC_LOCK_RELEASE:
    case cc::CC_BUILTIN_SYNC_SYNCHRONIZE:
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
    if (b->sig[0] == 's' && (b->id == cc::CC_BUILTIN_ATOMIC_FETCH_NAND ||
                             b->id == cc::CC_BUILTIN_ATOMIC_NAND_FETCH)) {
        pp::diag_span r = {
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
    cc::ast_qualified_type pt, t, rt = cc::type_basic(cc::AST_TYPE_VOID), tp;

    for (auto &arg : args)
        arg = cc::conversion_decay(c, arg);
    if (id ==
        cc::CC_BUILTIN_SYNC_SYNCHRONIZE) { /* a full barrier: __atomic_thread_fence(seq_cst) */
        if (args.n)
            cc::builtin_arity_check(c, loc, 0, &args);
        args.n = 0;
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
        return cc::builtin_node_new(c, cc::CC_BUILTIN_ATOMIC_THREAD_FENCE,
                                    cc::type_basic(cc::AST_TYPE_VOID), loc,
                                    &args);
    }
    if (id == cc::CC_BUILTIN_SYNC_LOCK_RELEASE &&
        args.n == 1) { /* __atomic_store_n(p, 0, release) */
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 3, cc::type_basic(cc::AST_TYPE_INT), loc));
        id = cc::CC_BUILTIN_ATOMIC_STORE_N;
    }
    if (b->sig[0] == 's' &&
        static_cast<int>(args.n) ==
            want - 1) /* __sync_*: sequentially consistent */
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
    if (b->sig[1] == 'c' &&
        args.n ==
            5) { /* __c11_atomic_compare_exchange_*: weak goes before the orders */
        cc::id_list_append(c, &args, args.v[4]);
        args.v[4] = args.v[3];
        args.v[3] =
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc);
    }
    if (static_cast<int>(args.n) != want) {
        cc::builtin_arity_check(c, loc, static_cast<unsigned>(want), &args);
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT),
                                    loc);
    }
    pt = AST_NODE(args.v[0])->ty;
    if (!cc::type_is_pointer(c, pt)) {
        pp::diag_span r = cc::node_range(c, args.v[0]);

        cc::report(c, "error", loc, &r, 1, nullptr, 0,
                   "address argument to atomic builtin must be a pointer ('%s' "
                   "invalid)",
                   cc::tyname(c, pt));
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT),
                                    loc);
    }
    if (b->sig[1] == 'i' ||
        b->sig[1] ==
            'u') { /* __sync_fetch_and_{,u}{max,min}: volatile int * / unsigned * */
        int selected;
        if (b->sig[1] == 'i') {
            selected = cc::AST_TYPE_INT;
        } else {
            selected = cc::AST_TYPE_UNSIGNED_INT;
        }
        cc::ast_qualified_type it = cc::type_basic(selected);

        args.v[0] = cc::conversion_apply(
            c, args.v[0],
            cc::type_pointer(c, (it | cc::AST_QUALIFIER_VOLATILE)));
        pt = AST_NODE(args.v[0])->ty;
    }
    if (id == cc::CC_BUILTIN_ATOMIC_TEST_AND_SET ||
        id == cc::CC_BUILTIN_ATOMIC_CLEAR) {
        /* (p, order) on the byte at p: __atomic_exchange_n(p, 1, o) != 0 / __atomic_store_n(p, 0, o) */
        cc::ast_qualified_type bt = cc::type_basic(cc::AST_TYPE_UNSIGNED_CHAR);
        uint32_t r;
        cc::IdList a;

        cc::id_list_init(&a);
        cc::id_list_append(
            c, &a,
            cc::cast_insert(
                c, args.v[0],
                cc::type_pointer(c, (bt | (AST_QUALIFIED_TYPE_QUALIFIERS(
                                               AST_TYPE(c, pt)->base) &
                                           cc::AST_QUALIFIER_VOLATILE))),
                cc::AST_CAST_NOP));
        i128 selected_2;
        if (id == cc::CC_BUILTIN_ATOMIC_CLEAR) {
            selected_2 = 0;
        } else {
            selected_2 = 1;
        }
        cc::id_list_append(c, &a, cc::node_integer_new(c, selected_2, bt, loc));
        cc::id_list_append(c, &a,
                           cc::conversion_apply(
                               c, args.v[1], cc::type_basic(cc::AST_TYPE_INT)));
        if (id == cc::CC_BUILTIN_ATOMIC_CLEAR)
            return cc::builtin_node_new(c, cc::CC_BUILTIN_ATOMIC_STORE_N,
                                        cc::type_basic(cc::AST_TYPE_VOID), loc,
                                        &a);
        r = cc::builtin_node_new(c, cc::CC_BUILTIN_ATOMIC_EXCHANGE_N, bt, loc,
                                 &a);
        return cc::conversion_apply(c, r, cc::type_basic(cc::AST_TYPE_BOOL));
    }
    t = AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, pt)->base);
    tp = cc::type_pointer(c, t);
    if (!(AST_TYPE(c, t)->size == 1 || AST_TYPE(c, t)->size == 2 ||
          AST_TYPE(c, t)->size == 4 || AST_TYPE(c, t)->size == 8 ||
          AST_TYPE(c, t)->size == 16) &&
        !(((id >= cc::CC_BUILTIN_ATOMIC_LOAD &&
            id <= cc::CC_BUILTIN_ATOMIC_CMPXCHG) ||
           !strncmp(b->name, "__c11_atomic_", 13)) &&
          cc::type_size(c, t))) {
        cc::report_error(c, loc,
                         "address argument to atomic builtin must be a pointer "
                         "to 1,2,4,8 or 16 byte type ('%s' invalid)",
                         cc::tyname(c, pt));
        return cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT),
                                    loc);
    }
    switch (id) {
    case cc::CC_BUILTIN_ATOMIC_LOAD_N:
        rt = t;
        break;
    case cc::CC_BUILTIN_ATOMIC_STORE_N:
        args.v[1] = cc::conversion_apply(c, args.v[1], t);
        break;
    case cc::CC_BUILTIN_ATOMIC_EXCHANGE_N:
        args.v[1] = cc::conversion_apply(c, args.v[1], t);
        rt = t;
        break;
    case cc::CC_BUILTIN_ATOMIC_CMPXCHG_N:
        args.v[1] = cc::conversion_apply(c, args.v[1], tp);
        args.v[2] = cc::conversion_apply(c, args.v[2], t);
        args.v[3] = cc::conversion_apply(c, args.v[3],
                                         cc::type_basic(cc::AST_TYPE_BOOL));
        rt = cc::type_basic(cc::AST_TYPE_BOOL);
        break;
    case cc::CC_BUILTIN_ATOMIC_LOAD:
    case cc::CC_BUILTIN_ATOMIC_STORE:
        args.v[1] = cc::conversion_apply(c, args.v[1], tp);
        break;
    case cc::CC_BUILTIN_ATOMIC_EXCHANGE:
        args.v[1] = cc::conversion_apply(c, args.v[1], tp);
        args.v[2] = cc::conversion_apply(c, args.v[2], tp);
        break;
    case cc::CC_BUILTIN_ATOMIC_CMPXCHG:
        args.v[1] = cc::conversion_apply(c, args.v[1], tp);
        args.v[2] = cc::conversion_apply(c, args.v[2], tp);
        args.v[3] = cc::conversion_apply(c, args.v[3],
                                         cc::type_basic(cc::AST_TYPE_BOOL));
        rt = cc::type_basic(cc::AST_TYPE_BOOL);
        break;
    case cc::CC_BUILTIN_SYNC_VAL_CAS:
    case cc::
        CC_BUILTIN_SYNC_BOOL_CAS: /* (p, old, new) -> previous *p, or whether it was old */
        if (!cc::type_is_integer(c, t) && !cc::type_is_pointer(c, t))
            cc::report_error(c, loc,
                             "address argument to atomic operation must be a "
                             "pointer to integer or pointer ('%s' invalid)",
                             cc::tyname(c, pt));
        args.v[1] = cc::conversion_apply(c, args.v[1], t);
        args.v[2] = cc::conversion_apply(c, args.v[2], t);
        if (id == cc::CC_BUILTIN_SYNC_VAL_CAS) {
            rt = t;
        } else {
            rt = cc::type_basic(cc::AST_TYPE_BOOL);
        }
        break;
    case cc::CC_BUILTIN_ATOMIC_FETCH_MAX:
    case cc::CC_BUILTIN_ATOMIC_FETCH_MIN:
    case cc::CC_BUILTIN_ATOMIC_MAX_FETCH:
    case cc::CC_BUILTIN_ATOMIC_MIN_FETCH:
        if (!cc::type_is_integer(c, t) ||
            AST_TYPE_KIND(c, t) ==
                cc::AST_TYPE_BOOL) /* floating max/min: not supported yet */
            cc::report_error(c, loc,
                             "address argument to atomic operation must be a "
                             "pointer to integer");
        args.v[1] = cc::conversion_apply(c, args.v[1], t);
        rt = t;
        break;
    case cc::CC_BUILTIN_ATOMIC_FETCH_NAND:
    case cc::CC_BUILTIN_ATOMIC_NAND_FETCH:
        if (!cc::type_is_integer(c, t))
            cc::report_error(c, loc,
                             "address argument to atomic operation must be a "
                             "pointer to integer");
        args.v[1] = cc::conversion_apply(c, args.v[1], t);
        rt = t;
        break;
    default: /* fetch_op / op_fetch */
        if (!cc::type_is_integer(c, t) && !cc::type_is_pointer(c, t))
            cc::report_error(c, loc,
                             "address argument to atomic operation must be a "
                             "pointer to integer or pointer ('%s' invalid)",
                             cc::tyname(c, pt));
        args.v[1] = cc::conversion_apply(
            c, args.v[1], cc::type_is_pointer(c, t) ? c->t_ptrdiff : t);
        if (cc::type_is_pointer(c, t) &&
            !strncmp(b->name, "__c11_atomic_", 13)) {
            /* clang: the C11 forms add a number of elements, as pointer
               arithmetic does; GNU's __atomic_* and __sync_* a number of
               bytes */
            uint64_t size = cc::type_size(c, AST_TYPE(c, t)->base);
            if (size > 1)
                args.v[1] = cc::node_binary_new(
                    c, lex::LEX_TOKEN_STAR, c->t_ptrdiff, args.v[1],
                    cc::node_integer_new(c, size, c->t_ptrdiff, loc), loc);
        }
        rt = t;
        break;
    }
    for (int i = want - (id == cc::CC_BUILTIN_ATOMIC_CMPXCHG_N ||
                                 id == cc::CC_BUILTIN_ATOMIC_CMPXCHG
                             ? 2
                             : 1);
         i < want; i++)
        args.v[i] = cc::conversion_apply(c, args.v[i],
                                         cc::type_basic(cc::AST_TYPE_INT));
    if (((id >= cc::CC_BUILTIN_ATOMIC_LOAD_N &&
          id <= cc::CC_BUILTIN_ATOMIC_MIN_FETCH) ||
         id == cc::CC_BUILTIN_SYNC_VAL_CAS ||
         id == cc::CC_BUILTIN_SYNC_BOOL_CAS) &&
        (cc::atomic_wide_type_is_wide(c, t) ||
         /* a record's value operands and results are objects: the generic
            forms with temporaries, as for a wide type */
         (id <= cc::CC_BUILTIN_ATOMIC_CMPXCHG_N && cc::type_is_record(c, t))))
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
    if (args.n != want) {
        cc::builtin_arity_check(c, loc, want, &args);
        return cc::node_error_new(c, loc);
    }
    bool always = !strcmp(b->name, "__atomic_always_lock_free");
    uint32_t size =
        cc::conversion_apply(c, cc::conversion_decay(c, args.v[0]), c->t_size);
    uint32_t pointer;
    if (want == 2) {
        pointer = cc::conversion_decay(c, args.v[1]);
    } else {
        pointer = cc::node_integer_new(c, 0, c->t_size, loc);
    }
    uint64_t alignment;
    if (cc::type_is_pointer(c, AST_NODE(pointer)->ty)) {
        alignment =
            cc::type_alignment(c, AST_TYPE(c, AST_NODE(pointer)->ty)->base);
    } else {
        alignment = 1;
    }
    cc::Value cv, pv;
    bool constant = cc::constant_eval(c, size, &cv) &&
                    cv.kind == cc::CC_VALUE_INTEGER && cv.ice &&
                    !cc::builtin_has_effects(c, size, true);
    if (cc::constant_eval(c, pointer, &pv) &&
        (pv.kind == cc::CC_VALUE_INTEGER || pv.kind == cc::CC_VALUE_ADDRESS)) {
        if (pv.kind == cc::CC_VALUE_INTEGER ||
            (!pv.sym && !pv.str && !pv.label && !pv.sublabel)) {
            alignment = pv.i ? static_cast<uint64_t>(pv.i) &
                                   (0 - static_cast<uint64_t>(pv.i))
                             : UINT64_MAX;
        } else if (pv.sym) {
            alignment = cc::type_alignment(c, c->syms[pv.sym].ty);
            if (c->syms[pv.sym].align > alignment)
                alignment = c->syms[pv.sym].align;
            if (pv.i) {
                uint64_t offset_align = static_cast<uint64_t>(pv.i) &
                                        (0 - static_cast<uint64_t>(pv.i));
                if (offset_align < alignment)
                    alignment = offset_align;
            }
        }
    }
    uint32_t address = pointer;
    while (AST_NODE(address)->op == cc::AST_NODE_CAST)
        address = AST_NODE(address)->a;
    if (AST_NODE(address)->op == cc::AST_NODE_ADDRESS &&
        AST_NODE(AST_NODE(address)->a)->op == cc::AST_NODE_MEMBER) {
        const cc::node *member = AST_NODE(AST_NODE(address)->a);
        uint64_t member_align = c->tags[member->b].f[member->c].align;
        if (member_align < alignment)
            alignment = member_align;
    }
    pointer = cc::conversion_apply(
        c, pointer,
        cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID) |
                                cc::AST_QUALIFIER_CONST |
                                cc::AST_QUALIFIER_VOLATILE));
    bool native = constant &&
                  (cv.i == 1 || cv.i == 2 || cv.i == 4 || cv.i == 8) &&
                  alignment >= static_cast<uint64_t>(cv.i);
    if (always) {
        if (!constant)
            cc::report_error(
                c, loc, "argument to '%s' must be a constant integer", b->name);
        return cc::node_integer_new(c, native,
                                    cc::type_basic(cc::AST_TYPE_BOOL), loc);
    }
    /* Like GCC/Clang, a query resolved from size/alignment does not
	 * evaluate the optional pointer. The runtime path evaluates it once. */
    if (native)
        return cc::node_integer_new(c, 1, cc::type_basic(cc::AST_TYPE_BOOL),
                                    loc);
    args.n = 0;
    cc::id_list_append(c, &args, size);
    cc::id_list_append(c, &args, pointer);
    if (c->o->target == pp::PP_LINUX_AARCH64 || CC_X86_64(c))
        return cc::atomic_wide_lock_free_runtime_build(c, &args, loc);
    return cc::builtin_node_new(c, cc::CC_BUILTIN_ATOMIC_LOCK_FREE,
                                cc::type_basic(cc::AST_TYPE_BOOL), loc, &args);
}

} // namespace cc
