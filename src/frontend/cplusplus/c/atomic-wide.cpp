/* Linux libatomic fallback for objects wider than the native atomic access.
 * The runtime ABI takes a byte count and pointers, independently of the C
 * value's register/aggregate ABI. Hidden buffers include atomic tail padding. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

bool atomic_wide_type_is_wide(Context *c, AstQualifiedType t)
{
    uint64_t n = type_size(c, t);
    return (c->o->target == pp::PpLinuxAarch64 ||
            c->o->target == pp::PpWinArm64 || target_is_x86_64(c) ||
            pp::target_is_wasm(c->o->target)) &&
           n && (n != 1 && n != 2 && n != 4 && n != 8);
}

static uint32_t atomic_wide_address_build(Context *c, uint32_t n, uint32_t loc)
{
    uint32_t a =
        node_new(c, AstNodeAddress, type_pointer(c, node_at(c, n)->ty), loc);
    node_at(c, a)->a = n;
    return a;
}

static uint32_t atomic_wide_call_new(Context *c, const char *name,
                                     AstQualifiedType result, IdList *args,
                                     uint32_t loc)
{
    std::array<AstQualifiedType, 6> params;
    for (uint32_t i = 0; i < args->size(); i++)
        params[i] = node_at(c, (*args)[i])->ty;
    AstQualifiedType ft =
        type_function(c, result, params.data(), args->size(), 0);
    uint32_t s =
        symbol_new(c, AstSymbolFunction, port::intern_cstr(name), ft, loc);
    c->syms[s].sc = AstStorageExtern;
    c->syms[s].flags |= AstSymbolFlagGlobal | AstSymbolFlagUsed;
    uint32_t fn = node_new(c, AstNodeVariable, ft, loc),
             call = node_new(c, AstNodeCall, result, loc);
    node_at(c, fn)->a = s;
    node_at(c, call)->a = conversion_decay(c, fn);
    node_at(c, call)->b = id_list_freeze(c, args);
    node_at(c, call)->c = args->size();
    return call;
}

uint32_t atomic_wide_lock_free_runtime_build(Context *c, IdList *args,
                                             uint32_t loc)
{
    return atomic_wide_call_new(c, "__atomic_is_lock_free",
                                type_basic(AstTypeBool), args, loc);
}

static void atomic_wide_statement_append(Context *c, IdList *body,
                                         uint32_t expr, uint32_t loc)
{
    id_list_append(body, statement_new(c, AstNodeExpression, loc, expr, 0, 0));
}

static uint32_t atomic_wide_statement_expression_finish(
    Context *c, IdList *body, AstQualifiedType t, uint32_t result, uint32_t loc)
{
    atomic_wide_statement_append(c, body, result, loc);
    uint32_t block = statement_new(c, AstNodeBlock, loc, 0,
                                   id_list_freeze(c, body), body->size());
    uint32_t n = node_new(c, AstNodeStatementExpression, t, loc);
    node_at(c, n)->a = block;
    node_at(c, n)->aux = cc::
        AstNodeAssign; /* a lowered operation, not an unused-value warning */
    return n;
}

/* Materialize an operand once, with a declaration so its lifetime spans
 * statements and retry iterations in both backend frame allocators. */
static uint32_t atomic_wide_value_save(Context *c, IdList *body, uint32_t n,
                                       uint32_t loc)
{
    AstQualifiedType t =
        ast_type_unqualified(type_unatomic(c, node_at(c, n)->ty));
    uint32_t s = symbol_new(c, AstSymbolVariable, 0, t, loc);
    c->syms[s].sc = AstStorageAuto;
    uint32_t v = node_new(c, AstNodeVariable, t, loc);
    node_at(c, v)->a = s;
    node_at(c, v)->flags = AstNodeFlagLvalue;
    id_list_append(body, node_new_operands(c, AstNodeDeclaration,
                                           type_basic(AstTypeVoid), loc, s, n));
    return v;
}

/* A plain-type view of aligned storage large enough for the atomic layout. */
static uint32_t atomic_wide_buffer_new(Context *c, IdList *body,
                                       AstQualifiedType t, uint32_t loc)
{
    AstQualifiedType plain = ast_type_unqualified(type_unatomic(c, t));
    AstQualifiedType storage = type_array(c, type_basic(AstTypeUint128),
                                          (type_size(c, t) + 15) / 16, 0);
    uint32_t s = symbol_new(c, AstSymbolVariable, 0, storage, loc);
    c->syms[s].sc = AstStorageAuto;
    uint32_t v = node_new(c, AstNodeVariable, storage, loc);
    node_at(c, v)->a = s;
    node_at(c, v)->flags = AstNodeFlagLvalue;
    id_list_append(body, node_new_operands(
                             c, AstNodeDeclaration, type_basic(AstTypeVoid),
                             loc, s, node_new(c, AstNodeZero, storage, loc)));
    return dereference_build(c,
                             cast_insert(c,
                                         atomic_wide_address_build(c, v, loc),
                                         type_pointer(c, plain), AstCastNop),
                             loc);
}

/* Normalized pointer-based forms; use native atomics where possible. */
static uint32_t atomic_wide_memory_build(Context *c, int id, AstQualifiedType t,
                                         IdList *args, uint32_t loc)
{
    AstQualifiedType result = 0;
    if (id == CcBuiltinAtomicCmpxchg) {
        result = type_basic(AstTypeBool);
    } else {
        result = type_basic(AstTypeVoid);
    }
    if (!atomic_wide_type_is_wide(c, t))
        return builtin_node_new(c, id, result, loc, args);
    IdList call;
    id_list_init(c, &call);
    id_list_append(&call, node_integer_new(c, type_size(c, t), c->t_size, loc));
    for (uint32_t i = 0; i < args->size(); i++) {
        if (id == CcBuiltinAtomicCmpxchg && i == 3)
            continue; /* generic ABI is strong; weak has already been evaluated */
        id_list_append(&call, (*args)[i]);
    }
    const char *name = nullptr;
    if (id == CcBuiltinAtomicLoad) {
        name = "__atomic_load";
    } else if (id == CcBuiltinAtomicStore) {
        name = "__atomic_store";
    } else if (id == CcBuiltinAtomicExchange) {
        name = "__atomic_exchange";
    } else {
        name = "__atomic_compare_exchange";
    }
    return atomic_wide_call_new(c, name, result, &call, loc);
}

uint32_t atomic_wide_load_build(Context *c, uint32_t n)
{
    uint32_t loc = node_at(c, n)->loc;
    AstQualifiedType t = node_at(c, n)->ty,
                     plain = ast_type_unqualified(type_unatomic(c, t));
    IdList body, args;
    id_list_init(c, &body);
    id_list_init(c, &args);
    uint32_t ptr = atomic_wide_value_save(
        c, &body, atomic_wide_address_build(c, n, loc), loc);
    uint32_t tmp = atomic_wide_buffer_new(c, &body, t, loc);
    id_list_append(&args, ptr);
    id_list_append(&args, atomic_wide_address_build(c, tmp, loc));
    id_list_append(&args, node_integer_new(c, 5, type_basic(AstTypeInt), loc));
    atomic_wide_statement_append(
        c, &body,
        atomic_wide_memory_build(c, CcBuiltinAtomicLoad, t, &args, loc), loc);
    return atomic_wide_statement_expression_finish(c, &body, plain,
                                                   node_rvalue(c, tmp), loc);
}

/* op==0: assignment; rhs==0: ++/-- (post selects the old snapshot).
 * Otherwise a compound assignment. The RHS and object address are saved
 * outside the loop, while a failed CAS refreshes the entire expected value. */
uint32_t atomic_wide_assignment_build(Context *c, uint32_t lhs, uint32_t rhs,
                                      int op, bool post, uint32_t loc)
{
    AstQualifiedType t = node_at(c, lhs)->ty,
                     plain = ast_type_unqualified(type_unatomic(c, t));
    bool incdec = !rhs;
    IdList body, args;
    id_list_init(c, &body);
    id_list_init(c, &args);
    uint32_t ptr = atomic_wide_value_save(
        c, &body, atomic_wide_address_build(c, lhs, loc), loc);
    if (rhs)
        rhs = atomic_wide_value_save(c, &body, node_rvalue(c, rhs), loc);
    uint32_t desired = atomic_wide_buffer_new(c, &body, t, loc);
    if (!op) {
        atomic_wide_statement_append(
            c, &body, assignment_build(c, 0, desired, rhs, loc), loc);
        id_list_append(&args, ptr);
        id_list_append(&args, atomic_wide_address_build(c, desired, loc));
        id_list_append(&args,
                       node_integer_new(c, 5, type_basic(AstTypeInt), loc));
        atomic_wide_statement_append(
            c, &body,
            atomic_wide_memory_build(c, CcBuiltinAtomicStore, t, &args, loc),
            loc);
        return atomic_wide_statement_expression_finish(
            c, &body, plain, node_rvalue(c, desired), loc);
    }
    uint32_t expected = atomic_wide_buffer_new(c, &body, t, loc);
    id_list_append(&args, ptr);
    id_list_append(&args, atomic_wide_address_build(c, expected, loc));
    id_list_append(&args, node_integer_new(c, 5, type_basic(AstTypeInt), loc));
    atomic_wide_statement_append(
        c, &body,
        atomic_wide_memory_build(c, CcBuiltinAtomicLoad, t, &args, loc), loc);
    uint32_t value = 0;
    if (incdec && type_is_complex(c, plain)) {
        AstQualifiedType et = complex_element_type(c, plain);
        uint32_t re = binary_build(
            c, op, node_rvalue(c, complex_part(c, expected, 0)),
            node_integer_new(c, 1, type_basic(AstTypeInt), loc), loc);
        value =
            complex_node_new(c, plain, conversion_apply(c, re, et),
                             node_rvalue(c, complex_part(c, expected, 1)), loc);
    } else {
        value = binary_build(
            c, op, node_rvalue(c, expected),
            incdec ? node_integer_new(c, 1, type_basic(AstTypeInt), loc)
                   : node_rvalue(c, rhs),
            loc);
    }
    uint32_t update = assignment_build(c, 0, desired, value, loc);
    args.clear();
    id_list_append(&args, ptr);
    id_list_append(&args, atomic_wide_address_build(c, expected, loc));
    id_list_append(&args, atomic_wide_address_build(c, desired, loc));
    id_list_append(&args, node_integer_new(c, 0, type_basic(AstTypeInt), loc));
    id_list_append(&args, node_integer_new(c, 5, type_basic(AstTypeInt), loc));
    id_list_append(&args, node_integer_new(c, 5, type_basic(AstTypeInt), loc));
    uint32_t cas =
        atomic_wide_memory_build(c, CcBuiltinAtomicCmpxchg, t, &args, loc);
    uint32_t retry = node_binary_new(
        c, lex::LexTokenEqualEqual, type_basic(AstTypeInt), cas,
        node_integer_new(c, 0, type_basic(AstTypeInt), loc), loc);
    id_list_append(&body, statement_new(c, AstNodeDo, loc, retry,
                                        statement_new(c, AstNodeExpression, loc,
                                                      update, 0, 0),
                                        0));
    uint32_t selected = 0;
    if (post) {
        selected = expected;
    } else {
        selected = desired;
    }
    return atomic_wide_statement_expression_finish(
        c, &body, plain, node_rvalue(c, selected), loc);
}

/* Wider generic and _n load/store/exchange/CAS builtins. */
uint32_t atomic_wide_builtin_build(Context *c, int id, AstQualifiedType t,
                                   const IdList *input, uint32_t loc)
{
    IdList body, args;
    id_list_init(c, &body);
    id_list_init(c, &args);
    std::array<uint32_t, 6> a;
    for (uint32_t i = 0; i < input->size(); i++)
        a[i] =
            atomic_wide_value_save(c, &body, node_rvalue(c, (*input)[i]), loc);
    if (id == CcBuiltinSyncValCas || id == CcBuiltinSyncBoolCas) {
        uint32_t expected = atomic_wide_buffer_new(c, &body, t, loc),
                 desired = atomic_wide_buffer_new(c, &body, t, loc);
        atomic_wide_statement_append(
            c, &body, assignment_build(c, 0, expected, a[1], loc), loc);
        atomic_wide_statement_append(
            c, &body, assignment_build(c, 0, desired, a[2], loc), loc);
        id_list_append(&args, a[0]);
        id_list_append(&args, atomic_wide_address_build(c, expected, loc));
        id_list_append(&args, atomic_wide_address_build(c, desired, loc));
        id_list_append(&args,
                       node_integer_new(c, 0, type_basic(AstTypeInt), loc));
        id_list_append(&args,
                       node_integer_new(c, 5, type_basic(AstTypeInt), loc));
        id_list_append(&args,
                       node_integer_new(c, 5, type_basic(AstTypeInt), loc));
        uint32_t cas =
            atomic_wide_memory_build(c, CcBuiltinAtomicCmpxchg, t, &args, loc);
        if (id == CcBuiltinSyncBoolCas)
            return atomic_wide_statement_expression_finish(
                c, &body, type_basic(AstTypeBool), cas, loc);
        atomic_wide_statement_append(c, &body, cas, loc);
        return atomic_wide_statement_expression_finish(
            c, &body, ast_type_unqualified(type_unatomic(c, t)),
            node_rvalue(c, expected), loc);
    }
    if (id >= CcBuiltinAtomicFetchAdd && id <= CcBuiltinAtomicMinFetch) {
        bool post = id < CcBuiltinAtomicAddFetch;
        int k = id - (post ? CcBuiltinAtomicFetchAdd : CcBuiltinAtomicAddFetch);
        static const auto ops = std::to_array<const int>(
            {lex::LexTokenPlus, lex::LexTokenMinus, lex::LexTokenAmpersand,
             lex::LexTokenPipe, lex::LexTokenCaret, lex::LexTokenAmpersand});
        uint32_t old = atomic_wide_buffer_new(c, &body, t, loc),
                 desired = atomic_wide_buffer_new(c, &body, t, loc);
        id_list_append(&args, a[0]);
        id_list_append(&args, atomic_wide_address_build(c, old, loc));
        id_list_append(&args,
                       node_integer_new(c, 5, type_basic(AstTypeInt), loc));
        atomic_wide_statement_append(
            c, &body,
            atomic_wide_memory_build(c, CcBuiltinAtomicLoad, t, &args, loc),
            loc);
        uint32_t value = 0;
        if (k < 6) {
            value =
                binary_build(c, ops[static_cast<size_t>(k)],
                             node_rvalue(c, old), node_rvalue(c, a[1]), loc);
            if (k == 5)
                value = binary_build(c, lex::LexTokenCaret, value,
                                     node_integer_new(c, -1, t, loc), loc);
        } else {
            uint32_t cond = binary_build(
                c, k == 6 ? lex::LexTokenGreater : lex::LexTokenLess,
                node_rvalue(c, old), node_rvalue(c, a[1]), loc);
            value = node_new(c, AstNodeConditional, t, loc);
            node_at(c, value)->a = cond;
            node_at(c, value)->b = node_rvalue(c, old);
            node_at(c, value)->c = node_rvalue(c, a[1]);
        }
        uint32_t update = assignment_build(c, 0, desired, value, loc);
        args.clear();
        id_list_append(&args, a[0]);
        id_list_append(&args, atomic_wide_address_build(c, old, loc));
        id_list_append(&args, atomic_wide_address_build(c, desired, loc));
        id_list_append(&args,
                       node_integer_new(c, 0, type_basic(AstTypeInt), loc));
        id_list_append(&args,
                       node_integer_new(c, 5, type_basic(AstTypeInt), loc));
        id_list_append(&args,
                       node_integer_new(c, 5, type_basic(AstTypeInt), loc));
        uint32_t cas =
            atomic_wide_memory_build(c, CcBuiltinAtomicCmpxchg, t, &args, loc);
        uint32_t retry = node_binary_new(
            c, lex::LexTokenEqualEqual, type_basic(AstTypeInt), cas,
            node_integer_new(c, 0, type_basic(AstTypeInt), loc), loc);
        id_list_append(&body, statement_new(c, AstNodeDo, loc, retry,
                                            statement_new(c, AstNodeExpression,
                                                          loc, update, 0, 0),
                                            0));
        return atomic_wide_statement_expression_finish(
            c, &body, ast_type_unqualified(type_unatomic(c, t)),
            node_rvalue(c, post ? old : desired), loc);
    }
    uint32_t tmp = 0, result = 0, expected = 0, expected_lvalue = 0;
    int normalized = id;
    if (id <= CcBuiltinAtomicCmpxchgN) {
        if (id == CcBuiltinAtomicLoadN) {
            normalized = CcBuiltinAtomicLoad;
        } else if (id == CcBuiltinAtomicStoreN) {
            normalized = CcBuiltinAtomicStore;
        } else if (id == CcBuiltinAtomicExchangeN) {
            normalized = CcBuiltinAtomicExchange;
        } else {
            normalized = CcBuiltinAtomicCmpxchg;
        }
        if (id != CcBuiltinAtomicLoadN) {
            tmp = atomic_wide_buffer_new(c, &body, t, loc);
            int selected = 0;
            if (id == CcBuiltinAtomicCmpxchgN) {
                selected = 2;
            } else {
                selected = 1;
            }
            atomic_wide_statement_append(
                c, &body,
                assignment_build(c, 0, tmp, a[static_cast<size_t>(selected)],
                                 loc),
                loc);
        }
        if (id == CcBuiltinAtomicLoadN || id == CcBuiltinAtomicExchangeN)
            result = atomic_wide_buffer_new(c, &body, t, loc);
    }
    id_list_append(&args, a[0]);
    if (id == CcBuiltinAtomicLoadN) {
        id_list_append(&args, atomic_wide_address_build(c, result, loc));
        id_list_append(&args, a[1]);
    } else if (id == CcBuiltinAtomicStoreN || id == CcBuiltinAtomicExchangeN) {
        id_list_append(&args, atomic_wide_address_build(c, tmp, loc));
        if (result)
            id_list_append(&args, atomic_wide_address_build(c, result, loc));
        id_list_append(&args, a[2]);
    } else if (id == CcBuiltinAtomicCmpxchgN) {
        expected = atomic_wide_buffer_new(c, &body, t, loc);
        expected_lvalue = dereference_build(
            c,
            cast_insert(
                c, a[1],
                type_pointer(c, ast_type_unqualified(type_unatomic(c, t))),
                AstCastNop),
            loc);
        atomic_wide_statement_append(
            c, &body,
            assignment_build(c, 0, expected, node_rvalue(c, expected_lvalue),
                             loc),
            loc);
        id_list_append(&args, atomic_wide_address_build(c, expected, loc));
        id_list_append(&args, atomic_wide_address_build(c, tmp, loc));
        for (int i = 3; i < 6; i++)
            id_list_append(&args, a[static_cast<size_t>(i)]);
    } else {
        for (uint32_t i = 1; i < input->size(); i++)
            id_list_append(&args, a[i]);
    }
    uint32_t call = atomic_wide_memory_build(c, normalized, t, &args, loc);
    if (expected) {
        uint32_t ok = atomic_wide_value_save(c, &body, call, loc);
        uint32_t failed = node_binary_new(
            c, lex::LexTokenEqualEqual, type_basic(AstTypeInt),
            node_rvalue(c, ok),
            node_integer_new(c, 0, type_basic(AstTypeInt), loc), loc);
        uint32_t copy = assignment_build(c, 0, expected_lvalue,
                                         node_rvalue(c, expected), loc);
        id_list_append(&body, statement_new(c, AstNodeIf, loc, failed,
                                            statement_new(c, AstNodeExpression,
                                                          loc, copy, 0, 0),
                                            0));
        return atomic_wide_statement_expression_finish(
            c, &body, type_basic(AstTypeBool), node_rvalue(c, ok), loc);
    }
    if (!result)
        return atomic_wide_statement_expression_finish(
            c, &body, node_at(c, call)->ty, call, loc);
    atomic_wide_statement_append(c, &body, call, loc);
    return atomic_wide_statement_expression_finish(
        c, &body, ast_type_unqualified(type_unatomic(c, t)),
        node_rvalue(c, result), loc);
}

} // namespace cc

} // extern "C++"
