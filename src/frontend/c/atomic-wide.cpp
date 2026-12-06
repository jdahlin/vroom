/* Linux libatomic fallback for objects wider than the native atomic access.
 * The runtime ABI takes a byte count and pointers, independently of the C
 * value's register/aggregate ABI. Hidden buffers include atomic tail padding. */
#include <array>
#include "cc-internal.h"

namespace cc
{

CC_PRIVATE bool atomic_wide_type_is_wide(cc::Context *c,
                                         cc::ast_qualified_type t)
{
    uint64_t n = cc::type_size(c, t);
    return (c->o->target == pp::PP_LINUX_AARCH64 || CC_X86_64(c)) && n &&
           (n != 1 && n != 2 && n != 4 && n != 8);
}

static uint32_t atomic_wide_address_build(cc::Context *c, uint32_t n,
                                          uint32_t loc)
{
    uint32_t a = cc::node_new(c, cc::AST_NODE_ADDRESS,
                              cc::type_pointer(c, AST_NODE(n)->ty), loc);
    AST_NODE(a)->a = n;
    return a;
}

static uint32_t atomic_wide_call_new(cc::Context *c, const char *name,
                                     cc::ast_qualified_type result,
                                     cc::IdList *args, uint32_t loc)
{
    std::array<cc::ast_qualified_type, 6> params;
    for (uint32_t i = 0; i < args->n; i++)
        params[i] = AST_NODE(args->v[i])->ty;
    cc::ast_qualified_type ft =
        cc::type_function(c, result, params.data(), args->n, 0);
    uint32_t s = cc::symbol_new(c, cc::AST_SYMBOL_FUNCTION,
                                common::intern_cstr(name), ft, loc);
    c->syms[s].sc = cc::AST_STORAGE_EXTERN;
    c->syms[s].flags |= cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_USED;
    uint32_t fn = cc::node_new(c, cc::AST_NODE_VARIABLE, ft, loc),
             call = cc::node_new(c, cc::AST_NODE_CALL, result, loc);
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
                                    cc::type_basic(cc::AST_TYPE_BOOL), args,
                                    loc);
}

static void atomic_wide_statement_append(cc::Context *c, cc::IdList *body,
                                         uint32_t expr, uint32_t loc)
{
    cc::id_list_append(
        c, body,
        cc::statement_new(c, cc::AST_NODE_EXPRESSION, loc, expr, 0, 0));
}

static uint32_t
atomic_wide_statement_expression_finish(cc::Context *c, cc::IdList *body,
                                        cc::ast_qualified_type t,
                                        uint32_t result, uint32_t loc)
{
    cc::atomic_wide_statement_append(c, body, result, loc);
    uint32_t block = cc::statement_new(c, cc::AST_NODE_BLOCK, loc, 0,
                                       cc::id_list_freeze(c, body), body->n);
    uint32_t n = cc::node_new(c, cc::AST_NODE_STATEMENT_EXPRESSION, t, loc);
    AST_NODE(n)->a = block;
    AST_NODE(n)->aux = cc::
        AST_NODE_ASSIGN; /* a lowered operation, not an unused-value warning */
    return n;
}

/* Materialize an operand once, with a declaration so its lifetime spans
 * statements and retry iterations in both backend frame allocators. */
static uint32_t atomic_wide_value_save(cc::Context *c, cc::IdList *body,
                                       uint32_t n, uint32_t loc)
{
    cc::ast_qualified_type t =
        AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, AST_NODE(n)->ty));
    uint32_t s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, 0, t, loc);
    c->syms[s].sc = cc::AST_STORAGE_AUTO;
    uint32_t v = cc::node_new(c, cc::AST_NODE_VARIABLE, t, loc);
    AST_NODE(v)->a = s;
    AST_NODE(v)->flags = cc::AST_NODE_FLAG_LVALUE;
    cc::id_list_append(c, body,
                       cc::node_new_operands(c, cc::AST_NODE_DECLARATION,
                                             cc::type_basic(cc::AST_TYPE_VOID),
                                             loc, s, n));
    return v;
}

/* A plain-type view of aligned storage large enough for the atomic layout. */
static uint32_t atomic_wide_buffer_new(cc::Context *c, cc::IdList *body,
                                       cc::ast_qualified_type t, uint32_t loc)
{
    cc::ast_qualified_type plain =
        AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, t));
    cc::ast_qualified_type storage =
        cc::type_array(c, cc::type_basic(cc::AST_TYPE_UINT128),
                       (cc::type_size(c, t) + 15) / 16, 0);
    uint32_t s = cc::symbol_new(c, cc::AST_SYMBOL_VARIABLE, 0, storage, loc);
    c->syms[s].sc = cc::AST_STORAGE_AUTO;
    uint32_t v = cc::node_new(c, cc::AST_NODE_VARIABLE, storage, loc);
    AST_NODE(v)->a = s;
    AST_NODE(v)->flags = cc::AST_NODE_FLAG_LVALUE;
    cc::id_list_append(c, body,
                       cc::node_new_operands(
                           c, cc::AST_NODE_DECLARATION,
                           cc::type_basic(cc::AST_TYPE_VOID), loc, s,
                           cc::node_new(c, cc::AST_NODE_ZERO, storage, loc)));
    return cc::dereference_build(
        c,
        cc::cast_insert(c, cc::atomic_wide_address_build(c, v, loc),
                        cc::type_pointer(c, plain), cc::AST_CAST_NOP),
        loc);
}

/* Normalized pointer-based forms; use native atomics where possible. */
static uint32_t atomic_wide_memory_build(cc::Context *c, int id,
                                         cc::ast_qualified_type t,
                                         cc::IdList *args, uint32_t loc)
{
    cc::ast_qualified_type result;
    if (id == cc::CC_BUILTIN_ATOMIC_CMPXCHG) {
        result = cc::type_basic(cc::AST_TYPE_BOOL);
    } else {
        result = cc::type_basic(cc::AST_TYPE_VOID);
    }
    if (!cc::atomic_wide_type_is_wide(c, t))
        return cc::builtin_node_new(c, id, result, loc, args);
    cc::IdList call;
    cc::id_list_init(&call);
    cc::id_list_append(
        c, &call, cc::node_integer_new(c, cc::type_size(c, t), c->t_size, loc));
    for (uint32_t i = 0; i < args->n; i++) {
        if (id == cc::CC_BUILTIN_ATOMIC_CMPXCHG && i == 3)
            continue; /* generic ABI is strong; weak has already been evaluated */
        cc::id_list_append(c, &call, args->v[i]);
    }
    const char *name;
    if (id == cc::CC_BUILTIN_ATOMIC_LOAD) {
        name = "__atomic_load";
    } else if (id == cc::CC_BUILTIN_ATOMIC_STORE) {
        name = "__atomic_store";
    } else if (id == cc::CC_BUILTIN_ATOMIC_EXCHANGE) {
        name = "__atomic_exchange";
    } else {
        name = "__atomic_compare_exchange";
    }
    return cc::atomic_wide_call_new(c, name, result, &call, loc);
}

CC_PRIVATE uint32_t atomic_wide_load_build(cc::Context *c, uint32_t n)
{
    uint32_t loc = AST_NODE(n)->loc;
    cc::ast_qualified_type t = AST_NODE(n)->ty,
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
        cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
    cc::atomic_wide_statement_append(
        c, &body,
        cc::atomic_wide_memory_build(c, cc::CC_BUILTIN_ATOMIC_LOAD, t, &args,
                                     loc),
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
    cc::ast_qualified_type t = AST_NODE(lhs)->ty,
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
            cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
        cc::atomic_wide_statement_append(
            c, &body,
            cc::atomic_wide_memory_build(c, cc::CC_BUILTIN_ATOMIC_STORE, t,
                                         &args, loc),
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
        cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
    cc::atomic_wide_statement_append(
        c, &body,
        cc::atomic_wide_memory_build(c, cc::CC_BUILTIN_ATOMIC_LOAD, t, &args,
                                     loc),
        loc);
    uint32_t value;
    if (incdec && cc::type_is_complex(c, plain)) {
        cc::ast_qualified_type et = cc::complex_element_type(c, plain);
        uint32_t re = cc::binary_build(
            c, op, cc::node_rvalue(c, cc::complex_part(c, expected, 0)),
            cc::node_integer_new(c, 1, cc::type_basic(cc::AST_TYPE_INT), loc),
            loc);
        value = cc::complex_node_new(
            c, plain, cc::conversion_apply(c, re, et),
            cc::node_rvalue(c, cc::complex_part(c, expected, 1)), loc);
    } else {
        value = cc::binary_build(
            c, op, cc::node_rvalue(c, expected),
            incdec ? cc::node_integer_new(c, 1,
                                          cc::type_basic(cc::AST_TYPE_INT), loc)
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
        cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc));
    cc::id_list_append(
        c, &args,
        cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
    cc::id_list_append(
        c, &args,
        cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
    uint32_t cas = cc::atomic_wide_memory_build(
        c, cc::CC_BUILTIN_ATOMIC_CMPXCHG, t, &args, loc);
    uint32_t retry = cc::node_binary_new(
        c, lex::LEX_TOKEN_EQUAL_EQUAL, cc::type_basic(cc::AST_TYPE_INT), cas,
        cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc), loc);
    cc::id_list_append(
        c, &body,
        cc::statement_new(
            c, cc::AST_NODE_DO, loc, retry,
            cc::statement_new(c, cc::AST_NODE_EXPRESSION, loc, update, 0, 0),
            0));
    uint32_t selected;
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
                                              cc::ast_qualified_type t,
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
    if (id == cc::CC_BUILTIN_SYNC_VAL_CAS ||
        id == cc::CC_BUILTIN_SYNC_BOOL_CAS) {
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
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
        uint32_t cas = cc::atomic_wide_memory_build(
            c, cc::CC_BUILTIN_ATOMIC_CMPXCHG, t, &args, loc);
        if (id == cc::CC_BUILTIN_SYNC_BOOL_CAS)
            return cc::atomic_wide_statement_expression_finish(
                c, &body, cc::type_basic(cc::AST_TYPE_BOOL), cas, loc);
        cc::atomic_wide_statement_append(c, &body, cas, loc);
        return cc::atomic_wide_statement_expression_finish(
            c, &body, AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, t)),
            cc::node_rvalue(c, expected), loc);
    }
    if (id >= cc::CC_BUILTIN_ATOMIC_FETCH_ADD &&
        id <= cc::CC_BUILTIN_ATOMIC_MIN_FETCH) {
        bool post = id < cc::CC_BUILTIN_ATOMIC_ADD_FETCH;
        int k = id - (post ? cc::CC_BUILTIN_ATOMIC_FETCH_ADD
                           : cc::CC_BUILTIN_ATOMIC_ADD_FETCH);
        static const auto ops = std::to_array<const int>(
            {lex::LEX_TOKEN_PLUS, lex::LEX_TOKEN_MINUS,
             lex::LEX_TOKEN_AMPERSAND, lex::LEX_TOKEN_PIPE,
             lex::LEX_TOKEN_CARET, lex::LEX_TOKEN_AMPERSAND});
        uint32_t old = cc::atomic_wide_buffer_new(c, &body, t, loc),
                 desired = cc::atomic_wide_buffer_new(c, &body, t, loc);
        cc::id_list_append(c, &args, a[0]);
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, old, loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
        cc::atomic_wide_statement_append(
            c, &body,
            cc::atomic_wide_memory_build(c, cc::CC_BUILTIN_ATOMIC_LOAD, t,
                                         &args, loc),
            loc);
        uint32_t value;
        if (k < 6) {
            value = cc::binary_build(c, ops[static_cast<size_t>(k)],
                                     cc::node_rvalue(c, old),
                                     cc::node_rvalue(c, a[1]), loc);
            if (k == 5)
                value =
                    cc::binary_build(c, lex::LEX_TOKEN_CARET, value,
                                     cc::node_integer_new(c, -1, t, loc), loc);
        } else {
            uint32_t cond = cc::binary_build(
                c, k == 6 ? lex::LEX_TOKEN_GREATER : lex::LEX_TOKEN_LESS,
                cc::node_rvalue(c, old), cc::node_rvalue(c, a[1]), loc);
            value = cc::node_new(c, cc::AST_NODE_CONDITIONAL, t, loc);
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
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
        cc::id_list_append(
            c, &args,
            cc::node_integer_new(c, 5, cc::type_basic(cc::AST_TYPE_INT), loc));
        uint32_t cas = cc::atomic_wide_memory_build(
            c, cc::CC_BUILTIN_ATOMIC_CMPXCHG, t, &args, loc);
        uint32_t retry = cc::node_binary_new(
            c, lex::LEX_TOKEN_EQUAL_EQUAL, cc::type_basic(cc::AST_TYPE_INT),
            cas,
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc),
            loc);
        cc::id_list_append(
            c, &body,
            cc::statement_new(c, cc::AST_NODE_DO, loc, retry,
                              cc::statement_new(c, cc::AST_NODE_EXPRESSION, loc,
                                                update, 0, 0),
                              0));
        return cc::atomic_wide_statement_expression_finish(
            c, &body, AST_QUALIFIED_TYPE_UNQUALIFIED(cc::type_unatomic(c, t)),
            cc::node_rvalue(c, post ? old : desired), loc);
    }
    uint32_t tmp = 0, result = 0, expected = 0, expected_lvalue = 0;
    int normalized = id;
    if (id <= cc::CC_BUILTIN_ATOMIC_CMPXCHG_N) {
        if (id == cc::CC_BUILTIN_ATOMIC_LOAD_N) {
            normalized = cc::CC_BUILTIN_ATOMIC_LOAD;
        } else if (id == cc::CC_BUILTIN_ATOMIC_STORE_N) {
            normalized = cc::CC_BUILTIN_ATOMIC_STORE;
        } else if (id == cc::CC_BUILTIN_ATOMIC_EXCHANGE_N) {
            normalized = cc::CC_BUILTIN_ATOMIC_EXCHANGE;
        } else {
            normalized = cc::CC_BUILTIN_ATOMIC_CMPXCHG;
        }
        if (id != cc::CC_BUILTIN_ATOMIC_LOAD_N) {
            tmp = cc::atomic_wide_buffer_new(c, &body, t, loc);
            int selected;
            if (id == cc::CC_BUILTIN_ATOMIC_CMPXCHG_N) {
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
        if (id == cc::CC_BUILTIN_ATOMIC_LOAD_N ||
            id == cc::CC_BUILTIN_ATOMIC_EXCHANGE_N)
            result = cc::atomic_wide_buffer_new(c, &body, t, loc);
    }
    cc::id_list_append(c, &args, a[0]);
    if (id == cc::CC_BUILTIN_ATOMIC_LOAD_N) {
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, result, loc));
        cc::id_list_append(c, &args, a[1]);
    } else if (id == cc::CC_BUILTIN_ATOMIC_STORE_N ||
               id == cc::CC_BUILTIN_ATOMIC_EXCHANGE_N) {
        cc::id_list_append(c, &args,
                           cc::atomic_wide_address_build(c, tmp, loc));
        if (result)
            cc::id_list_append(c, &args,
                               cc::atomic_wide_address_build(c, result, loc));
        cc::id_list_append(c, &args, a[2]);
    } else if (id == cc::CC_BUILTIN_ATOMIC_CMPXCHG_N) {
        expected = cc::atomic_wide_buffer_new(c, &body, t, loc);
        expected_lvalue = cc::dereference_build(
            c,
            cc::cast_insert(c, a[1],
                            cc::type_pointer(c, AST_QUALIFIED_TYPE_UNQUALIFIED(
                                                    cc::type_unatomic(c, t))),
                            cc::AST_CAST_NOP),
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
            c, lex::LEX_TOKEN_EQUAL_EQUAL, cc::type_basic(cc::AST_TYPE_INT),
            cc::node_rvalue(c, ok),
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc),
            loc);
        uint32_t copy = cc::assignment_build(c, 0, expected_lvalue,
                                             cc::node_rvalue(c, expected), loc);
        cc::id_list_append(
            c, &body,
            cc::statement_new(
                c, cc::AST_NODE_IF, loc, failed,
                cc::statement_new(c, cc::AST_NODE_EXPRESSION, loc, copy, 0, 0),
                0));
        return cc::atomic_wide_statement_expression_finish(
            c, &body, cc::type_basic(cc::AST_TYPE_BOOL), cc::node_rvalue(c, ok),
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
