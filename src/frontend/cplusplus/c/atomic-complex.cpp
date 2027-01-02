/* x op= y, x++ and --x of an _Atomic complex object, whose arithmetic the front end writes as a tree of its two parts
 * (complex.cpp): a loop of a compare and exchange of the whole object.  And the call that asks the run-time library
 * whether an object is lock-free. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

static uint32_t atomic_complex_address_build(Context *c, uint32_t n,
                                             uint32_t loc)
{
    uint32_t a = node_new(c, AstNodeKind::Address,
                          type_pointer(c, node_at(c, n)->ty), loc);
    node_at(c, a)->a = n;
    return a;
}

static uint32_t atomic_complex_call_new(Context *c, const char *name,
                                        AstQualifiedType result, IdList *args,
                                        uint32_t loc)
{
    std::array<AstQualifiedType, 6> params;
    for (uint32_t i = 0; i < args->size(); i++)
        params[i] = node_at(c, (*args)[i])->ty;
    AstQualifiedType ft =
        type_function(c, result, params.data(), args->size(), 0);
    uint32_t s = symbol_new(c, AstSymbolKind::Function, port::intern_cstr(name),
                            ft, loc);
    c->syms[s].sc = AstStorageClass::Extern;
    c->syms[s].flags |= AstSymbolFlagGlobal | AstSymbolFlagUsed;
    uint32_t fn = node_new(c, AstNodeKind::Variable, ft, loc),
             call = node_new(c, AstNodeKind::Call, result, loc);
    node_at(c, fn)->a = s;
    node_at(c, call)->a = conversion_decay(c, fn);
    node_at(c, call)->b = id_list_freeze(c, args);
    node_at(c, call)->c = args->size();
    return call;
}

uint32_t atomic_lock_free_call_build(Context *c, IdList *args, uint32_t loc)
{
    return atomic_complex_call_new(c, "__atomic_is_lock_free",
                                   type_basic(AstTypeKind::Bool), args, loc);
}

static void atomic_complex_statement_append(Context *c, IdList *body,
                                            uint32_t expr, uint32_t loc)
{
    id_list_append(body,
                   statement_new(c, AstNodeKind::Expression, loc, expr, 0, 0));
}

static uint32_t atomic_complex_statement_expression_finish(
    Context *c, IdList *body, AstQualifiedType t, uint32_t result, uint32_t loc)
{
    atomic_complex_statement_append(c, body, result, loc);
    uint32_t block = statement_new(c, AstNodeKind::Block, loc, 0,
                                   id_list_freeze(c, body), body->size());
    uint32_t n = node_new(c, AstNodeKind::StatementExpression, t, loc);
    node_at(c, n)->a = block;
    node_at(c, n)->aux = static_cast<uint16_t>(
        AstNodeKind::
            Assign); /* a lowered operation, not an unused-value warning */
    return n;
}

/* Materialize an operand once, with a declaration so its lifetime spans
 * statements and retry iterations in both backend frame allocators. */
static uint32_t atomic_complex_value_save(Context *c, IdList *body, uint32_t n,
                                          uint32_t loc)
{
    AstQualifiedType t =
        ast_type_unqualified(type_unatomic(c, node_at(c, n)->ty));
    uint32_t s = symbol_new(c, AstSymbolKind::Variable, 0, t, loc);
    c->syms[s].sc = AstStorageClass::Auto;
    uint32_t v = node_new(c, AstNodeKind::Variable, t, loc);
    node_at(c, v)->a = s;
    node_at(c, v)->flags = AstNodeFlagLvalue;
    id_list_append(body,
                   node_new_operands(c, AstNodeKind::Declaration,
                                     type_basic(AstTypeKind::Void), loc, s, n));
    return v;
}

/* A plain-type view of aligned storage large enough for the atomic layout. */
static uint32_t atomic_complex_buffer_new(Context *c, IdList *body,
                                          AstQualifiedType t, uint32_t loc)
{
    AstQualifiedType plain = ast_type_unqualified(type_unatomic(c, t));
    AstQualifiedType storage = type_array(c, type_basic(AstTypeKind::Uint128),
                                          (type_size(c, t) + 15) / 16, 0);
    uint32_t s = symbol_new(c, AstSymbolKind::Variable, 0, storage, loc);
    c->syms[s].sc = AstStorageClass::Auto;
    uint32_t v = node_new(c, AstNodeKind::Variable, storage, loc);
    node_at(c, v)->a = s;
    node_at(c, v)->flags = AstNodeFlagLvalue;
    id_list_append(
        body, node_new_operands(c, AstNodeKind::Declaration,
                                type_basic(AstTypeKind::Void), loc, s,
                                node_new(c, AstNodeKind::Zero, storage, loc)));
    return dereference_build(
        c,
        cast_insert(c, atomic_complex_address_build(c, v, loc),
                    type_pointer(c, plain), AstCastKind::Nop),
        loc);
}

/* rhs==0: ++/-- (post selects the old snapshot). The RHS and object address are saved
 * outside the loop, while a failed CAS refreshes the entire expected value. */
uint32_t atomic_complex_update_build(Context *c, uint32_t lhs, uint32_t rhs,
                                     int op, bool post, uint32_t loc)
{
    AstQualifiedType t = node_at(c, lhs)->ty,
                     plain = ast_type_unqualified(type_unatomic(c, t));
    bool incdec = !rhs;
    IdList body, args;
    id_list_init(c, &body);
    id_list_init(c, &args);
    uint32_t ptr = atomic_complex_value_save(
        c, &body, atomic_complex_address_build(c, lhs, loc), loc);
    if (rhs)
        rhs = atomic_complex_value_save(c, &body, node_rvalue(c, rhs), loc);
    uint32_t desired = atomic_complex_buffer_new(c, &body, t, loc);
    uint32_t expected = atomic_complex_buffer_new(c, &body, t, loc);
    id_list_append(&args, ptr);
    id_list_append(&args, atomic_complex_address_build(c, expected, loc));
    id_list_append(&args,
                   node_integer_new(c, 5, type_basic(AstTypeKind::Int), loc));
    atomic_complex_statement_append(
        c, &body,
        builtin_node_new(c, BuiltinId::AtomicLoad,
                         type_basic(AstTypeKind::Void), loc, &args),
        loc);
    uint32_t value = 0;
    if (incdec) {
        AstQualifiedType et = complex_element_type(c, plain);
        uint32_t re = binary_build(
            c, op, node_rvalue(c, complex_part(c, expected, 0)),
            node_integer_new(c, 1, type_basic(AstTypeKind::Int), loc), loc);
        value =
            complex_node_new(c, plain, conversion_apply(c, re, et),
                             node_rvalue(c, complex_part(c, expected, 1)), loc);
    } else {
        value = binary_build(c, op, node_rvalue(c, expected),
                             node_rvalue(c, rhs), loc);
    }
    uint32_t update = assignment_build(c, 0, desired, value, loc);
    args.clear();
    id_list_append(&args, ptr);
    id_list_append(&args, atomic_complex_address_build(c, expected, loc));
    id_list_append(&args, atomic_complex_address_build(c, desired, loc));
    id_list_append(&args,
                   node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc));
    id_list_append(&args,
                   node_integer_new(c, 5, type_basic(AstTypeKind::Int), loc));
    id_list_append(&args,
                   node_integer_new(c, 5, type_basic(AstTypeKind::Int), loc));
    uint32_t cas = builtin_node_new(c, BuiltinId::AtomicCmpxchg,
                                    type_basic(AstTypeKind::Bool), loc, &args);
    uint32_t retry = node_binary_new(
        c, lex::LexTokenEqualEqual, type_basic(AstTypeKind::Int), cas,
        node_integer_new(c, 0, type_basic(AstTypeKind::Bool), loc), loc);
    id_list_append(&body,
                   statement_new(c, AstNodeKind::Do, loc, retry,
                                 statement_new(c, AstNodeKind::Expression, loc,
                                               update, 0, 0),
                                 0));
    return atomic_complex_statement_expression_finish(
        c, &body, plain, node_rvalue(c, post ? expected : desired), loc);
}

} // namespace cc

} // extern "C++"
