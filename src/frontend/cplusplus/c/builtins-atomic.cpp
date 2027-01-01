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
static int atomic_arguments(BuiltinId id)
{
    static constexpr auto nargs = common::indexed_table<
        uint8_t, (BuiltinId::AtomicCmpxchg - BuiltinId::AtomicLoadN) + 1>(
        {{BuiltinId::AtomicLoadN - BuiltinId::AtomicLoadN, 2},
         {BuiltinId::AtomicStoreN - BuiltinId::AtomicLoadN, 3},
         {BuiltinId::AtomicExchangeN - BuiltinId::AtomicLoadN, 3},
         {BuiltinId::AtomicCmpxchgN - BuiltinId::AtomicLoadN, 6},
         {BuiltinId::AtomicLoad - BuiltinId::AtomicLoadN, 3},
         {BuiltinId::AtomicStore - BuiltinId::AtomicLoadN, 3},
         {BuiltinId::AtomicExchange - BuiltinId::AtomicLoadN, 4},
         {BuiltinId::AtomicCmpxchg - BuiltinId::AtomicLoadN, 6}});
    if (id <= BuiltinId::AtomicCmpxchg)
        return nargs[id - BuiltinId::AtomicLoadN];
    if (id == BuiltinId::SyncValCas || id == BuiltinId::SyncBoolCas)
        return 4;
    if (id == BuiltinId::SyncSynchronize)
        return 1;
    if (id == BuiltinId::AtomicTestAndSet || id == BuiltinId::AtomicClear)
        return 2;
    return 3;
}

/* whether b is one of the calls cc_builtin_atomic_build makes */
bool builtin_is_atomic(const Builtin *b)
{
    const BuiltinId id = b->id;
    return (id >= BuiltinId::AtomicLoadN && id <= BuiltinId::AtomicMinFetch) ||
           id == BuiltinId::AtomicTestAndSet || id == BuiltinId::AtomicClear ||
           id == BuiltinId::SyncValCas || id == BuiltinId::SyncBoolCas ||
           id == BuiltinId::SyncLockRelease || id == BuiltinId::SyncSynchronize;
}

/* the arguments of a call of b as written, and what it returns: 0 void, 1
   bool, 2 the type pointed to by the first argument, 3 int, 4 unsigned */
void builtin_atomic_shape(const Builtin *b, int *written, int *result)
{
    const BuiltinId id = b->id;
    *written = atomic_arguments(id);
    if (b->sig[0] == 's')
        (*written)--;
    if (b->sig[1] == 'c')
        (*written)--;
    if (id == BuiltinId::SyncLockRelease)
        *written = 1;
    switch (id) {
    case BuiltinId::AtomicCmpxchgN:
    case BuiltinId::AtomicCmpxchg:
    case BuiltinId::SyncBoolCas:
    case BuiltinId::AtomicTestAndSet:
        *result = 1;
        break;
    case BuiltinId::AtomicStoreN:
    case BuiltinId::AtomicLoad:
    case BuiltinId::AtomicStore:
    case BuiltinId::AtomicExchange:
    case BuiltinId::AtomicClear:
    case BuiltinId::SyncLockRelease:
    case BuiltinId::SyncSynchronize:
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

/* the object a call's first argument points to: clang's errors, false */
static bool atomic_object_check(Context *c, frontend::AtomicOperation operation,
                                uint32_t argument, uint32_t loc)
{
    using Family = frontend::AtomicFamily;
    const AstQualifiedType pointer = node_at(c, argument)->ty;
    const diag::Span range = node_range(c, argument);
    const diag::Spans ranges = common::vspan(&range, 1);
    const AstQualifiedType object = type_at(c, pointer)->base;
    const AstQualifiedType value =
        ast_type_unqualified(type_unatomic(c, object));
    const bool atomic = value != ast_type_unqualified(object);
    const bool is_const = (ast_type_qualifiers(object) & AstQualifierConst) &&
                          operation.orders != frontend::AtomicOrders::Load;
    const bool floating =
        type_is_float(c, value) &&
        constant_float_format(c, value) != common::FloatFormat::X87Extended;
    const bool takes =
        frontend::atomic_takes(operation, type_is_integer(c, value),
                               type_is_pointer(c, value), floating);
    const char *spelled = tyname(c, pointer);

    if (operation.family == Family::Sync) {
        if (!type_is_integer(c, value) && !type_is_pointer(c, value))
            report(c, "error", loc, ranges, {},
                   "address argument to atomic builtin must be a "
                   "pointer to integer or pointer ('%s' invalid)",
                   spelled);
        else if (is_const)
            report(c, "error", loc, ranges, {},
                   "address argument to atomic builtin cannot be "
                   "const-qualified ('%s' invalid)",
                   spelled);
        else
            return true;
        return false;
    }
    if (operation.family == Family::C11) {
        if (!atomic || is_const)
            report(c, "error", loc, ranges, {},
                   "address argument to atomic operation must be a "
                   "pointer to %s_Atomic type ('%s' invalid)",
                   atomic ? "non-const " : "", spelled);
        else if (!takes)
            report(c, "error", loc, ranges, {},
                   "address argument to atomic operation must be a "
                   "pointer to atomic %s ('%s' invalid)",
                   frontend::atomic_operand_kinds(operation), spelled);
        else
            return true;
        return false;
    }
    if (operation.operands != frontend::AtomicOperands::Byte) {
        if (type_is_bitint(c, value) ||
            (type_kind_is_integer(type_kind(c, value)) &&
             type_at(c, value)->n)) {
            report_error(c, range.b,
                         "argument to atomic builtin of type '_BitInt' is not "
                         "supported");
            return false;
        }
        if (!type_is_function(c, value) && !type_complete(c, value)) {
            report_error(c, range.b,
                         "incomplete type '%s' where a complete type is "
                         "required",
                         tyname(c, value));
            report_forward_note(c, value);
            return false;
        }
        /* (An _Atomic object is taken, which clang refuses: GCC's stdatomic.h
           is written with these.  A complex number's is moved as bytes.) */
        if (!operation.is_generic && !takes &&
            !(type_is_complex(c, value) &&
              operation.operands == frontend::AtomicOperands::Movable)) {
            report(c, "error", loc, ranges, {},
                   "address argument to atomic operation must be a "
                   "pointer to %s ('%s' invalid)",
                   frontend::atomic_operand_kinds(operation), spelled);
            return false;
        }
    }
    if (is_const)
        report(c, "error", loc, ranges, {},
               "address argument to atomic operation must be a pointer "
               "to non-const type ('%s' invalid)",
               spelled);
    return !is_const;
}

/* The arguments of a parsed call, as those of a function whose parameters
   the object's type decides, and its memory orders.  False: an error was
   reported.  (The C++ front end has rules of its own for this, and calls
   builtin_atomic_apply.) */
static bool atomic_call_check(Context *c, const Builtin *b, IdList &args,
                              uint32_t loc)
{
    const frontend::AtomicOperation operation =
        frontend::atomic_operation(b->name);
    int written = 0, result = 0;
    builtin_atomic_shape(b, &written, &result);
    if (args.empty() || static_cast<int>(args.size()) < written)
        return true; /* builtin_atomic_apply says so, or it is a fence */
    /* (__sync_*'s list of protected variables: not evaluated, as clang) */
    if (operation.family == frontend::AtomicFamily::Sync && written > 0)
        args.resize(static_cast<size_t>(written));
    if (b->sig[1] == 'i' || b->sig[1] == 'u')
        return true; /* of one type, which builtin_atomic_apply converts to */
    for (auto &arg : args)
        arg = conversion_decay(c, arg);
    const AstQualifiedType pointer = node_at(c, args[0])->ty;
    if (!type_is_pointer(c, pointer))
        return true;
    if (!atomic_object_check(c, operation, args[0], loc))
        return false;
    const AstQualifiedType value =
        ast_type_unqualified(type_unatomic(c, type_at(c, pointer)->base));
    const bool compares = operation.orders == frontend::AtomicOrders::Compare;
    const bool sync = operation.family == frontend::AtomicFamily::Sync;
    const bool counts =
        operation.operands == frontend::AtomicOperands::Addable &&
        type_is_pointer(c, value);
    const uint32_t count = args.size();
    uint32_t orders = count;
    if (!sync && strcmp(b->name, "__c11_atomic_init") != 0)
        orders -= compares ? 2 : 1;
    for (uint32_t i = 1; i < count; i++) {
        AstQualifiedType to = counts ? c->t_ptrdiff : value;
        const bool loaded_to =
            i == 1 && operation.orders == frontend::AtomicOrders::Load;
        if (i >= orders) {
            to = type_basic(AstTypeKind::Int);
        } else if (compares && i == 3) {
            to = type_basic(AstTypeKind::Bool);
        } else if (compares && i == 1) {
            to = type_pointer(c, value);
        } else if (operation.is_generic) {
            /* (only the last of an exchange's two is written) */
            const bool written_to = loaded_to || (!compares && i == 2);
            to =
                type_pointer(c, written_to ? value : value | AstQualifierConst);
        }
        args[i] = conversion_apply_as(c, args[i], to,
                                      ConversionContext::Argument, loc);
        if (node_is_error(c, args[i]))
            return false;
        Value order{};
        if (i < orders || !constant_eval(c, args[i], &order) ||
            order.kind != ValueKind::Integer)
            continue;
        if (const char *fault = frontend::atomic_order_fault(
                operation, i, count, static_cast<uint64_t>(order.i))) {
            diag::Span r = node_range(c, args[i]);
            diag::next_id = "warn_atomic_op_has_invalid_memory_order";
            report_warning(c, diag::warning_of("atomic-memory-ordering"), r.b,
                           common::vspan(&r, 1), {}, "%s", fault);
            diag::next_id = {};
        }
    }
    return true;
}

uint32_t builtin_atomic_build(Context *c, const Builtin *b, uint32_t loc)
{
    IdList args;

    builtin_arguments_parse(c, &args);
    if (b->sig[0] == 's' && (b->id == BuiltinId::AtomicFetchNand ||
                             b->id == BuiltinId::AtomicNandFetch)) {
        diag::Span r = {
            .b = loc,
            .e = pp::token_end_find(c->p, loc)}; /* the builtin's name */

        report_warning(
            c, diag::warning_of("sync-fetch-and-nand-semantics-changed"),
            c->args_rp, common::vspan(&r, 1), {},
            "the semantics of this intrinsic changed with GCC version 4.4 - "
            "the newer semantics are provided here");
    }
    if (!atomic_call_check(c, b, args, loc))
        return node_error_new(c, loc);
    return builtin_atomic_apply(c, b, &args, loc);
}

/* the call of b with the arguments parsed (or built by another front end):
   their conversions and the node */
uint32_t builtin_atomic_apply(Context *c, const Builtin *b,
                              IdList *argument_list, uint32_t loc)
{
    BuiltinId id = b->id;
    int want = atomic_arguments(id);
    IdList &args = *argument_list;
    AstQualifiedType pt = 0, t = 0, rt = type_basic(AstTypeKind::Void), tp = 0;

    for (auto &arg : args)
        arg = conversion_decay(c, arg);
    if (id ==
        BuiltinId::
            SyncSynchronize) { /* a full barrier: __atomic_thread_fence(seq_cst) */
        if (!args.empty())
            builtin_arity_check(c, loc, 0, &args);
        args.clear();
        id_list_append(
            &args, node_integer_new(c, 5, type_basic(AstTypeKind::Int), loc));
        return builtin_node_new(c, BuiltinId::AtomicThreadFence,
                                type_basic(AstTypeKind::Void), loc, &args);
    }
    if (id == BuiltinId::SyncLockRelease &&
        args.size() == 1) { /* __atomic_store_n(p, 0, release) */
        id_list_append(
            &args, node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc));
        id_list_append(
            &args, node_integer_new(c, 3, type_basic(AstTypeKind::Int), loc));
        id = BuiltinId::AtomicStoreN;
    }
    if (b->sig[0] == 's' &&
        static_cast<int>(args.size()) ==
            want - 1) /* __sync_*: sequentially consistent */
        id_list_append(
            &args, node_integer_new(c, 5, type_basic(AstTypeKind::Int), loc));
    if (b->sig[1] == 'c' &&
        args.size() ==
            5) { /* __c11_atomic_compare_exchange_*: weak goes before the orders */
        id_list_append(&args, args[4]);
        args[4] = args[3];
        args[3] = node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    if (static_cast<int>(args.size()) != want) {
        int written = 0, result = 0;
        builtin_atomic_shape(b, &written, &result);
        builtin_arity_check(c, loc, static_cast<unsigned>(written), &args,
                            b->sig[0] == 's' ? "at least " : "");
        return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    pt = node_at(c, args[0])->ty;
    if (!type_is_pointer(c, pt)) {
        diag::Span r = node_range(c, args[0]);

        report(c, "error", loc, common::vspan(&r, 1), {},
               "address argument to atomic builtin must be a pointer ('%s' "
               "invalid)",
               tyname(c, pt));
        return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    if (b->sig[1] == 'i' ||
        b->sig[1] ==
            'u') { /* __sync_fetch_and_{,u}{max,min}: volatile int * / unsigned * */
        AstQualifiedType it = type_basic(
            b->sig[1] == 'i' ? AstTypeKind::Int : AstTypeKind::UnsignedInt);

        args[0] = conversion_apply(
            c, args[0], type_pointer(c, (it | AstQualifierVolatile)));
        pt = node_at(c, args[0])->ty;
    }
    if (id == BuiltinId::AtomicTestAndSet || id == BuiltinId::AtomicClear) {
        /* (p, order) on the byte at p: __atomic_exchange_n(p, 1, o) != 0 / __atomic_store_n(p, 0, o) */
        AstQualifiedType bt = type_basic(AstTypeKind::UnsignedChar);
        IdList a;

        id_list_init(c, &a);
        id_list_append(
            &a, cast_insert(c, args[0],
                            type_pointer(c, (bt | (ast_type_qualifiers(
                                                       type_at(c, pt)->base) &
                                                   AstQualifierVolatile))),
                            AstCastKind::Nop));
        id_list_append(
            &a,
            node_integer_new(c, id == BuiltinId::AtomicClear ? 0 : 1, bt, loc));
        id_list_append(
            &a, conversion_apply(c, args[1], type_basic(AstTypeKind::Int)));
        if (id == BuiltinId::AtomicClear)
            return builtin_node_new(c, BuiltinId::AtomicStoreN,
                                    type_basic(AstTypeKind::Void), loc, &a);
        uint32_t r =
            builtin_node_new(c, BuiltinId::AtomicExchangeN, bt, loc, &a);
        return conversion_apply(c, r, type_basic(AstTypeKind::Bool));
    }
    t = ast_type_unqualified(type_at(c, pt)->base);
    tp = type_pointer(c, t);
    if (!(type_at(c, t)->size == 1 || type_at(c, t)->size == 2 ||
          type_at(c, t)->size == 4 || type_at(c, t)->size == 8 ||
          type_at(c, t)->size == 16) &&
        !(((id >= BuiltinId::AtomicLoad && id <= BuiltinId::AtomicCmpxchg) ||
           !strncmp(b->name, "__c11_atomic_", 13)) &&
          type_size(c, t))) {
        report_error(c, loc,
                     "address argument to atomic builtin must be a pointer "
                     "to 1,2,4,8 or 16 byte type ('%s' invalid)",
                     tyname(c, pt));
        return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
    }
    switch (id) {
    case BuiltinId::AtomicLoadN:
        rt = t;
        break;
    case BuiltinId::AtomicStoreN:
        args[1] = conversion_apply(c, args[1], t);
        break;
    case BuiltinId::AtomicExchangeN:
        args[1] = conversion_apply(c, args[1], t);
        rt = t;
        break;
    case BuiltinId::AtomicCmpxchgN:
        args[1] = conversion_apply(c, args[1], tp);
        args[2] = conversion_apply(c, args[2], t);
        args[3] = conversion_apply(c, args[3], type_basic(AstTypeKind::Bool));
        rt = type_basic(AstTypeKind::Bool);
        break;
    case BuiltinId::AtomicLoad:
    case BuiltinId::AtomicStore:
        args[1] = conversion_apply(c, args[1], tp);
        break;
    case BuiltinId::AtomicExchange:
        args[1] = conversion_apply(c, args[1], tp);
        args[2] = conversion_apply(c, args[2], tp);
        break;
    case BuiltinId::AtomicCmpxchg:
        args[1] = conversion_apply(c, args[1], tp);
        args[2] = conversion_apply(c, args[2], tp);
        args[3] = conversion_apply(c, args[3], type_basic(AstTypeKind::Bool));
        rt = type_basic(AstTypeKind::Bool);
        break;
    case BuiltinId::SyncValCas:
    case cc::BuiltinId::
        SyncBoolCas: /* (p, old, new) -> previous *p, or whether it was old */
        args[1] = conversion_apply(c, args[1], t);
        args[2] = conversion_apply(c, args[2], t);
        if (id == BuiltinId::SyncValCas) {
            rt = t;
        } else {
            rt = type_basic(AstTypeKind::Bool);
        }
        break;
    default: /* fetch_op / op_fetch */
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
    for (int i = want - (id == BuiltinId::AtomicCmpxchgN ||
                                 id == BuiltinId::AtomicCmpxchg
                             ? 2
                             : 1);
         i < want; i++)
        args[i] = conversion_apply(c, args[i], type_basic(AstTypeKind::Int));
    if (((id >= BuiltinId::AtomicLoadN && id <= BuiltinId::AtomicMinFetch) ||
         id == BuiltinId::SyncValCas || id == BuiltinId::SyncBoolCas) &&
        (atomic_wide_type_is_wide(c, t) ||
         (id >= BuiltinId::AtomicFetchAdd && type_is_float(c, t)) ||
         /* a record's value operands and results are objects: the generic
            forms with temporaries, as for a wide type */
         (id <= BuiltinId::AtomicCmpxchgN && type_is_record(c, t))))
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
    uint32_t pointer = want == 2 ? conversion_decay(c, args[1])
                                 : node_integer_new(c, 0, c->t_size, loc);
    uint64_t alignment =
        type_is_pointer(c, node_at(c, pointer)->ty)
            ? type_alignment(c, type_at(c, node_at(c, pointer)->ty)->base)
            : 1;
    Value cv{}, pv{};
    bool constant = constant_eval(c, size, &cv) &&
                    cv.kind == ValueKind::Integer && cv.ice &&
                    !builtin_has_effects(c, size, true);
    if (constant_eval(c, pointer, &pv) &&
        (pv.kind == ValueKind::Integer || pv.kind == ValueKind::Address)) {
        if (pv.kind == ValueKind::Integer ||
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
    while (node_at(c, address)->op == AstNodeKind::Cast)
        address = node_at(c, address)->a;
    if (node_at(c, address)->op == AstNodeKind::Address &&
        node_at(c, node_at(c, address)->a)->op == AstNodeKind::Member) {
        const Node *member = node_at(c, node_at(c, address)->a);
        uint64_t member_align = c->types.tags[member->b].f[member->c].align;
        common::keep_min(alignment, member_align);
    }
    pointer = conversion_apply(c, pointer,
                               type_pointer(c, type_basic(AstTypeKind::Void) |
                                                   AstQualifierConst |
                                                   AstQualifierVolatile));
    bool native = constant &&
                  (cv.i == 1 || cv.i == 2 || cv.i == 4 || cv.i == 8) &&
                  alignment >= static_cast<uint64_t>(cv.i);
    if (always) {
        if (!constant)
            report_error(c, loc, "argument to '%s' must be a constant integer",
                         b->name);
        return node_integer_new(c, native, type_basic(AstTypeKind::Bool), loc);
    }
    /* Like GCC/Clang, a query resolved from size/alignment does not
	 * evaluate the optional pointer. The runtime path evaluates it once. */
    if (native)
        return node_integer_new(c, 1, type_basic(AstTypeKind::Bool), loc);
    args.clear();
    id_list_append(&args, size);
    id_list_append(&args, pointer);
    if (c->o->target == pp::PpLinuxAarch64 || c->o->target == pp::PpWinArm64 ||
        target_is_x86_64(c) || pp::target_is_wasm(c->o->target))
        return atomic_wide_lock_free_runtime_build(c, &args, loc);
    return builtin_node_new(c, BuiltinId::AtomicLockFree,
                            type_basic(AstTypeKind::Bool), loc, &args);
}

} // namespace cc

} // extern "C++"
