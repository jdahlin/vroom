/* Linux libatomic fallback for objects wider than the native atomic access.
 * The runtime ABI takes a byte count and pointers, independently of the C
 * value's register/aggregate ABI. Hidden buffers include atomic tail padding. */
#include <array>
#include "cc-internal.h"

namespace cc
{

CC_PRIVATE bool atomic_wide_type_is_wide(cc::Context *c, cc::AstQualifiedType t)
{
    uint64_t n = cc::type_size(c, t);
    return (c->o->target == pp::PpLinuxAarch64 || CC_X86_64(c)) && n &&
           (n != 1 && n != 2 && n != 4 && n != 8);
}

static uint32_t atomic_wide_address_build(cc::Context *c, uint32_t n,
                                          uint32_t loc)
{
    uint32_t a = cc::node_new(c, cc::AstNodeAddress,
                              cc::type_pointer(c, AST_NODE(n)->ty), loc);
    AST_NODE(a)->a = n;
    return a;
}

static uint32_t atomic_wide_call_new(cc::Context *c, const char *name,
                                     cc::AstQualifiedType result,
                                     cc::IdList *args, uint32_t loc)
{
    std::array<cc::AstQualifiedType, 6> params;
    for (uint32_t i = 0; i < args->n; i++)
        params[i] = AST_NODE(args->v[i])->ty;
    cc::AstQualifiedType ft =
        cc::type_function(c, result, params.data(), args->n, 0);
    uint32_t s = cc::symbol_new(c, cc::AstSymbolFunction,
                                common::intern_cstr(name), ft, loc);
    c->syms[s].sc = cc::AstStorageExtern;
    c->syms[s].flags |= cc::AstSymbolFlagGlobal | cc::AstSymbolFlagUsed;
    uint32_t fn = cc::node_new(c, cc::AstNodeVariable, ft, loc),
             call = cc::node_new(c, cc::AstNodeCall, result, loc);
    AST_NODE(fn)->a = s;
    AST_NODE(call)->a = cc::conversion_decay(c, fn);
    AST_NODE(call)->b = cc::id_list_freeze(c, args);
    AST_NODE(call)->c = args->n;
    return call;
}

CC_PRIVATE uint32_t atomic_wide_lock_free_runtime_build(cc::Context *c,
                                                        cc::IdList *args,
                                                        uint32_t loc)
{
    return cc::atomic_wide_call_new(c, "__atomic_is_lock_free",
                                    cc::type_basic(cc::AstTypeBool), args, loc);
}

static void atomic_wide_statement_append(cc::Context *c, cc::IdList *body,
                                         uint32_t expr, uint32_t loc)
{
    cc::id_list_append(
        c, body, cc::statement_new(c, cc::AstNodeExpression, loc, expr, 0, 0));
}

static uint32_t atomic_wide_statement_expression_finish(cc::Context *c,
                                                        cc::IdList *body,
                                                        cc::AstQualifiedType t,
                                                        uint32_t result,
                                                        uint32_t loc)
{
    cc::atomic_wide_statement_append(c, body, result, loc);
    uint32_t block = cc::statement_new(c, cc::AstNodeBlock, loc, 0,
                                       cc::id_list_freeze(c, body), body->n);
    uint32_t n = cc::node_new(c, cc::AstNodeStatementExpression, t, loc);
    AST_NODE(n)->a = block;
    AST_NODE(n)->aux = cc::
        AstNodeAssign; /* a lowered operation, not an unused-value warning */
    return n;
}

/* Materialize an operand once, with a declaration so its lifetime spans
 * statements and retry iterations in both backend frame allocators. */
static uint32_t atomic_wide_value_save(cc::Context *c, cc::IdList *body,
                                       uint32_t n, uint32_t loc)
{
    cc::AstQualifiedType t =
        AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, AST_NODE(n)->ty));
    uint32_t s = cc::symbol_new(c, cc::AstSymbolVariable, 0, t, loc);
    c->syms[s].sc = cc::AstStorageAuto;
    uint32_t v = cc::node_new(c, cc::AstNodeVariable, t, loc);
    AST_NODE(v)->a = s;
    AST_NODE(v)->flags = cc::AstNodeFlagLvalue;
    cc::id_list_append(c, body,
                       cc::node_new_operands(c, cc::AstNodeDeclaration,
                                             cc::type_basic(cc::AstTypeVoid),
                                             loc, s, n));
    return v;
}

/* A plain-type view of aligned storage large enough for the atomic layout. */
static uint32_t atomic_wide_buffer_new(cc::Context *c, cc::IdList *body,
                                       cc::AstQualifiedType t, uint32_t loc)
{
    cc::AstQualifiedType plain =
        AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, t));
    cc::AstQualifiedType storage =
        cc::type_array(c, cc::type_basic(cc::AstTypeUint128),
                       (cc::type_size(c, t) + 15) / 16, 0);
    uint32_t s = cc::symbol_new(c, cc::AstSymbolVariable, 0, storage, loc);
    c->syms[s].sc = cc::AstStorageAuto;
    uint32_t v = cc::node_new(c, cc::AstNodeVariable, storage, loc);
    AST_NODE(v)->a = s;
    AST_NODE(v)->flags = cc::AstNodeFlagLvalue;
    cc::id_list_append(
        c, body,
        cc::node_new_operands(c, cc::AstNodeDeclaration,
                              cc::type_basic(cc::AstTypeVoid), loc, s,
                              cc::node_new(c, cc::AstNodeZero, storage, loc)));
    return cc::dereference_build(
        c,
        cc::cast_insert(c, cc::atomic_wide_address_build(c, v, loc),
                        cc::type_pointer(c, plain), cc::AstCastNop),
        loc);
}

/* Normalized pointer-based forms; use native atomics where possible. */
static uint32_t atomic_wide_memory_build(cc::Context *c, int id,
                                         cc::AstQualifiedType t,
                                         cc::IdList *args, uint32_t loc)
{
    cc::AstQualifiedType result = 0;
    if (id == cc::CcBuiltinAtomicCmpxchg) {
        result = cc::type_basic(cc::AstTypeBool);
    } else {
        result = cc::type_basic(cc::AstTypeVoid);
    }
    if (!cc::atomic_wide_type_is_wide(c, t))
        return cc::builtin_node_new(c, id, result, loc, args);
    cc::IdList call;
    cc::id_list_init(&call);
    cc::id_list_append(
        c, &call, cc::node_integer_new(c, cc::type_size(c, t), c->t_size, loc));
    for (uint32_t i = 0; i < args->n; i++) {
        if (id == cc::CcBuiltinAtomicCmpxchg && i == 3)
            continue; /* generic ABI is strong; weak has already been evaluated */
        cc::id_list_append(c, &call, args->v[i]);
    }
    const char *name = nullptr;
    if (id == cc::CcBuiltinAtomicLoad) {
        name = "__atomic_load";
    } else if (id == cc::CcBuiltinAtomicStore) {
        name = "__atomic_store";
    } else if (id == cc::CcBuiltinAtomicExchange) {
        name = "__atomic_exchange";
    } else {
        name = "__atomic_compare_exchange";
    }
    return cc::atomic_wide_call_new(c, name, result, &call, loc);
}

CC_PRIVATE uint32_t atomic_wide_load_build(cc::Context *c, uint32_t n)
{
    uint32_t loc = AST_NODE(n)->loc;
    cc::AstQualifiedType t = AST_NODE(n)->ty,
                         plain = AST_QUALIFIED_TYPE_UNQUALIFIED(
                             cc::type_unatomic(c, t));
    cc::IdList body, args;
    cc::id_list_init(&body);
    cc::id_list_init(&args);
    uint32_t ptr = cc::atomic_wide_value_save(
        c, &body, cc::atomic_wide_address_build(c, n, loc), loc);
    uint32_t tmp = cc::atomic_wide_buffer_new(c, &body, t, loc);
    cc::id_list_append(c, &args, ptr);
    cc::id_list_append(c, &args, cc::atomic_wide_address_build(c, tmp, loc));
    cc::id_list_append(
        c, &args,
        cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
    cc::atomic_wide_statement_append(
        c, &body,
        cc::atomic_wide_memory_build(c, cc::CcBuiltinAtomicLoad, t, &args, loc),
        loc);
    return cc::atomic_wide_statement_expression_finish(
        c, &body, plain, cc::node_rvalue(c, tmp), loc);
}

/* op==0: assignment; rhs==0: ++/-- (post selects the old snapshot).
 * Otherwise a compound assignment. The RHS and object address are saved
 * outside the loop, while a failed CAS refreshes the entire expected value. */
CC_PRIVATE uint32_t atomic_wide_assignment_build(cc::Context *c, uint32_t lhs,
                                                 uint32_t rhs, int op,
                                                 bool post, uint32_t loc)
{
    cc::AstQualifiedType t = AST_NODE(lhs)->ty,
                         plain = AST_QUALIFIED_TYPE_UNQUALIFIED(
                             cc::type_unatomic(c, t));
    bool incdec = !rhs;
    cc::IdList body, args;
    cc::id_list_init(&body);
    cc::id_list_init(&args);
    uint32_t ptr = cc::atomic_wide_value_save(
        c, &body, cc::atomic_wide_address_build(c, lhs, loc), loc);
    if (rhs)
        rhs =
            cc::atomic_wide_value_save(c, &body, cc::node_rvalue(c, rhs), loc);
    uint32_t desired = cc::atomic_wide_buffer_new(c, &body, t, loc);
    if (!op) {
        cc::atomic_wide_statement_append(
            c, &body, cc::assignment_build(c, 0, desired, rhs, loc), loc);
        cc::id_list_append(c, &args, ptr);
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, desired, loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
        cc::atomic_wide_statement_append(
            c, &body,
            cc::atomic_wide_memory_build(c, cc::CcBuiltinAtomicStore, t, &args,
                                         loc),
            loc);
        return cc::atomic_wide_statement_expression_finish(
            c, &body, plain, cc::node_rvalue(c, desired), loc);
    }
    uint32_t expected = cc::atomic_wide_buffer_new(c, &body, t, loc);
    cc::id_list_append(c, &args, ptr);
    cc::id_list_append(c, &args,
                       cc::atomic_wide_address_build(c, expected, loc));
    cc::id_list_append(
        c, &args,
        cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
    cc::atomic_wide_statement_append(
        c, &body,
        cc::atomic_wide_memory_build(c, cc::CcBuiltinAtomicLoad, t, &args, loc),
        loc);
    uint32_t value = 0;
    if (incdec && cc::type_is_complex(c, plain)) {
        cc::AstQualifiedType et = cc::complex_element_type(c, plain);
        uint32_t re = cc::binary_build(
            c, op, cc::node_rvalue(c, cc::complex_part(c, expected, 0)),
            cc::node_integer_new(c, 1, cc::type_basic(cc::AstTypeInt), loc),
            loc);
        value = cc::complex_node_new(
            c, plain, cc::conversion_apply(c, re, et),
            cc::node_rvalue(c, cc::complex_part(c, expected, 1)), loc);
    } else {
        value = cc::binary_build(
            c, op, cc::node_rvalue(c, expected),
            incdec ? cc::node_integer_new(c, 1, cc::type_basic(cc::AstTypeInt),
                                          loc)
                   : cc::node_rvalue(c, rhs),
            loc);
    }
    uint32_t update = cc::assignment_build(c, 0, desired, value, loc);
    args.n = 0;
    cc::id_list_append(c, &args, ptr);
    cc::id_list_append(c, &args,
                       cc::atomic_wide_address_build(c, expected, loc));
    cc::id_list_append(c, &args,
                       cc::atomic_wide_address_build(c, desired, loc));
    cc::id_list_append(
        c, &args,
        cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc));
    cc::id_list_append(
        c, &args,
        cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
    cc::id_list_append(
        c, &args,
        cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
    uint32_t cas = cc::atomic_wide_memory_build(c, cc::CcBuiltinAtomicCmpxchg,
                                                t, &args, loc);
    uint32_t retry = cc::node_binary_new(
        c, lex::LexTokenEqualEqual, cc::type_basic(cc::AstTypeInt), cas,
        cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc), loc);
    cc::id_list_append(
        c, &body,
        cc::statement_new(
            c, cc::AstNodeDo, loc, retry,
            cc::statement_new(c, cc::AstNodeExpression, loc, update, 0, 0), 0));
    uint32_t selected = 0;
    if (post) {
        selected = expected;
    } else {
        selected = desired;
    }
    return cc::atomic_wide_statement_expression_finish(
        c, &body, plain, cc::node_rvalue(c, selected), loc);
}

/* Wider generic and _n load/store/exchange/CAS builtins. */
CC_PRIVATE uint32_t atomic_wide_builtin_build(cc::Context *c, int id,
                                              cc::AstQualifiedType t,
                                              const cc::IdList *input,
                                              uint32_t loc)
{
    cc::IdList body, args;
    cc::id_list_init(&body);
    cc::id_list_init(&args);
    std::array<uint32_t, 6> a;
    for (uint32_t i = 0; i < input->n; i++)
        a[i] = cc::atomic_wide_value_save(c, &body,
                                          cc::node_rvalue(c, input->v[i]), loc);
    if (id == cc::CcBuiltinSyncValCas || id == cc::CcBuiltinSyncBoolCas) {
        uint32_t expected = cc::atomic_wide_buffer_new(c, &body, t, loc),
                 desired = cc::atomic_wide_buffer_new(c, &body, t, loc);
        cc::atomic_wide_statement_append(
            c, &body, cc::assignment_build(c, 0, expected, a[1], loc), loc);
        cc::atomic_wide_statement_append(
            c, &body, cc::assignment_build(c, 0, desired, a[2], loc), loc);
        cc::id_list_append(c, &args, a[0]);
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, expected, loc));
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, desired, loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
        uint32_t cas = cc::atomic_wide_memory_build(
            c, cc::CcBuiltinAtomicCmpxchg, t, &args, loc);
        if (id == cc::CcBuiltinSyncBoolCas)
            return cc::atomic_wide_statement_expression_finish(
                c, &body, cc::type_basic(cc::AstTypeBool), cas, loc);
        cc::atomic_wide_statement_append(c, &body, cas, loc);
        return cc::atomic_wide_statement_expression_finish(
            c, &body, AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, t)),
            cc::node_rvalue(c, expected), loc);
    }
    if (id >= cc::CcBuiltinAtomicFetchAdd &&
        id <= cc::CcBuiltinAtomicMinFetch) {
        bool post = id < cc::CcBuiltinAtomicAddFetch;
        int k = id - (post ? cc::CcBuiltinAtomicFetchAdd
                           : cc::CcBuiltinAtomicAddFetch);
        static const auto ops = std::to_array<const int>(
            {lex::LexTokenPlus, lex::LexTokenMinus, lex::LexTokenAmpersand,
             lex::LexTokenPipe, lex::LexTokenCaret, lex::LexTokenAmpersand});
        uint32_t old = cc::atomic_wide_buffer_new(c, &body, t, loc),
                 desired = cc::atomic_wide_buffer_new(c, &body, t, loc);
        cc::id_list_append(c, &args, a[0]);
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, old, loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
        cc::atomic_wide_statement_append(
            c, &body,
            cc::atomic_wide_memory_build(c, cc::CcBuiltinAtomicLoad, t, &args,
                                         loc),
            loc);
        uint32_t value = 0;
        if (k < 6) {
            value = cc::binary_build(c, ops[static_cast<size_t>(k)],
                                     cc::node_rvalue(c, old),
                                     cc::node_rvalue(c, a[1]), loc);
            if (k == 5)
                value =
                    cc::binary_build(c, lex::LexTokenCaret, value,
                                     cc::node_integer_new(c, -1, t, loc), loc);
        } else {
            uint32_t cond = cc::binary_build(
                c, k == 6 ? lex::LexTokenGreater : lex::LexTokenLess,
                cc::node_rvalue(c, old), cc::node_rvalue(c, a[1]), loc);
            value = cc::node_new(c, cc::AstNodeConditional, t, loc);
            AST_NODE(value)->a = cond;
            AST_NODE(value)->b = cc::node_rvalue(c, old);
            AST_NODE(value)->c = cc::node_rvalue(c, a[1]);
        }
        uint32_t update = cc::assignment_build(c, 0, desired, value, loc);
        args.n = 0;
        cc::id_list_append(c, &args, a[0]);
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, old, loc));
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, desired, loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AstTypeInt), loc));
        uint32_t cas = cc::atomic_wide_memory_build(
            c, cc::CcBuiltinAtomicCmpxchg, t, &args, loc);
        uint32_t retry = cc::node_binary_new(
            c, lex::LexTokenEqualEqual, cc::type_basic(cc::AstTypeInt), cas,
            cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc),
            loc);
        cc::id_list_append(
            c, &body,
            cc::statement_new(
                c, cc::AstNodeDo, loc, retry,
                cc::statement_new(c, cc::AstNodeExpression, loc, update, 0, 0),
                0));
        return cc::atomic_wide_statement_expression_finish(
            c, &body, AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, t)),
            cc::node_rvalue(c, post ? old : desired), loc);
    }
    uint32_t tmp = 0, result = 0, expected = 0, expected_lvalue = 0;
    int normalized = id;
    if (id <= cc::CcBuiltinAtomicCmpxchgN) {
        if (id == cc::CcBuiltinAtomicLoadN) {
            normalized = cc::CcBuiltinAtomicLoad;
        } else if (id == cc::CcBuiltinAtomicStoreN) {
            normalized = cc::CcBuiltinAtomicStore;
        } else if (id == cc::CcBuiltinAtomicExchangeN) {
            normalized = cc::CcBuiltinAtomicExchange;
        } else {
            normalized = cc::CcBuiltinAtomicCmpxchg;
        }
        if (id != cc::CcBuiltinAtomicLoadN) {
            tmp = cc::atomic_wide_buffer_new(c, &body, t, loc);
            int selected = 0;
            if (id == cc::CcBuiltinAtomicCmpxchgN) {
                selected = 2;
            } else {
                selected = 1;
            }
            cc::atomic_wide_statement_append(
                c, &body,
                cc::assignment_build(c, 0, tmp,
                                     a[static_cast<size_t>(selected)], loc),
                loc);
        }
        if (id == cc::CcBuiltinAtomicLoadN ||
            id == cc::CcBuiltinAtomicExchangeN)
            result = cc::atomic_wide_buffer_new(c, &body, t, loc);
    }
    cc::id_list_append(c, &args, a[0]);
    if (id == cc::CcBuiltinAtomicLoadN) {
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, result, loc));
        cc::id_list_append(c, &args, a[1]);
    } else if (id == cc::CcBuiltinAtomicStoreN ||
               id == cc::CcBuiltinAtomicExchangeN) {
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, tmp, loc));
        if (result)
            cc::id_list_append(c, &args,
                               cc::atomic_wide_address_build(c, result, loc));
        cc::id_list_append(c, &args, a[2]);
    } else if (id == cc::CcBuiltinAtomicCmpxchgN) {
        expected = cc::atomic_wide_buffer_new(c, &body, t, loc);
        expected_lvalue = cc::dereference_build(
            c,
            cc::cast_insert(c, a[1],
                            cc::type_pointer(c, AST_QUALIFIED_TYPE_UNQUALIFIED(
                                                    cc::type_unatomic(c, t))),
                            cc::AstCastNop),
            loc);
        cc::atomic_wide_statement_append(
            c, &body,
            cc::assignment_build(c, 0, expected,
                                 cc::node_rvalue(c, expected_lvalue), loc),
            loc);
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, expected, loc));
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, tmp, loc));
        for (int i = 3; i < 6; i++)
            cc::id_list_append(c, &args, a[static_cast<size_t>(i)]);
    } else {
        for (uint32_t i = 1; i < input->n; i++)
            cc::id_list_append(c, &args, a[i]);
    }
    uint32_t call = cc::atomic_wide_memory_build(c, normalized, t, &args, loc);
    if (expected) {
        uint32_t ok = cc::atomic_wide_value_save(c, &body, call, loc);
        uint32_t failed = cc::node_binary_new(
            c, lex::LexTokenEqualEqual, cc::type_basic(cc::AstTypeInt),
            cc::node_rvalue(c, ok),
            cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc),
            loc);
        uint32_t copy = cc::assignment_build(c, 0, expected_lvalue,
                                             cc::node_rvalue(c, expected), loc);
        cc::id_list_append(
            c, &body,
            cc::statement_new(
                c, cc::AstNodeIf, loc, failed,
                cc::statement_new(c, cc::AstNodeExpression, loc, copy, 0, 0),
                0));
        return cc::atomic_wide_statement_expression_finish(
            c, &body, cc::type_basic(cc::AstTypeBool), cc::node_rvalue(c, ok),
            loc);
    }
    if (!result)
        return cc::atomic_wide_statement_expression_finish(
            c, &body, AST_NODE(call)->ty, call, loc);
    cc::atomic_wide_statement_append(c, &body, call, loc);
    return cc::atomic_wide_statement_expression_finish(
        c, &body, AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, t)),
        cc::node_rvalue(c, result), loc);
}

} // namespace cc
