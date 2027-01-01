/*
 * expression.c: the walker's expressions: types and values, constant folding, lvalues, bit-fields,
 * conversions, operators, VLAs, calls, builtins, and conditions that branch instead of producing a
 * value.  The one place that decides what a C expression means for every CPU (walk.cppm).
 *
 * Every function is a template, walk_f_t<Target>, instantiated for x86-64's direct lowering (walk_f) and
 * for the VIR builder (virbuild_walk_f).  So nothing in this file may call a CPU
 * directly: every operation goes through WALK_LOWER(), and what the CPU cannot do is for it to refuse (walk_unsupported_fail
 * or eerror, which under VIR makes the function fall back to the direct emitter instead of
 * failing the TU).  A value (val) is a constant, a symbol address with offset, or a physical register
 * the walker has allocated and must free (walk_value_free); getting this ownership wrong leaks a register.  Folding agrees with the hardware through codegen_integer_truncate and
 * the opt/ recipes, and is gated by -O1 (cc_options.opt) where clang does it only with optimisation.
 */
module;

#include <math.h>
#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/attributes.h"
#include "common/literal.h"

module codegen;

import :internal;
import :walk;

extern "C++" {
#include "templates.h"

namespace codegen
{

/* ---------------- types and values ---------------- */

template <class Target>
int walk_type_size_t(cc::Unit *c, cc::AstQualifiedType t)
{
    uint64_t n = ast_type_kind(c, t) == cc::AstTypeKind::Void
                     ? 0
                     : codegen_type_size(c, t);

    if (n > 8) {
        return 16;
    }
    return static_cast<int>(n);
}

template <class Target>
bool walk_type_is_signed_t(cc::Unit *c, cc::AstQualifiedType t)
{
    return !codegen_type_is_pointer(c, t) && codegen_type_is_integer(c, t) &&
           codegen_type_is_signed(c, t);
}

/* the width an integer operation of type t runs at */
template <class Target>
static int walk_operation_width_t(cc::Unit *c, cc::AstQualifiedType t)
{
    if (walk_type_size_t<Target>(c, t) > 4) {
        return 8;
    }
    return 4;
}

static VNOINLINE VCOLD VNORETURN void
walk_unsupported_fail(CodegenContext *e, uint32_t n, const char *what)
{
    cc::Unit *c = e->compile_context;

    codegen_fatal_report(e, ast_node(c, n)->loc,
                         "%s is not supported by the shared code generator yet",
                         what);
}

/* what a node kind is called in a refusal (a statement kind reaching an
   expression is a bug in the producer of the AST, not a missing feature) */
template <class Target>
static const char *walk_node_kind_name_t(cc::AstNodeKind op)
{
    static constexpr auto nm =
        common::indexed_table<const char *, cc::AstNodeKindCount>(
            {{cc::AstNodeKind::None, "an empty expression"},
             {cc::AstNodeKind::Number, "an integer constant"},
             {cc::AstNodeKind::FloatNumber, "a floating constant"},
             {cc::AstNodeKind::BitintNumber, "a _BitInt constant"},
             {cc::AstNodeKind::String, "a string literal"},
             {cc::AstNodeKind::Variable, "a variable"},
             {cc::AstNodeKind::Member, "a member"},
             {cc::AstNodeKind::Index, "an index"},
             {cc::AstNodeKind::Call, "a call"},
             {cc::AstNodeKind::Builtin, "a builtin"},
             {cc::AstNodeKind::Cast, "a cast"},
             {cc::AstNodeKind::Unary, "a unary operation"},
             {cc::AstNodeKind::Address, "an address-of"},
             {cc::AstNodeKind::Dereference, "a dereference"},
             {cc::AstNodeKind::PreIncrement, "a pre-increment"},
             {cc::AstNodeKind::PreDecrement, "a pre-decrement"},
             {cc::AstNodeKind::PostIncrement, "a post-increment"},
             {cc::AstNodeKind::PostDecrement, "a post-decrement"},
             {cc::AstNodeKind::Binary, "a binary operation"},
             {cc::AstNodeKind::LogicalAnd, "a logical and"},
             {cc::AstNodeKind::LogicalOr, "a logical or"},
             {cc::AstNodeKind::Assign, "an assignment"},
             {cc::AstNodeKind::Conditional, "a conditional"},
             {cc::AstNodeKind::Comma, "a comma expression"},
             {cc::AstNodeKind::SizeofVla, "sizeof of a VLA"},
             {cc::AstNodeKind::StatementExpression, "a statement expression"},
             {cc::AstNodeKind::CompoundLiteral, "a compound literal"},
             {cc::AstNodeKind::Initializer, "an initializer list"},
             {cc::AstNodeKind::Designator,
              "a designator outside an initializer"},
             {cc::AstNodeKind::LabelAddress, "a label address"},
             {cc::AstNodeKind::VaArg, "va_arg"},
             {cc::AstNodeKind::Zero, "an implicit zero value"},
             {cc::AstNodeKind::Complex, "a complex value"},
             {cc::AstNodeKind::Block, "a block statement in an expression"},
             {cc::AstNodeKind::Expression,
              "an expression statement in an expression"},
             {cc::AstNodeKind::Declaration, "a declaration in an expression"},
             {cc::AstNodeKind::If, "an if statement in an expression"},
             {cc::AstNodeKind::While, "a while statement in an expression"},
             {cc::AstNodeKind::Do, "a do statement in an expression"},
             {cc::AstNodeKind::For, "a for statement in an expression"},
             {cc::AstNodeKind::Switch, "a switch statement in an expression"},
             {cc::AstNodeKind::Case, "a case label in an expression"},
             {cc::AstNodeKind::Default, "a default label in an expression"},
             {cc::AstNodeKind::Label, "a label in an expression"},
             {cc::AstNodeKind::Goto, "a goto in an expression"},
             {cc::AstNodeKind::GotoIndirect,
              "a computed goto in an expression"},
             {cc::AstNodeKind::Break, "a break in an expression"},
             {cc::AstNodeKind::Continue, "a continue in an expression"},
             {cc::AstNodeKind::Return, "a return in an expression"},
             {cc::AstNodeKind::Asm, "an asm statement in an expression"}});

    if (nm[op])
        return nm[op];
    return "this expression";
}

template <class Target>
static void walk_scalar_check_t(CodegenContext *e, uint32_t n,
                                cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    cc::AstTypeKind k = ast_type_kind(c, t);

    if ((k == cc::AstTypeKind::Int128 || k == cc::AstTypeKind::Uint128) &&
        !Target::op_i128mem())
        walk_unsupported_fail(e, n, "__int128");
}

template <class Target>
bool walk_type_is_wide_t(cc::Unit *c, cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::Int128 ||
           ast_type_kind(c, t) == cc::AstTypeKind::Uint128;
}

template <class Target>
bool walk_type_is_in_memory_t(CodegenContext *e, cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;

    switch (ast_type_kind(c, t)) {
    case cc::AstTypeKind::Bitint:
    case cc::AstTypeKind::UnsignedBitint:
    case cc::AstTypeKind::Struct:
    case cc::AstTypeKind::Union:
    case cc::AstTypeKind::Array:
    case cc::AstTypeKind::Vector:
    case cc::AstTypeKind::Float128:
        return true;
    case cc::AstTypeKind::SveBuiltin:
        return codegen_type_is_sve(c, t);
    case cc::AstTypeKind::LongDouble:
        if (codegen_type_size(c, t) == 8) /* (MSVC's is a double) */
            return false;
        return Target::op_ldmem();
    case cc::AstTypeKind::Int128:
    case cc::AstTypeKind::Uint128:
        return Target::op_i128mem();
    default:
        return false;
    }
}

/* t is IEEE binary128: __float128, or long double off x86-64 (arm64 Linux; x86-64's is x87) */
template <class Target>
static bool walk_type_is_quad_t(cc::Unit *c, cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::Float128 ||
           (ast_type_kind(c, t) == cc::AstTypeKind::LongDouble &&
            !target_is_x64(c) && walk_type_size_t<Target>(c, t) == 16);
}

/* a float value's register (float/double: the CPU's float registers) */
template <class Target>
static bool walk_type_is_in_float_register_t(CodegenContext *e,
                                             cc::AstQualifiedType t)
{
    return codegen_type_is_float(e->compile_context, t) &&
           !walk_type_is_in_memory_t<Target>(e, t);
}

/* a new temporary for a value of type t */
template <class Target>
static int walk_register_temporary_new_t(CodegenContext *e,
                                         cc::AstQualifiedType t)
{
    if (walk_type_is_in_float_register_t<Target>(e, t)) {
        return Target::op_ftreg(e);
    }
    return Target::op_treg(e);
}

template <class Target>
int walk_value_to_register_t(CodegenContext *e, CodegenValue *v)
{
    if (v->kind == CodegenValueRegister)
        return v->register_number;
    return Target::op_toreg(e, v);
}

template <class Target>
void walk_value_free_t(CodegenContext *e, const CodegenValue *v)
{
    if (v->kind == CodegenValueRegister)
        Target::op_tfree(e, v->register_number);
}

/* an address that may be 0 at run time: an undefined weak symbol's */
template <class Target>
bool walk_symbol_address_may_be_zero_t(cc::Unit *c, CodegenValue v)
{
    const cc::Sym *y = nullptr;

    if (v.kind != CodegenValueAddress ||
        reference_kind(v.reference) != CodegenReferenceSymbol)
        return false;
    y = &c->syms[reference_index(v.reference)];
    return (y->flags & cc::AstSymbolFlagWeak) &&
           !(y->flags & cc::AstSymbolFlagDefined);
}

/* v as a value of type t (truncated as an integer of t) */
template <class Target>
static CodegenValue walk_value_constant_t(cc::Unit *c, I128 v,
                                          cc::AstQualifiedType t)
{
    return codegen_value_constant(codegen_integer_truncate(c, v, t));
}

/* ---------------- folding: both operands constant ---------------- */

static bool walk_operator_is_comparison(int op)
{
    common::Comparison comparison{};
    return cc::comparison_of(op, &comparison);
}

template <class Target>
static bool walk_integer_fold_t(cc::Unit *c, int op, cc::AstQualifiedType t,
                                I128 a, I128 b, I128 *r)
{
    common::IntegerOperation operation{};
    if (!cc::integer_operation_of(op, &operation))
        return false;
    common::IntegerType type = codegen::integer_type(c, t);
    a = codegen_integer_truncate(c, a, t),
    b = codegen_integer_truncate(c, b, t);
    /* a signed division by -1 stays an instruction, whatever the dividend */
    if (type.is_signed && b == -1 &&
        (operation == common::IntegerOperation::Divide ||
         operation == common::IntegerOperation::Remainder))
        return false;
    common::IntegerResult result =
        common::integer_operate(operation, type, a, b);
    if (result.trapped)
        return false; /* at run time */
    *r = codegen_integer_truncate(c, result.value, t);
    return true;
}

/* op is a comparison */
template <class Target>
static bool walk_comparison_fold_t(int op, bool sg, I128 a, I128 b)
{
    common::Comparison comparison = common::Comparison::NotEqual;
    cc::comparison_of(op, &comparison);
    return common::integer_compare(comparison, sg, a, b);
}

/* ---------------- lvalues ---------------- */

template <class Target>
static CodegenLvalue walk_lvalue_from_value_t(CodegenContext *e, CodegenValue v,
                                              cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    CodegenLvalue l = {.kind = 0};

    if (v.kind == CodegenValueAddress) {
        l.kind = CodegenLvalueSymbol;
        l.reference = v.reference;
        l.offset = static_cast<int64_t>(v.integer);
    } else {
        l.kind = CodegenLvalueRegister;
        l.register_number =
            static_cast<uint8_t>(walk_value_to_register_t<Target>(e, &v));
    }
    l.align = ast_type_kind(c, t) == cc::AstTypeKind::Void
                  ? 1
                  : codegen_type_alignment(c, t);
    return l;
}

template <class Target>
static void walk_lvalue_free_t(CodegenContext *e, const CodegenLvalue *l)
{
    if (l->kind == CodegenLvalueRegister)
        Target::op_tfree(e, l->register_number);
}

/* a local's frame slot, made on first use */
/* a local's storage: a free range it fits in, else new */
template <class Target>
static int64_t walk_local_storage_t(CodegenContext *e, uint64_t size,
                                    uint32_t align)
{
    int64_t o = 0;

    if (!codegen::walk_slot_free_take(e->walk_state, size, align, &o))
        return walk_slot_permanent_kind_t<Target>(e, size, align,
                                                  WalkSlotLocal);
    Target::op_slot(e, o, size, align, WalkSlotLocal);
    return o;
}

template <class Target> int64_t walk_local_slot_t(CodegenContext *e, uint32_t s)
{
    WalkState *state = e->walk_state;
    cc::Unit *c = e->compile_context;

    if (state->symbol_generations[s] != state->generation) {
        state->symbol_generations[s] = state->generation;
        if (ast_type(c, c->syms[s].ty)->flags & cc::AstTypeFlagVla)
            state->symbol_offsets[s] = walk_slot_permanent_kind_t<Target>(
                e, 24, 8, WalkSlotLocal); /* { address, sp before it, bytes } */
        else {
            uint64_t size = 0;
            if (codegen_type_size(c, c->syms[s].ty)) {
                size = codegen_type_size(c, c->syms[s].ty);
            } else {
                size = 1;
            }
            uint32_t align = 0;
            if (codegen_symbol_alignment(c, s)) {
                align = codegen_symbol_alignment(c, s);
            } else {
                align = 1;
            }
            if (state->inline_local_depth &&
                state->local_slot_count < WALK_TEMPORARY_SLOT_MAX &&
                size <= UINT32_MAX) {
                /* a local of an inline copy: given back when the copy ends */
                state->symbol_offsets[s] =
                    codegen::walk_local_storage_t<Target>(e, size, align);
                state->local_slots[state->local_slot_count++] = VCC_LITERAL(
                    struct WalkLocalSlotEntry, state->symbol_offsets[s],
                    (uint32_t)size, align, s);
            } else if (state->statement_depth && size <= UINT32_MAX) {
                /* a block's local: given back at the block's end */
                state->symbol_offsets[s] =
                    codegen::walk_local_storage_t<Target>(e, size, align);
            } else {
                state->symbol_offsets[s] = walk_slot_permanent_kind_t<Target>(
                    e, size, align, WalkSlotLocal);
            }
            if (state->canary)
                Target::op_slot_holds(e, state->symbol_offsets[s],
                                      c->syms[s].ty);
        }
        if (!state->inline_local_depth) {
            /* (-g: a VLA's slot starts with its address) */
            bool vla = ast_type(c, c->syms[s].ty)->flags & cc::AstTypeFlagVla;
            codegen_debug_local_add(e, s, state->symbol_offsets[s], false, vla);
            if (!e->debug_locals.empty() &&
                e->debug_locals[e->debug_locals.size() - 1].symbol == s)
                e->debug_locals[e->debug_locals.size() - 1].slot_limit =
                    codegen::virbuild_slot_count(e);
        }
    }
    return state->symbol_offsets[s];
}

/* n is a[K] of a local array that does not escape, an integer element: a and K */
template <class Target>
static bool walk_array_element_of_t(CodegenContext *e, uint32_t n, uint32_t *s,
                                    int64_t *k)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    uint32_t a = 0;
    const cc::Ctype *at = nullptr;

    if (!codegen_expression_is_constant_index(c, n) ||
        !codegen_type_is_integer(c, x->ty) ||
        walk_type_is_wide_t<Target>(c, x->ty) ||
        (cc::ast_type_qualifiers(x->ty) & cc::AstQualifierVolatile))
        return false;
    a = ast_node(c, ast_node(c, x->a)->a)->a, at = ast_type(c, c->syms[a].ty);
    if (!codegen_symbol_is_local_variable(c, a) ||
        c->syms[a].sc == cc::AstStorageClass::Static ||
        (e->unit->symbol_flags[a] & CodegenSymbolArrayEscapes) ||
        (cc::ast_type_qualifiers(c->syms[a].ty) & cc::AstQualifierVolatile) ||
        codegen_symbol_attributes(c, a)->cleanup ||
        at->kind != cc::AstTypeKind::Array ||
        (at->flags & (cc::AstTypeFlagVla | cc::AstTypeFlagIncomplete)) ||
        codegen_expression_constant_index(c, n) >= at->n)
        return false;
    *s = a, *k = codegen_expression_constant_index(c, n);
    return true;
}

template <class Target>
static int walk_array_element_find_t(CodegenContext *e, uint32_t s, int64_t k)
{
    WalkState *state = e->walk_state;

    for (int i = 0; i < state->array_element_count; i++)
        if (state->array_elements[i].symbol == s &&
            state->array_elements[i].index == k &&
            state->array_elements[i].generation == state->generation &&
            state->array_elements[i].instance == state->instance)
            return i;
    return -1;
}

template <class Target>
static void walk_array_element_drop_t(CodegenContext *e, uint32_t s, int64_t k,
                                      bool all)
{
    WalkState *state = e->walk_state;

    for (int i = 0; i < state->array_element_count; i++)
        if (state->array_elements[i].symbol == s &&
            (all || state->array_elements[i].index == k))
            state->array_elements[i] =
                state->array_elements[--state->array_element_count],
            i--;
}

/* a local array's element values are unknown again (a label, its declaration) */
template <class Target>
void walk_array_elements_clear_t(CodegenContext *e, uint32_t s)
{
    if (s == UINT32_MAX)
        e->walk_state->array_element_count = 0,
        e->walk_state->parameter_constant_count = 0;
    else
        walk_array_element_drop_t<Target>(e, s, 0, true);
}

template <class Target>
static bool walk_parameter_constant_get_t(CodegenContext *e, uint32_t s,
                                          CodegenValue *v)
{
    WalkState *state = e->walk_state;

    for (const auto &parameter_constant : common::vspan(
             state->parameter_constants, state->parameter_constant_count))
        if (parameter_constant.symbol == s &&
            parameter_constant.generation ==
                state
                    ->generation) { /* (the parameters of one copy: its own syms) */
            *v = parameter_constant.value;
            return true;
        }
    return false;
}

template <class Target>
static CodegenLvalue walk_lvalue_emit_node_t(CodegenContext *e, uint32_t n);
static bool walk_reaches_union_member(cc::Unit *c, uint32_t n);

template <class Target>
CodegenLvalue walk_lvalue_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    CodegenLvalue l = codegen::walk_lvalue_emit_node_t<Target>(e, n);
    const cc::Node *x = ast_node(c, n);

    if ((x->op == cc::AstNodeKind::Index ||
         x->op == cc::AstNodeKind::Dereference) &&
        codegen::walk_reaches_union_member(c, x->a))
        l.may_alias = 1;
    return l;
}

template <class Target>
static CodegenLvalue walk_lvalue_emit_node_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    CodegenLvalue l = {.kind = 0};
    {
        uint32_t as = 0;
        int64_t ak = 0;

        if (walk_array_element_of_t<Target>(e, n, &as, &ak))
            walk_array_element_drop_t<Target>(
                e, as, ak, false); /* (written, or its address used) */
        if (x->op == cc::AstNodeKind::Variable &&
            e->walk_state
                ->parameter_constant_count) /* (a provisional constant ends at a write, or its address) */
            for (int i = 0; i < e->walk_state->parameter_constant_count; i++)
                if (e->walk_state->parameter_constants[i].symbol == x->a)
                    e->walk_state->parameter_constants[i] =
                        e->walk_state->parameter_constants
                            [--e->walk_state->parameter_constant_count],
                    i--;
    }

    switch (x->op) {
    case cc::AstNodeKind::Variable: {
        uint32_t s = x->a, cs = 0;

        if (codegen_symbol_is_local_variable(c, s) &&
            ((ast_type(c, c->syms[s].ty)->flags & cc::AstTypeFlagVla) ||
             ((c->syms[s].flags & cc::AstSymbolFlagParameter) &&
              Target::op_byref(e, s)))) {
            CodegenLvalue a = {.kind = CodegenLvalueFrame,
                               .align = 8,
                               .offset = walk_local_slot_t<Target>(e, s)};
            int r = Target::op_treg(e);

            Target::op_load(e, r, &a, 8, false);
            return walk_lvalue_from_value_t<Target>(
                e, walk_value_from_register_t<Target>(r), c->syms[s].ty);
        }
        if (codegen_symbol_is_local_variable(c, s)) {
            if (Target::op_local(e, s, &l))
                return l;
            l.kind = CodegenLvalueFrame;
            l.offset = walk_local_slot_t<Target>(e, s);
            l.align = codegen_symbol_alignment(c, s);
            return l;
        }
        cs = codegen_symbol_canonical(c, s);
        codegen_reference_note(e, reference_make(CodegenReferenceSymbol, cs));
        if ((c->syms[cs].flags | c->syms[s].flags) & cc::AstSymbolFlagThread) {
            const cc::Attrs *ta = codegen_symbol_attributes(c, cs);
            const cc::TlsModel model = cc::tls_model_choose(
                *c->o, ta ? ta->tlsmodel : cc::TlsModel::None,
                (c->syms[cs].flags &
                 (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)) != 0);
            if (model < cc::TlsModel::InitialExec)
                e->has_calls = true; /* (local-dynamic as general dynamic) */
            return walk_lvalue_from_value_t<Target>(
                e,
                walk_value_from_register_t<Target>(Target::op_tlsaddr(
                    e, reference_make(CodegenReferenceSymbol, cs),
                    cc::tls_address_way(model))),
                c->syms[s].ty);
        }
        l.kind = CodegenLvalueSymbol;
        l.reference = reference_make(CodegenReferenceSymbol, cs);
        l.align = codegen_symbol_alignment(c, cs);
        return l;
    }
    case cc::AstNodeKind::String:
        codegen_reference_note(e, reference_make(CodegenReferenceString, x->a));
        l.kind = CodegenLvalueSymbol;
        l.reference = reference_make(CodegenReferenceString, x->a);
        l.align = c->strs[x->a].esz;
        return l;
    case cc::AstNodeKind::Dereference:
        return walk_lvalue_from_value_t<Target>(
            e, walk_value_emit_t<Target>(e, x->a),
            ast_type(c, ast_node(c, x->a)->ty)->base);
    case cc::AstNodeKind::ResultObject: {
        CodegenLvalue at = {.kind = CodegenLvalueFrame,
                            .align = 8,
                            .offset = e->walk_state->return_record.slot};
        int r = Target::op_treg(e);

        Target::op_load(e, r, &at, 8, false);
        return walk_lvalue_from_value_t<Target>(
            e, walk_value_from_register_t<Target>(r), x->ty);
    }
    case cc::AstNodeKind::Member: {
        const cc::Field *f = &c->types.tags[x->b].f[x->c];
        const cc::Node *b = ast_node(c, x->a);

        if (b->flags & cc::AstNodeFlagLvalue ||
            b->op == cc::AstNodeKind::Variable ||
            b->op == cc::AstNodeKind::Dereference ||
            b->op == cc::AstNodeKind::Member ||
            b->op == cc::AstNodeKind::Index ||
            b->op == cc::AstNodeKind::String ||
            b->op == cc::AstNodeKind::CompoundLiteral)
            l = walk_lvalue_emit_t<Target>(e, x->a);
        else /* a record rvalue is its address */
            l = walk_lvalue_from_value_t<Target>(
                e, walk_record_value_t<Target>(e, x->a), b->ty);
        if (ast_type_kind(c, b->ty) == cc::AstTypeKind::Union)
            l.may_alias = 1;
        codegen_lvalue_advance(&l, f->off / 8);
        if (f->bitfield) {
            l.is_bitfield = 1;
            l.bit_offset = static_cast<uint16_t>(f->off % 8);
            l.width = f->width;
            l.is_signed = codegen_type_is_signed(c, f->ty);
            l.record_offset = l.offset - static_cast<int64_t>(f->off / 8);
            l.record_size = c->types.tags[x->b].size;
        }
        return l;
    }
    case cc::AstNodeKind::Index: {
        cc::AstQualifiedType pt = ast_node(c, x->a)->ty,
                             et = ast_type(c, pt)->base;
        auto es = static_cast<int64_t>(codegen_type_size(c, et));
        CodegenValue p = walk_value_emit_t<Target>(e, x->a),
                     i = walk_value_emit_t<Target>(e, x->b);

        if (x->aux == 1) {
            if (i.kind == CodegenValueConstant) {
                l = walk_lvalue_from_value_t<Target>(e, p, et);
                l.offset += static_cast<int64_t>(i.integer / 8);
                l.is_bitfield = 1, l.width = 1,
                l.bit_offset = static_cast<uint16_t>(i.integer & 7);
                return l;
            }
            int ri = walk_value_to_register_t<Target>(e, &i),
                rb = Target::op_treg(e);
            Target::op_mov(e, rb, ri);
            CodegenValue bit =
                Target::op_bin(e, lex::LexTokenAmpersand, 8, false,
                               walk_value_from_register_t<Target>(rb),
                               codegen_value_constant(7));
            CodegenLvalue bs = {.kind = CodegenLvalueFrame,
                                .align = 8,
                                .offset =
                                    walk_slot_temporary_t<Target>(e, 8, 8)};
            Target::op_store(e, bit.register_number, &bs, 8);
            Target::op_tfree(e, bit.register_number);
            i = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false,
                               walk_value_from_register_t<Target>(ri),
                               codegen_value_constant(3));
            l = walk_lvalue_from_value_t<Target>(
                e, Target::op_bin(e, lex::LexTokenPlus, 8, false, p, i), et);
            l.is_bitfield = 1, l.width = 1, l.dynamic_bit_slot = bs.offset;
            return l;
        }

        if (codegen_type_is_pointer_to_vla(c, pt))
            return walk_lvalue_from_value_t<Target>(
                e,
                walk_pointer_add_vla_t<Target>(e, p, i, ast_node(c, x->b)->ty,
                                               pt, false),
                et);
        if (i.kind == CodegenValueConstant && p.kind == CodegenValueAddress) {
            l.kind = CodegenLvalueSymbol;
            l.reference = p.reference;
            l.offset = static_cast<int64_t>(p.integer + i.integer * es);
            l.align = codegen_type_alignment(c, et);
            return l;
        }
        if (i.kind == CodegenValueConstant && i.integer * es >= INT32_MIN &&
            i.integer * es <= INT32_MAX) {
            l = walk_lvalue_from_value_t<Target>(e, p, et);
            l.offset += static_cast<int64_t>(i.integer * es);
            return l;
        }
        /* p + i * es: i extended to 64 bits as its type, then scaled */
        {
            cc::AstQualifiedType it = ast_node(c, x->b)->ty;
            int ri = walk_value_to_register_t<Target>(e, &i);

            if (walk_type_size_t<Target>(c, it) < 8)
                Target::op_ext(e, ri, walk_type_size_t<Target>(c, it),
                               walk_type_is_signed_t<Target>(c, it));
            p = Target::op_bin(
                e, lex::LexTokenPlus, 8, false, p,
                Target::op_bin(e, lex::LexTokenStar, 8, false,
                               walk_value_from_register_t<Target>(ri),
                               codegen_value_constant(es)));
            return walk_lvalue_from_value_t<Target>(e, p, et);
        }
    }
    case cc::AstNodeKind::Cast:
        if (x->cast_kind() == cc::AstCastKind::Nop)
            return walk_lvalue_emit_t<Target>(e, x->a);
        if (x->cast_kind() == cc::AstCastKind::BitCast &&
            walk_type_is_in_memory_t<Target>(e, x->ty))
            return walk_lvalue_from_value_t<Target>(
                e, walk_value_emit_t<Target>(e, n), x->ty);
        break;
    case cc::AstNodeKind::Comma: {
        CodegenValue v = walk_value_emit_t<Target>(e, x->a);

        walk_value_free_t<Target>(e, &v);
        return walk_lvalue_emit_t<Target>(e, x->b);
    }
    case cc::AstNodeKind::PreIncrement:
    case cc::AstNodeKind::PreDecrement:
        /* ++x, --x as an lvalue (C++: f(--it) with a reference parameter): x, after the update */
        if (!walk_type_is_in_memory_t<Target>(e, ast_node(c, x->a)->ty) &&
            !(ast_type(c, ast_node(c, x->a)->ty)->flags &
              cc::AstTypeFlagAtomic)) {
            CodegenLvalue kl{};
            CodegenValue v{};

            memset(&kl, 0, sizeof kl);
            kl.offset = INT64_MIN; /* (not kept: left so) */
            v = walk_increment_emit_kept_t<Target>(e, n, &kl);
            if (kl.offset != INT64_MIN)
                return kl;
            walk_value_free_t<Target>(e, &v);
            walk_unsupported_fail(e, n, "this lvalue");
        }
        break;
    case cc::AstNodeKind::CompoundLiteral: {
        /* (T){ ... }: an unnamed object (b), initialized where it is reached */
        uint32_t s = x->b;

        l.kind = CodegenLvalueFrame;
        l.offset = walk_local_slot_t<Target>(e, s);
        l.align = codegen_symbol_alignment(c, s);
        walk_initializer_emit_t<Target>(e, &l, c->syms[s].ty, x->a);
        return l;
    }
    default:
        if (codegen_type_is_record(c, x->ty))
            return walk_lvalue_from_value_t<Target>(
                e, walk_value_emit_t<Target>(e, n),
                x->ty); /* a call, ?:, ({ }) ...: the address it gives */
        break;
    }
    walk_unsupported_fail(e, n, "this lvalue");
}

/* ---------------- bit-fields ---------------- */

template <class Target>
static int64_t walk_integer_floor_divide_t(int64_t a, int64_t b)
{
    if (a >= 0) {
        return a / b;
    }
    return -((-a + b - 1) / b);
}

/* the unit a bit-field is accessed in: its type's size, aligned, or wider
   for one that crosses it (packed); its offset and the field's bit in it */
template <class Target>
static void walk_bitfield_unit_find_t(CodegenContext *e, const CodegenLvalue *l,
                                      cc::AstQualifiedType t, int64_t *uoff,
                                      int *us, int *pos)
{
    int64_t bit = l->offset * 8 + l->bit_offset;
    int s = walk_type_size_t<Target>(e->compile_context, t);

    for (s = s < 1 ? 1 : s; s <= 8; s *= 2) {
        int64_t ub = walk_integer_floor_divide_t<Target>(bit, s * 8);
        int p = static_cast<int>(bit - ub * s * 8);

        /* (a unit past the record's end, a packed record's last field: the bytes it has) */
        if (l->record_size &&
            (ub * s < l->record_offset ||
             ub * s + s >
                 l->record_offset + static_cast<int64_t>(l->record_size)))
            continue;
        if (p + l->width <= s * 8) {
            *uoff = ub * s, *us = s, *pos = p;
            return;
        }
    }
    /* Packed fields can span two machine words. Access only their actual
	   bytes, avoiding an over-read beyond the containing packed object. */
    *uoff = walk_integer_floor_divide_t<Target>(bit, 8), *us = 0,
    *pos = static_cast<int>(bit - *uoff * 8);
}

/* The largest machine load/store contained in the remaining field bytes. */
template <class Target>
static int walk_bitfield_piece_size_t(int pos, int width)
{
    int bytes = (pos + width + 7) / 8;

    if (bytes >= 8) {
        return 8;
    }
    if (bytes >= 4) {
        return 4;
    }
    if (bytes >= 2) {
        return 2;
    }
    return 1;
}

template <class Target>
static CodegenValue walk_bitfield_split_load_t(CodegenContext *e,
                                               CodegenLvalue u, int pos,
                                               int width)
{
    CodegenValue out = codegen_value_constant(0);
    int done = 0;

    while (width) {
        int size = walk_bitfield_piece_size_t<Target>(pos, width);
        int bits = size * 8 - pos;
        CodegenValue v = {.kind = CodegenValueRegister,
                          .register_number =
                              static_cast<uint8_t>(Target::op_treg(e))};

        common::keep_min(bits, width);
        Target::op_load(e, v.register_number, &u, size, false);
        if (pos)
            v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false, v,
                               codegen_value_constant(pos));
        if (bits < 64)
            v = Target::op_bin(
                e, lex::LexTokenAmpersand, 8, false, v,
                codegen_value_constant((static_cast<uint64_t>(1) << bits) - 1));
        if (done)
            v = Target::op_bin(e, lex::LexTokenLessLess, 8, false, v,
                               codegen_value_constant(done));
        out = done ? Target::op_bin(e, lex::LexTokenPipe, 8, false, out, v) : v;
        done += bits, width -= bits, pos = 0, u.offset += size;
    }
    return out;
}

template <class Target>
static void walk_bitfield_split_store_t(CodegenContext *e, CodegenLvalue u,
                                        int pos, int width, int rv)
{
    int done = 0;

    while (width) {
        int size = walk_bitfield_piece_size_t<Target>(pos, width);
        int bits = size * 8 - pos;
        CodegenValue v = {.kind = CodegenValueRegister,
                          .register_number =
                              static_cast<uint8_t>(Target::op_treg(e))};

        common::keep_min(bits, width);
        uint64_t mask =
            (bits == 64 ? UINT64_MAX : (static_cast<uint64_t>(1) << bits) - 1)
            << pos;

        Target::op_mov(e, v.register_number, rv);
        if (done)
            v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false, v,
                               codegen_value_constant(done));
        if (pos)
            v = Target::op_bin(e, lex::LexTokenLessLess, 8, false, v,
                               codegen_value_constant(pos));
        if (bits < size * 8) {
            CodegenValue old = {.kind = CodegenValueRegister,
                                .register_number =
                                    static_cast<uint8_t>(Target::op_treg(e))};

            Target::op_load(e, old.register_number, &u, size, false);
            old = Target::op_bin(e, lex::LexTokenAmpersand, 8, false, old,
                                 codegen_value_constant(static_cast<I128>(
                                     static_cast<int64_t>(~mask))));
            v = Target::op_bin(e, lex::LexTokenAmpersand, 8, false, v,
                               codegen_value_constant(static_cast<I128>(
                                   static_cast<int64_t>(mask))));
            v = Target::op_bin(e, lex::LexTokenPipe, 8, false, v, old);
        }
        Target::op_store(e, v.register_number, &u, size);
        Target::op_tfree(e, v.register_number);
        done += bits, width -= bits, pos = 0, u.offset += size;
    }
}

/* Wide integer values are held in 16-byte temporaries on x86. Extract
   each word independently so no host shift or machine shift reaches 64. */
template <class Target>
static CodegenValue walk_bitfield_wide_load_t(CodegenContext *e,
                                              const CodegenLvalue *l)
{
    CodegenLvalue src = *l;
    src.is_bitfield = 0; /* (the pieces are whole loads and stores) */
    CodegenLvalue dst = {.kind = CodegenLvalueFrame,
                         .align = 16,
                         .offset = walk_slot_temporary_t<Target>(e, 16, 16)};
    int low = 0;
    if (l->width < 64) {
        low = static_cast<int>(l->width);
    } else {
        low = 64;
    }
    CodegenValue lo = walk_bitfield_split_load_t<Target>(e, src, l->bit_offset,
                                                         low),
                 hi{};
    if (l->is_signed && low < 64) {
        lo = Target::op_bin(e, lex::LexTokenLessLess, 8, false, lo,
                            codegen_value_constant(64 - low));
        lo = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, true, lo,
                            codegen_value_constant(64 - low));
    }
    Target::op_store(e, lo.register_number, &dst, 8);
    if (l->width > 64) {
        walk_value_free_t<Target>(e, &lo);
        codegen_lvalue_advance(&src, 8);
        hi = walk_bitfield_split_load_t<Target>(e, src, l->bit_offset,
                                                l->width - 64);
        if (l->is_signed && l->width < 128) {
            hi = Target::op_bin(e, lex::LexTokenLessLess, 8, false, hi,
                                codegen_value_constant(128 - l->width));
            hi = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, true, hi,
                                codegen_value_constant(128 - l->width));
        }
    } else if (l->is_signed) {
        hi = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, true, lo,
                            codegen_value_constant(63));
    } else {
        walk_value_free_t<Target>(e, &lo);
        hi = codegen_value_constant(0);
        Target::op_toreg(e, &hi);
    }
    codegen_lvalue_advance(&dst, 8);
    Target::op_store(e, hi.register_number, &dst, 8);
    walk_value_free_t<Target>(e, &hi);
    dst.offset -= 8;
    return walk_value_from_register_t<Target>(Target::op_laddr(e, &dst));
}

/* Extract only bytes belonging to the field, then extend its actual field
 * width to the declared BitInt storage. Packed neighbours remain untouched. */
template <class Target>
static CodegenValue walk_bitfield_big_load_t(CodegenContext *e,
                                             const CodegenLvalue *l,
                                             cc::AstQualifiedType t)
{
    CodegenLvalue src = *l;
    src.is_bitfield = 0; /* (the pieces are whole loads and stores) */
    CodegenLvalue dst = {.kind = CodegenLvalueFrame,
                         .align = 8,
                         .offset = walk_slot_temporary_t<Target>(
                             e, codegen_type_size(e->compile_context, t), 8)};
    CodegenLvalue out = dst;
    CodegenValue v = codegen_value_constant(0);
    unsigned n =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t)) / 8;
    for (unsigned i = 0; i < n; i++, codegen_lvalue_advance(&out, 8)) {
        if (i * 64 < l->width) {
            unsigned bits = l->width - i * 64;
            bits = std::min<unsigned int>(bits, 64);
            walk_value_free_t<Target>(e, &v);
            v = walk_bitfield_split_load_t<Target>(e, src, l->bit_offset,
                                                   static_cast<int>(bits));
            if (l->is_signed && bits < 64) {
                v = Target::op_bin(e, lex::LexTokenLessLess, 8, false, v,
                                   codegen_value_constant(64 - bits));
                v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, true, v,
                                   codegen_value_constant(64 - bits));
            }
            codegen_lvalue_advance(&src, 8);
        } else if ((i - 1) * 64 < l->width) {
            if (l->is_signed)
                v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, true, v,
                                   codegen_value_constant(63));
            else {
                walk_value_free_t<Target>(e, &v);
                v = codegen_value_constant(0);
            }
        }
        int r = walk_value_to_register_t<Target>(e, &v);
        Target::op_store(e, r, &out, 8);
    }
    walk_value_free_t<Target>(e, &v);
    return walk_value_from_register_t<Target>(Target::op_laddr(e, &dst));
}

template <class Target>
static void walk_bitfield_wide_store_t(CodegenContext *e,
                                       const CodegenLvalue *l, int address)
{
    CodegenLvalue src = {.kind = CodegenLvalueRegister,
                         .register_number = static_cast<uint8_t>(address)},
                  dst = *l;
    dst.is_bitfield = 0; /* (the pieces are whole loads and stores) */
    int part = Target::op_treg(e);
    for (unsigned done = 0; done < l->width; done += 64) {
        unsigned bits = l->width - done;
        bits = std::min<unsigned int>(bits, 64);
        /* (the value's word: not the volatile object) */
        const auto depth = std::exchange(e->volatile_untag_depth, 0);
        Target::op_load(e, part, &src, 8, false);
        e->volatile_untag_depth = depth;
        walk_bitfield_split_store_t<Target>(e, dst, l->bit_offset,
                                            static_cast<int>(bits), part);
        codegen_lvalue_advance(&src, 8), codegen_lvalue_advance(&dst, 8);
    }
    Target::op_tfree(e, part);
}

/* the field's bits at bit pos of v, extended as its type; v is consumed */
template <class Target>
static CodegenValue walk_bitfield_extract_t(CodegenContext *e,
                                            const CodegenLvalue *l,
                                            CodegenValue v, int pos)
{
    const int w = l->width;

    if (l->is_signed) {
        if (64 - pos - w)
            v = Target::op_bin(e, lex::LexTokenLessLess, 8, false, v,
                               codegen_value_constant(64 - pos - w));
        if (64 - w)
            v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, true, v,
                               codegen_value_constant(64 - w));
        return v;
    }
    if (pos)
        v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false, v,
                           codegen_value_constant(pos));
    if (w < 64)
        v = Target::op_bin(e, lex::LexTokenAmpersand, 8, false, v,
                           codegen_value_constant(static_cast<I128>(
                               (static_cast<uint64_t>(1) << w) - 1)));
    return v;
}

/* a bit-field's value in a new register (l stays) */
template <class Target>
static CodegenValue walk_bitfield_load_t(CodegenContext *e,
                                         const CodegenLvalue *l,
                                         cc::AstQualifiedType t)
{
    if (codegen_type_is_bitint_big(e->compile_context, t))
        return walk_bitfield_big_load_t<Target>(e, l, t);
    if (walk_type_is_wide_t<Target>(e->compile_context, t))
        return walk_bitfield_wide_load_t<Target>(e, l);
    CodegenLvalue u = *l;
    int us = 0, pos = 0, w = l->width;
    int64_t uo = 0;
    CodegenValue v{};

    if (l->dynamic_bit_slot) {
        CodegenLvalue bs = {.kind = CodegenLvalueFrame,
                            .align = 8,
                            .offset = l->dynamic_bit_slot};
        CodegenValue bit =
            walk_value_from_register_t<Target>(Target::op_treg(e));
        CodegenLvalue byte = *l; /* (the byte holding the bit, whole) */
        byte.is_bitfield = 0;
        v = walk_value_from_register_t<Target>(Target::op_treg(e));
        Target::op_load(e, v.register_number, &byte, 1, false);
        Target::op_load(e, bit.register_number, &bs, 8, false);
        v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false, v, bit);
        return Target::op_bin(e, lex::LexTokenAmpersand, 8, false, v,
                              codegen_value_constant(1));
    }

    walk_bitfield_unit_find_t<Target>(e, l, t, &uo, &us, &pos);
    u.is_bitfield = 0, u.offset = uo;
    if (!us) {
        v = walk_bitfield_split_load_t<Target>(e, u, pos, w);
        pos = 0;
    } else {
        v = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                        .register_number = (uint8_t)Target::op_treg(e));
        Target::op_load(e, v.register_number, &u, us, false);
    }
    return walk_bitfield_extract_t<Target>(e, l, v, pos);
}

/* the field's value once r was stored to it, r's low bits; r is consumed */
template <class Target>
static CodegenValue walk_bitfield_stored_value_t(CodegenContext *e,
                                                 const CodegenLvalue *l,
                                                 cc::AstQualifiedType t, int r)
{
    if (l->dynamic_bit_slot ||
        walk_type_is_wide_t<Target>(e->compile_context, t) ||
        codegen_type_is_bitint_big(e->compile_context, t)) {
        Target::op_tfree(e, r);
        return walk_bitfield_load_t<Target>(e, l, t);
    }
    return walk_bitfield_extract_t<Target>(
        e, l, walk_value_from_register_t<Target>(r), 0);
}

/* the low bits of rv into the bit-field (rv stays) */
template <class Target>
static void walk_bitfield_store_t(CodegenContext *e, const CodegenLvalue *l,
                                  cc::AstQualifiedType t, int rv)
{
    if (walk_type_is_wide_t<Target>(e->compile_context, t) ||
        codegen_type_is_bitint_big(e->compile_context, t)) {
        walk_bitfield_wide_store_t<Target>(e, l, rv);
        return;
    }
    CodegenLvalue u = *l;
    int us = 0, pos = 0, w = l->width;
    int64_t uo = 0;
    uint64_t m = 0;
    CodegenValue old{}, nv{};

    if (l->dynamic_bit_slot) {
        CodegenLvalue bs = {.kind = CodegenLvalueFrame,
                            .align = 8,
                            .offset = l->dynamic_bit_slot};
        CodegenValue bit =
            walk_value_from_register_t<Target>(Target::op_treg(e));
        Target::op_load(e, bit.register_number, &bs, 8, false);
        CodegenValue mask = Target::op_bin(e, lex::LexTokenLessLess, 8, false,
                                           codegen_value_constant(1), bit);
        int rm = Target::op_treg(e);
        Target::op_mov(e, rm, mask.register_number);
        CodegenLvalue byte = *l; /* (the byte holding the bit, whole) */
        byte.is_bitfield = 0;
        old = walk_value_from_register_t<Target>(Target::op_treg(e));
        Target::op_load(e, old.register_number, &byte, 1, false);
        old = Target::op_bin(e, lex::LexTokenAmpersand, 8, false, old,
                             Target::op_bin(e, lex::LexTokenCaret, 8, false,
                                            mask, codegen_value_constant(-1)));
        nv = walk_value_from_register_t<Target>(Target::op_treg(e));
        Target::op_mov(e, nv.register_number, rv);
        nv = Target::op_bin(e, lex::LexTokenMinus, 8, false,
                            codegen_value_constant(0), nv);
        nv = Target::op_bin(e, lex::LexTokenAmpersand, 8, false, nv,
                            walk_value_from_register_t<Target>(rm));
        old = Target::op_bin(e, lex::LexTokenPipe, 8, false, old, nv);
        Target::op_store(e, old.register_number, &byte, 1);
        Target::op_tfree(e, old.register_number);
        return;
    }

    walk_bitfield_unit_find_t<Target>(e, l, t, &uo, &us, &pos);
    u.is_bitfield = 0, u.offset = uo;
    if (!us) {
        walk_bitfield_split_store_t<Target>(e, u, pos, w, rv);
        return;
    }
    m = (w >= 64 ? ~static_cast<uint64_t>(0)
                 : ((static_cast<uint64_t>(1) << w) - 1))
        << pos;
    if (us < 8)
        m &= (static_cast<uint64_t>(1) << (us * 8)) - 1;
    old = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                      .register_number = (uint8_t)Target::op_treg(e));
    Target::op_load(e, old.register_number, &u, us, false);
    old = Target::op_bin(
        e, lex::LexTokenAmpersand, 8, false, old,
        codegen_value_constant(static_cast<I128>(static_cast<int64_t>(~m))));
    nv = VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                     .register_number = (uint8_t)Target::op_treg(e));
    Target::op_mov(e, nv.register_number, rv);
    if (pos)
        nv = Target::op_bin(e, lex::LexTokenLessLess, 8, false, nv,
                            codegen_value_constant(pos));
    nv = Target::op_bin(
        e, lex::LexTokenAmpersand, 8, false, nv,
        codegen_value_constant(static_cast<I128>(static_cast<int64_t>(m))));
    old = Target::op_bin(e, lex::LexTokenPipe, 8, false, old, nv);
    Target::op_store(e, old.register_number, &u, us);
    Target::op_tfree(e, old.register_number);
}

/* r stored to l as type t (a bit-field or not); r stays */
/* ---------------- type-based aliasing ---------------- */

/* the alias class of an access of type t (C11 6.5p7, as clang's TBAA for C): signed and
 * unsigned variants share one, an enum is its underlying type, all pointers are one class;
 * character types, records, unions, vectors, atomics and what is not listed alias
 * everything.  C++ has the same tags: -flto takes functions of one into the other */
static gen::AliasTag walk_type_alias_class(cc::Unit *c, cc::AstQualifiedType t)
{
    for (int hop = 0; hop < 8; hop++) {
        const cc::Ctype *y = ast_type(c, t);

        if (y->flags & cc::AstTypeFlagAtomic)
            return gen::AliasTag::Anything;
        switch (y->kind) {
        case cc::AstTypeKind::Bool:
            return gen::AliasTag::Bool;
        case cc::AstTypeKind::Short:
        case cc::AstTypeKind::UnsignedShort:
            return gen::AliasTag::Short;
        case cc::AstTypeKind::Int:
        case cc::AstTypeKind::UnsignedInt:
            return gen::AliasTag::Int;
        case cc::AstTypeKind::Long:
        case cc::AstTypeKind::UnsignedLong:
            return gen::AliasTag::Long;
        case cc::AstTypeKind::LongLong:
        case cc::AstTypeKind::UnsignedLongLong:
            return gen::AliasTag::LongLong;
        case cc::AstTypeKind::Int128:
        case cc::AstTypeKind::Uint128:
            return gen::AliasTag::Int128;
        case cc::AstTypeKind::Bfloat16:
            return gen::AliasTag::Bfloat16;
        case cc::AstTypeKind::Float16:
            return gen::AliasTag::Float16;
        case cc::AstTypeKind::Float:
            return gen::AliasTag::Float;
        case cc::AstTypeKind::Double:
            return gen::AliasTag::Double;
        case cc::AstTypeKind::LongDouble:
            return gen::AliasTag::LongDouble;
        case cc::AstTypeKind::Float128:
            return gen::AliasTag::Float128;
        case cc::AstTypeKind::Pointer:
            return gen::AliasTag::Pointer;
        case cc::AstTypeKind::Enum:
            if (!y->base)
                return gen::AliasTag::Anything;
            t = y->base;
            continue;
        default:
            return gen::AliasTag::Anything;
        }
    }
    return gen::AliasTag::Anything;
}

/* the alias class a load or store of l as type t carries: 0 without -fstrict-aliasing,
 * volatile, through a union member, in a TU with a may_alias attribute (the type does not keep
 * it) and in C++'s lowered AST (whose accesses need not be of the declared types) */
static uint32_t walk_alias_class(CodegenContext *e, const CodegenLvalue *l,
                                 cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;

    if (!e->unit->options->optimize.strict_aliasing || l->may_alias ||
        c->may_alias_count || c->from_ast_builder || e->volatile_untag_depth ||
        (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile))
        return 0; /* (VIR's verifier, M2: a volatile access has no tag) */
    return static_cast<uint32_t>(walk_type_alias_class(c, t));
}

/* expression n's object is (part of) a union member: an index into a member array */
static bool walk_reaches_union_member(cc::Unit *c, uint32_t n)
{
    for (int hop = 0; hop < 64; hop++) {
        const cc::Node *x = ast_node(c, n);

        if (x->op == cc::AstNodeKind::Member) {
            if (ast_type_kind(c, ast_node(c, x->a)->ty) ==
                cc::AstTypeKind::Union)
                return true;
        } else if (x->op == cc::AstNodeKind::Cast) {
            if (x->cast_kind() != cc::AstCastKind::ArrayDecay &&
                x->cast_kind() != cc::AstCastKind::Nop)
                return false;
        } else if (x->op != cc::AstNodeKind::Index)
            return false;
        n = x->a;
    }
    return true;
}

/* for the scope of one typed load or store: its alias class (e->access_alias_class) */
class WalkAliasAccess
{
  public:
    WalkAliasAccess(CodegenContext *e, const CodegenLvalue *l,
                    cc::AstQualifiedType t)
        : context(e), saved(e->access_alias_class),
          saved_pointer(e->access_is_pointer),
          saved_boolean(e->access_is_boolean)
    {
        e->access_alias_class = walk_alias_class(e, l, t);
        e->access_is_pointer =
            ast_type_kind(e->compile_context, t) == cc::AstTypeKind::Pointer;
        e->access_is_boolean =
            ast_type_kind(e->compile_context, t) == cc::AstTypeKind::Bool;
    }
    ~WalkAliasAccess()
    {
        context->access_alias_class = saved;
        context->access_is_pointer = saved_pointer;
        context->access_is_boolean = saved_boolean;
    }
    WalkAliasAccess(const WalkAliasAccess &) = delete;
    WalkAliasAccess &operator=(const WalkAliasAccess &) = delete;

  private:
    CodegenContext *context;
    uint32_t saved;
    bool saved_pointer;
    bool saved_boolean;
};

template <class Target>
static void walk_lvalue_store_register_t(CodegenContext *e,
                                         const CodegenLvalue *l,
                                         cc::AstQualifiedType t, int r)
{
    int vol = (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) != 0;

    e->volatile_untag_depth += vol;
    if (l->is_bitfield)
        walk_bitfield_store_t<Target>(e, l, t, r);
    else {
        codegen::WalkAliasAccess alias(e, l, t);

        Target::op_store(e, r, l,
                         walk_type_size_t<Target>(e->compile_context, t));
    }
    e->volatile_untag_depth -= vol;
}

template <class Target>
void walk_bitfield_initialize_t(CodegenContext *e, const CodegenLvalue *l,
                                cc::AstQualifiedType t, uint32_t init,
                                bool is_volatile)
{
    CodegenValue v = walk_value_emit_t<Target>(e, init);
    int r = walk_value_to_register_t<Target>(e, &v);

    e->volatile_untag_depth += is_volatile;
    walk_bitfield_store_t<Target>(e, l, t, r);
    e->volatile_untag_depth -= is_volatile;
    Target::op_tfree(e, r);
}

/* Atomic records travel as immutable snapshots, never as their shared address. */
template <class Target>
static int walk_atomic_record_size_t(CodegenContext *e, cc::AstQualifiedType t)
{
    uint64_t size = codegen_type_size(e->compile_context, t);

    if (size != 1 && size != 2 && size != 4 && size != 8)
        codegen_fatal_report(
            e, e->current_location,
            "x86-64: atomic aggregate size %llu is not supported yet",
            static_cast<unsigned long long>(size));
    return static_cast<int>(size);
}

/* whether a value of type t, held in memory, is computed with where its address is known: a
   vector, a wide integer, a long double or a complex, but not a record or an array */
static bool walk_value_is_computed(cc::Unit *c, cc::AstQualifiedType t)
{
    if (codegen_type_is_record(c, t))
        return (c->types.tags[ast_type(c, t)->aux].flags &
                cc::AstRecordFlagComplex) != 0;
    return !codegen_type_is_array(c, t) && !codegen_type_is_function(c, t);
}

/* the address of a temporary with the value at l, which is volatile, read once
   (walk_value_is_computed: a record is read by who copies it) */
template <class Target>
static CodegenValue walk_volatile_value_load_t(CodegenContext *e,
                                               const CodegenLvalue *l,
                                               cc::AstQualifiedType t)
{
    const uint64_t size = codegen_type_size(e->compile_context, t);
    const uint32_t align = codegen_type_alignment(e->compile_context, t);
    CodegenLvalue copy = {.kind = CodegenLvalueFrame,
                          .align = align,
                          .offset =
                              walk_slot_temporary_t<Target>(e, size, align)};
    int from = Target::op_laddr(e, l), to = Target::op_laddr(e, &copy);
    WalkVolatileCopy source(e, true, false);

    Target::op_copy(e, to, from, size);
    Target::op_tfree(e, from);
    return walk_value_from_register_t<Target>(to);
}

/* (a volatile access: e->novtag, so the lowering keeps it as it is) */
template <class Target>
static CodegenValue walk_lvalue_load_t(CodegenContext *e,
                                       const CodegenLvalue *l,
                                       cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    int r = 0,
        vol = (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) != 0;

    /* GNU void lvalues evaluate their address, but have no value to load,
	   including when qualified volatile. */
    if (ast_type_kind(c, t) == cc::AstTypeKind::Void) {
        walk_lvalue_free_t<Target>(e, l);
        return codegen_value_constant(0);
    }
    if (codegen_type_is_record(c, t) &&
        (ast_type(c, t)->flags & cc::AstTypeFlagAtomic)) {
        int size = walk_atomic_record_size_t<Target>(e, t);
        CodegenLvalue tmp = {
            .kind = CodegenLvalueFrame,
            .align = static_cast<uint32_t>(size),
            .offset = walk_slot_temporary_t<Target>(
                e, static_cast<uint64_t>(size), static_cast<uint32_t>(size))};
        int rp = Target::op_laddr(e, l);
        int value = Target::op_atomic(e, WalkAtomicLoad, size, rp, -1, -1);

        Target::op_tfree(e, rp);
        Target::op_store(e, value, &tmp, size);
        Target::op_tfree(e, value);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &tmp));
    }
    /* A read of an _Atomic scalar is an atomic load, then a load of its snapshot as the
       type: as an ordinary load it would be hoisted out of the loop that waits on it. */
    CodegenLvalue snapshot = {};
    uint64_t width = 0;

    if ((ast_type(c, t)->flags & cc::AstTypeFlagAtomic) && !l->is_bitfield) {
        width = codegen_type_size(c, t);
        if (l->align && l->align < width) {
            vol =
                1; /* packed: no atomic access of an odd address (arm64 faults) */
        } else if (width == 1 || width == 2 || width == 4 || width == 8) {
            auto size = static_cast<int>(width);

            snapshot = {.kind = CodegenLvalueFrame,
                        .align = static_cast<uint32_t>(size),
                        .offset = walk_slot_temporary_t<Target>(
                            e, width, static_cast<uint32_t>(size))};
            int rp = Target::op_laddr(e, l);
            int value = Target::op_atomic(e, WalkAtomicLoad, size, rp, -1, -1);

            Target::op_tfree(e, rp);
            Target::op_store(e, value, &snapshot, size);
            Target::op_tfree(e, value);
            walk_lvalue_free_t<Target>(e, l);
            l = &snapshot;
            vol = 0;
        }
    }
    if (l->is_bitfield) {
        e->volatile_untag_depth += vol;
        CodegenValue v = walk_bitfield_load_t<Target>(e, l, t);

        e->volatile_untag_depth -= vol;
        walk_lvalue_free_t<Target>(e, l);
        return v;
    }
    if (codegen_type_is_function(c, t) ||
        walk_type_is_in_memory_t<Target>(e, t)) {
        if (vol && walk_value_is_computed(c, t))
            return walk_volatile_value_load_t<Target>(e, l, t);
        /* the object itself: its address (arrays and functions decay; records, x87 long double) */
        const auto align_log2 = static_cast<uint8_t>(
            std::countr_zero(std::max<uint32_t>(l->align, 1)));
        if (l->kind == CodegenLvalueSymbol)
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueAddress,
                               .align_log2 = align_log2,
                               .reference = l->reference, .integer = l->offset);
        CodegenValue object =
            walk_value_from_register_t<Target>(Target::op_laddr(e, l));
        object.align_log2 = align_log2;
        return object;
    }
    if (codegen_type_is_float(c, t)) {
        r = Target::op_ftreg(e);
        e->volatile_untag_depth += vol;
        {
            codegen::WalkAliasAccess alias(e, l, t);

            Target::op_load(e, r, l, walk_type_size_t<Target>(c, t), false);
        }
        e->volatile_untag_depth -= vol;
        walk_lvalue_free_t<Target>(e, l);
        return walk_value_from_register_t<Target>(r);
    }
    if (l->kind == CodegenLvalueRegister) {
        r = static_cast<int>(l->register_number);
    } else {
        r = Target::op_treg(e);
    }
    e->volatile_untag_depth += vol;
    {
        codegen::WalkAliasAccess alias(e, l, t);

        Target::op_load(e, r, l, walk_type_size_t<Target>(c, t),
                        walk_type_is_signed_t<Target>(c, t));
    }
    e->volatile_untag_depth -= vol;
    return walk_value_from_register_t<Target>(r);
}

/* v stored to l as type t; v is consumed, l is not */
template <class Target>
void walk_lvalue_store_t(CodegenContext *e, const CodegenLvalue *l,
                         cc::AstQualifiedType t, CodegenValue *v)
{
    int r = walk_value_to_register_t<Target>(e, v),
        vol = (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) != 0;

    e->volatile_untag_depth += vol;
    {
        codegen::WalkAliasAccess alias(e, l, t);

        Target::op_store(e, r, l,
                         walk_type_size_t<Target>(e->compile_context, t));
    }
    e->volatile_untag_depth -= vol;
    Target::op_tfree(e, r);
}

/* ---------------- conversions ---------------- */

/* v (of type from) as type to */
template <class Target>
CodegenValue walk_value_convert_t(CodegenContext *e, CodegenValue v,
                                  cc::AstQualifiedType from,
                                  cc::AstQualifiedType to)
{
    cc::Unit *c = e->compile_context;
    int fs = walk_type_size_t<Target>(c, from),
        ts = walk_type_size_t<Target>(c, to);

    if (codegen_type_is_bitint_big(c, from) ||
        codegen_type_is_bitint_big(c, to))
        return Target::op_bigcvt(e, v, from, to);

    if (ast_type_kind(c, to) == cc::AstTypeKind::Void) {
        walk_value_free_t<Target>(e, &v);
        return codegen_value_constant(0);
    }
    if (walk_type_is_wide_t<Target>(c, from) ||
        walk_type_is_wide_t<Target>(c, to)) {
        if (walk_type_is_wide_t<Target>(c, from) &&
            walk_type_is_wide_t<Target>(c, to))
            return v;
        return Target::op_wcvt(e, v, from, to);
    }
    if (codegen_type_is_float(c, from) || codegen_type_is_float(c, to)) {
        if (ast_type_kind(c, from) == ast_type_kind(c, to))
            return v;
        return Target::op_cvt(e, v, from, to);
    }
    if (ast_type_kind(c, to) == cc::AstTypeKind::Bool) {
        if (v.kind == CodegenValueConstant)
            return codegen_value_constant(v.integer != 0);
        if (v.kind == CodegenValueAddress &&
            !walk_symbol_address_may_be_zero_t<Target>(c, v))
            return codegen_value_constant(1);
        return Target::op_cmp(e, lex::LexTokenExclamationEqual, fs > 4 ? 8 : 4,
                              false, v, codegen_value_constant(0));
    }
    if (v.kind == CodegenValueConstant)
        return walk_value_constant_t<Target>(c, v.integer, to);
    if (v.kind == CodegenValueAddress)
        return v;
    if (ts > fs && fs < 8)
        Target::op_ext(e, v.register_number, fs,
                       walk_type_is_signed_t<Target>(c, from));
    else if (ts < fs && ts < 4)
        Target::op_ext(
            e, v.register_number, ts,
            walk_type_is_signed_t<Target>(
                c, to)); /* narrowed: keep the register extended as its type */
    return v;
}

/* whether expression n, whose value is passed by its address, is or may be a volatile
   object: its bytes are still to be read, by whoever copies them (those of a value that is
   computed with are read where it is loaded) */
bool walk_volatile_object(cc::Unit *c, uint32_t n)
{
    for (;;) {
        const cc::Node *x = ast_node(c, n);

        if (x->flags & cc::AstNodeFlagLvalue)
            return (cc::ast_type_qualifiers(x->ty) &
                    cc::AstQualifierVolatile) &&
                   !walk_value_is_computed(c, x->ty);
        switch (x->op) {
        case cc::AstNodeKind::Cast: /* (GNU: a record cast to its own type) */
            if (!codegen_type_is_record(c, x->ty))
                return false;
            n = x->a;
            break;
        case cc::AstNodeKind::Comma:
            n = x->b;
            break;
        case cc::AstNodeKind::Conditional:
            if (!x->b)
                return false;
            if (walk_volatile_object(c, x->b))
                return true;
            n = x->c;
            break;
        case cc::AstNodeKind::StatementExpression: {
            const cc::Node *block = ast_node(c, x->a);
            if (!block->c)
                return false;
            const cc::Node *last =
                ast_node(c, c->lists[block->b + block->c - 1]);
            if (last->op != cc::AstNodeKind::Expression || !last->a)
                return false;
            n = last->a;
            break;
        }
        default:
            return false;
        }
    }
}

/* the value of expression n; a volatile object that is one, passed by its address, is
   read into a temporary here, for a use that does not copy it */
template <class Target>
static CodegenValue walk_record_value_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType t = cc::ast_type_unqualified(ast_node(c, n)->ty);
    CodegenValue v = walk_value_emit_t<Target>(e, n);

    if (!codegen_type_is_record(c, t) || !walk_volatile_object(c, n))
        return v;
    const uint32_t align = codegen_type_alignment(c, t);
    CodegenLvalue copy = {.kind = CodegenLvalueFrame,
                          .align = align,
                          .offset = walk_slot_temporary_t<Target>(
                              e, codegen_type_size(c, t), align)};
    WalkVolatileCopy source(e, true, false);
    return walk_lvalue_store_memory_t<Target>(e, &copy, t, v);
}

/* An expression whose value is dropped (6.8.3p2, 6.5.17p2, 6.3.2.2).  A volatile record is
   read all the same, as clang does */
template <class Target>
void walk_discarded_emit_t(CodegenContext *e, uint32_t n)
{
    CodegenValue v = walk_record_value_t<Target>(e, n);

    walk_value_free_t<Target>(e, &v);
}

template <class Target>
static CodegenValue walk_cast_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    cc::AstQualifiedType from = ast_node(c, x->a)->ty;

    switch (x->cast_kind()) {
    case cc::AstCastKind::ArrayDecay: {
        CodegenLvalue l = walk_lvalue_emit_t<Target>(e, x->a);

        if (l.kind == CodegenLvalueSymbol)
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueAddress,
                               .reference = l.reference, .integer = l.offset);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &l));
    }
    case cc::AstCastKind::FunctionDecay:
        if (ast_node(c, x->a)->op == cc::AstNodeKind::Variable) {
            uint32_t s = codegen_symbol_canonical(c, ast_node(c, x->a)->a);

            codegen_reference_note(e,
                                   reference_make(CodegenReferenceSymbol, s));
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueAddress,
                               .reference =
                                   reference_make(CodegenReferenceSymbol, s));
        }
        return walk_value_emit_t<Target>(e, x->a);
    case cc::AstCastKind::Void: {
        CodegenValue v = walk_value_emit_t<Target>(e, x->a);

        walk_value_free_t<Target>(e, &v);
        return codegen_value_constant(0);
    }
    case cc::AstCastKind::NullPointer:
        return codegen_value_constant(0);
    case cc::AstCastKind::VectorAddress:
        return walk_value_emit_t<Target>(
            e, x->a); /* a vector value is its address */
    case cc::AstCastKind::BitCast: {
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = codegen_type_alignment(c, x->ty),
                           .offset = walk_slot_temporary_t<Target>(
                               e, codegen_type_size(c, x->ty),
                               codegen_type_alignment(c, x->ty))};
        if (ast_node(c, x->a)->flags & cc::AstNodeFlagLvalue) {
            CodegenLvalue src = walk_lvalue_emit_t<Target>(e, x->a);
            if (src.dynamic_bit_slot) {
                CodegenValue v = walk_lvalue_reload_t<Target>(e, &src, from);
                int r = walk_value_to_register_t<Target>(e, &v);
                Target::op_store(e, r, &d, walk_type_size_t<Target>(c, from));
                Target::op_tfree(e, r);
                walk_lvalue_free_t<Target>(e, &src);
            } else if (src.is_bitfield) {
                /* Extract only field bytes, including packed and wide fields.
				 * An ordinary aligned container load may exceed the object. */
                for (unsigned i = 0; i < codegen_type_size(c, from); i++) {
                    unsigned bit = i * 8;
                    CodegenValue v = codegen_value_constant(0);
                    CodegenLvalue byte = d;
                    codegen_lvalue_advance(&byte, i);
                    if (bit < src.width || src.is_signed) {
                        CodegenLvalue part = src;
                        unsigned start = 0;
                        if (bit < src.width) {
                            start = bit;
                        } else {
                            start = static_cast<unsigned int>(src.width - 1);
                        }
                        part.offset += (src.bit_offset + start) / 8;
                        part.bit_offset = (src.bit_offset + start) % 8;
                        uint16_t selected = 0;
                        if (bit >= src.width) {
                            selected = 1;
                        } else if (src.width - bit < 8) {
                            selected = static_cast<uint16_t>(src.width - bit);
                        } else {
                            selected = 8;
                        }
                        part.width = selected;
                        part.is_signed = src.is_signed && bit + 8 >= src.width;
                        part.is_bitfield = 0;
                        v = walk_bitfield_split_load_t<Target>(
                            e, part, part.bit_offset, part.width);
                        if (part.is_signed) {
                            v = Target::op_bin(
                                e, lex::LexTokenLessLess, 8, false, v,
                                codegen_value_constant(64 - part.width));
                            v = Target::op_bin(
                                e, lex::LexTokenGreaterGreater, 8, true, v,
                                codegen_value_constant(64 - part.width));
                        }
                    }
                    int r = walk_value_to_register_t<Target>(e, &v);
                    Target::op_store(e, r, &byte, 1);
                    Target::op_tfree(e, r);
                }
                walk_lvalue_free_t<Target>(e, &src);

            } else {
                int rs = Target::op_laddr(e, &src),
                    rd = Target::op_laddr(e, &d);
                WalkVolatileCopy source(
                    e, cc::ast_type_qualifiers(from) & cc::AstQualifierVolatile,
                    false);
                Target::op_copy(e, rd, rs, codegen_type_size(c, from));
                Target::op_tfree(e, rs);
                Target::op_tfree(e, rd);
            }
        } else {
            CodegenValue v = walk_value_emit_t<Target>(e, x->a);
            if (walk_type_is_in_memory_t<Target>(e, from)) {
                CodegenValue p =
                    walk_lvalue_store_memory_t<Target>(e, &d, from, v);
                walk_value_free_t<Target>(e, &p);
            } else {
                int r = walk_value_to_register_t<Target>(e, &v);
                Target::op_store(e, r, &d, walk_type_size_t<Target>(c, from));
                Target::op_tfree(e, r);
            }
        }
        if (walk_type_is_in_memory_t<Target>(e, x->ty))
            return walk_value_from_register_t<Target>(Target::op_laddr(e, &d));
        return walk_lvalue_load_t<Target>(e, &d, x->ty);
    }
    case cc::AstCastKind::VectorBits: {
        /* a vector's bits as a scalar of its size */
        CodegenValue v = walk_value_emit_t<Target>(e, x->a);

        CodegenLvalue l = walk_lvalue_from_value_t<Target>(e, v, x->ty);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AstCastKind::Splat: {
        /* the scalar into every lane of a new vector */
        cc::AstQualifiedType et = ast_type(c, x->ty)->base;
        uint64_t es = codegen_type_size(c, et), nl = ast_type(c, x->ty)->n;
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = codegen_type_alignment(c, et),
                           .offset = walk_slot_temporary_t<Target>(
                               e, codegen_type_size(c, x->ty), 16)};
        CodegenValue v = walk_value_emit_t<Target>(e, x->a);
        int r = walk_value_to_register_t<Target>(e, &v);

        for (uint64_t i = 0; i < nl; i++) {
            CodegenLvalue dl = d;
            if (codegen_type_is_bool_vector(c, x->ty))
                dl.offset += i / 8, dl.is_bitfield = 1, dl.width = 1,
                                    dl.bit_offset = i % 8;
            else
                dl.offset += static_cast<int64_t>(i * es);
            walk_lvalue_store_register_t<Target>(e, &dl, et, r);
        }
        Target::op_tfree(e, r);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &d));
    }
    case cc::AstCastKind::Union: {
        /* the operand's bytes at the start of a new object (zeroed when larger) */
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = 8,
                           .offset = walk_slot_temporary_t<Target>(
                               e, codegen_type_size(c, x->ty),
                               codegen_type_alignment(c, x->ty) > 16
                                   ? 16
                                   : codegen_type_alignment(c, x->ty))};
        CodegenValue v{};

        if (codegen_type_size(c, x->ty) > codegen_type_size(c, from)) {
            int rz = Target::op_laddr(e, &d);

            Target::op_zero(e, rz, codegen_type_size(c, x->ty));
            Target::op_tfree(e, rz);
        }
        v = walk_value_emit_t<Target>(e, x->a);
        if (walk_type_is_in_memory_t<Target>(e, from)) {
            v = walk_lvalue_store_memory_t<Target>(e, &d, from, v);
            walk_value_free_t<Target>(e, &v);
        } else {
            int r = walk_value_to_register_t<Target>(e, &v);

            Target::op_store(e, r, &d, walk_type_size_t<Target>(c, from));
            Target::op_tfree(e, r);
        }
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &d));
    }
    case cc::AstCastKind::Nop:
    case cc::AstCastKind::Integer:
    case cc::AstCastKind::Bool:
    case cc::AstCastKind::PointerToInteger:
    case cc::AstCastKind::IntegerToPointer:
    case cc::AstCastKind::PointerToPointer:
    case cc::AstCastKind::IntegerToFloat:
    case cc::AstCastKind::FloatToInteger:
    case cc::AstCastKind::FloatToFloat:
        if (x->cast_kind() == cc::AstCastKind::Nop &&
            walk_type_is_in_memory_t<Target>(e, x->ty) &&
            walk_type_is_in_memory_t<Target>(e, from))
            return walk_value_emit_t<Target>(
                e,
                x->a); /* one representation (vectors of one size, records) */
        walk_scalar_check_t<Target>(e, n, x->ty);
        walk_scalar_check_t<Target>(e, x->a, from);
        if (x->cast_kind() == cc::AstCastKind::PointerToInteger) {
            CodegenValue address = walk_value_emit_t<Target>(e, x->a);

            /* (a symbol's address plus a constant stays a constant) */
            if (address.kind == CodegenValueRegister)
                Target::op_number(e, &address);
            return walk_value_convert_t<Target>(
                e, address, codegen_word_type(e->compile_context), x->ty);
        }
        /* (a 4-byte pointer is held zero-extended) */
        if (x->cast_kind() == cc::AstCastKind::IntegerToPointer &&
            c->o->target == pp::PpWasm32) {
            const cc::AstQualifiedType low =
                codegen_type_primitive(cc::AstTypeKind::UnsignedInt);

            return walk_value_convert_t<Target>(
                e,
                walk_value_convert_t<Target>(
                    e, walk_value_emit_t<Target>(e, x->a), from, low),
                low, codegen_word_type(c));
        }
        return walk_value_convert_t<Target>(
            e, walk_value_emit_t<Target>(e, x->a),
            codegen_type_is_pointer(c, from)
                ? codegen_word_type(e->compile_context)
                : from,
            codegen_type_is_pointer(c, x->ty)
                ? codegen_word_type(e->compile_context)
                : x->ty);
    default:
        walk_unsupported_fail(e, n, "this conversion");
    }
}

/* ---------------- operators ---------------- */

/* a op b for integers of type t (the usual conversions are already in the tree) */
template <class Target>
static CodegenValue walk_arithmetic_emit_t(CodegenContext *e, int op,
                                           cc::AstQualifiedType t,
                                           CodegenValue a, CodegenValue b)
{
    cc::Unit *c = e->compile_context;
    I128 r = 0;

    if (codegen_type_is_bitint_big(c, t))
        return Target::op_bigbin(e, op, t, a, b);
    if (codegen_type_is_float(c, t))
        return Target::op_fbin(e, op, t, a, b);
    if (walk_type_is_wide_t<Target>(c, t))
        return Target::op_wbin(e, op, walk_type_is_signed_t<Target>(c, t), a,
                               b);
    if (a.kind == CodegenValueConstant && b.kind == CodegenValueConstant &&
        walk_integer_fold_t<Target>(c, op, t, a.integer, b.integer, &r))
        return codegen_value_constant(r);
    if (e->unit->options->opt && !e->unit->cleanups_disabled &&
        (op == lex::LexTokenStar || op == lex::LexTokenCaret)) {
        /* Constants commute here; both operands have already been evaluated. */
        if (a.kind == CodegenValueConstant && b.kind != CodegenValueConstant) {
            CodegenValue tmp = a;
            a = b, b = tmp;
        }
        if (b.kind == CodegenValueConstant) {
            if (em_xor_not(c, t, op, b.integer))
                return Target::op_un(e, lex::LexTokenTilde,
                                     walk_operation_width_t<Target>(c, t), a);
            /* VIR retains signed multiplication's no-overflow fact when it
			 * selects the shift. The direct targets select it here. */
            if (!(e->vir_try && walk_type_is_signed_t<Target>(c, t) &&
                  !e->unit->options->wrapv))
                em_mulshift(c, t, &op, &b.integer);
        }
    }

    /* x & 0, x * 0, 0 & x, 0 * x: 0 (x evaluated already, its effects done: IS_DAX(i) = i->i_flags & 0) */
    if ((op == lex::LexTokenAmpersand || op == lex::LexTokenStar) &&
        ((b.kind == CodegenValueConstant && b.integer == 0) ||
         (a.kind == CodegenValueConstant && a.integer == 0))) {
        e->discarded_scalar |=
            a.kind == CodegenValueRegister || b.kind == CodegenValueRegister;
        walk_value_free_t<Target>(e, &a);
        walk_value_free_t<Target>(e, &b);
        return codegen_value_constant(0);
    }
    /* 0 << x, 0 >> x, -1 >> x (signed): the constant, whatever x is (as arm64) */
    if ((op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater) &&
        a.kind == CodegenValueConstant && b.kind != CodegenValueConstant &&
        (codegen_integer_truncate(c, a.integer, t) == 0 ||
         (op == lex::LexTokenGreaterGreater &&
          walk_type_is_signed_t<Target>(c, t) &&
          codegen_integer_truncate(c, a.integer, t) == -1))) {
        e->discarded_scalar |= b.kind == CodegenValueRegister;
        walk_value_free_t<Target>(e, &b);
        return codegen_value_constant(
            codegen_integer_truncate(c, a.integer, t));
    }
    if (b.kind == CodegenValueConstant) {
        int id = em_bin_identity(c, t, op, b.integer);

        if (id == EmIdLeft) {
            int size = walk_type_size_t<Target>(c, t);

            if (a.kind == CodegenValueConstant)
                return walk_value_constant_t<Target>(c, a.integer, t);
            if (size <= 4) {
                int ra = walk_value_to_register_t<Target>(e, &a);

                /* Keep narrow results extended; a 32-bit operation clears high bits. */
                Target::op_ext(e, ra, size,
                               size < 4 && walk_type_is_signed_t<Target>(c, t));
            }
            return a;
        }
        if (id == EmIdZero || id == EmIdOnes) {
            e->discarded_scalar |= a.kind == CodegenValueRegister;
            walk_value_free_t<Target>(e, &a);
            I128 selected = 0;
            if (id == EmIdZero) {
                selected = 0;
            } else {
                selected = -1;
            }
            return walk_value_constant_t<Target>(c, selected, t);
        }
        {
            EmSdivpow2Recipe recipe{};

            if (em_sdivpow2(c, t, op, b.integer, &recipe))
                return walker_divide_signed_power_of_two<Target>(e, t, a,
                                                                 &recipe);
        }
        em_divpow2(c, t, &op, &b.integer);
    }
    if (a.kind == CodegenValueAddress && b.kind == CodegenValueConstant &&
        (op == lex::LexTokenPlus || op == lex::LexTokenMinus))
        return VCC_LITERAL(
            CodegenValue, .kind = CodegenValueAddress, .reference = a.reference,
            .integer = op == lex::LexTokenPlus ? a.integer + b.integer
                                               : a.integer - b.integer);
    /* (a pointer's sums are walk_pointer_offset_t's: here an address is a number, also one in a register) */
    Target::op_number(e, &a);
    Target::op_number(e, &b);
    {
        CodegenValue v =
            Target::op_bin(e, op, walk_operation_width_t<Target>(c, t),
                           walk_type_is_signed_t<Target>(c, t), a, b);

        if (walk_type_size_t<Target>(c, t) < 4)
            Target::op_ext(e, v.register_number, walk_type_size_t<Target>(c, t),
                           walk_type_is_signed_t<Target>(c, t));
        return v;
    }
}

/* p +- i bytes, i of 8 bytes: what stays in the object p points at (SPEC-vir 6.7).  An address in i is a number: it must
   not be taken for the pointer of the sum. */
template <class Target>
static CodegenValue walk_pointer_offset_t(CodegenContext *e, CodegenValue p,
                                          CodegenValue i, bool sub)
{
    if (i.kind == CodegenValueConstant) {
        I128 offset = i.integer;

        if (sub)
            offset = -offset;
        if (!offset)
            return p;
        if (p.kind == CodegenValueConstant)
            return codegen_value_constant(p.integer + offset);
        if (p.kind == CodegenValueAddress) {
            p.integer += offset;
            return p;
        }
    } else {
        Target::op_number(e, &i);
    }
    int op = lex::LexTokenPlus;
    if (sub)
        op = lex::LexTokenMinus;
    return Target::op_bin(e, op, 8, false, p, i);
}

/* the bytes between two pointers */
template <class Target>
static CodegenValue walk_pointer_difference_t(CodegenContext *e, CodegenValue a,
                                              CodegenValue b)
{
    if (a.kind == CodegenValueConstant || b.kind == CodegenValueConstant)
        return walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenMinus, e->compile_context->t_ptrdiff, a, b);
    /* (one that was made of an integer is a number still: with a pointer on the other side alone, the difference would be
       taken for a pointer less an offset) */
    if (!Target::op_is_pointer(e, a) || !Target::op_is_pointer(e, b)) {
        Target::op_number(e, &a);
        Target::op_number(e, &b);
    }
    return Target::op_bin(e, lex::LexTokenMinus, 8, true, a, b);
}

/* p +- i for p a pointer to elements of es bytes, i of type it */
template <class Target>
static CodegenValue walk_pointer_add_t(CodegenContext *e, CodegenValue p,
                                       CodegenValue i, cc::AstQualifiedType it,
                                       int64_t es, bool sub)
{
    cc::Unit *c = e->compile_context;

    if (codegen_type_is_bitint_big(c, it) ||
        walk_type_is_wide_t<Target>(c, it)) {
        i = walk_value_convert_t<Target>(e, i, it,
                                         e->compile_context->t_ptrdiff);
        it = e->compile_context->t_ptrdiff;
    }

    if (i.kind == CodegenValueConstant)
        return walk_pointer_offset_t<Target>(
            e, p, codegen_value_constant(i.integer * es), sub);
    {
        int ri = walk_value_to_register_t<Target>(e, &i);

        if (walk_type_size_t<Target>(c, it) < 8)
            Target::op_ext(e, ri, walk_type_size_t<Target>(c, it),
                           walk_type_is_signed_t<Target>(c, it));
        i = walk_value_from_register_t<Target>(ri);
        if (es != 1)
            i = Target::op_bin(e, lex::LexTokenStar, 8, false, i,
                               codegen_value_constant(es));
        return walk_pointer_offset_t<Target>(e, p, i, sub);
    }
}

/* ---------------- variable length arrays ----------------
 * A VLA's slot holds { address, sp before the allocation, bytes }; the
 * array is below sp as alloca's memory, and its block's end restores sp.
 * Each size expression is evaluated once, at its declaration, into a slot
 * (C11 6.7.6.2p5).
 */
template <class Target>
static CodegenValue walk_vla_length_t(CodegenContext *e, uint32_t sn)
{
    WalkState *state = e->walk_state;
    cc::Unit *c = e->compile_context;

    if (state->vla_generations[sn] == state->generation &&
        state->vla_instances[sn] == state->instance) {
        CodegenLvalue l = {.kind = CodegenLvalueFrame,
                           .align = 8,
                           .offset = state->vla_offsets[sn]};
        int r = Target::op_treg(e);

        Target::op_load(e, r, &l, 8, false);
        return walk_value_from_register_t<Target>(r);
    }
    return walk_value_convert_t<Target>(e, walk_value_emit_t<Target>(e, sn),
                                        ast_node(c, sn)->ty,
                                        codegen_word_type(c));
}

template <class Target>
void walk_vla_sizes_evaluate_t(CodegenContext *e, cc::AstQualifiedType t,
                               bool pure)
{
    WalkState *state = e->walk_state;
    cc::Unit *c = e->compile_context;

    for (;;) {
        const cc::Ctype *a = ast_type(c, t);

        if (a->kind == cc::AstTypeKind::Pointer) {
            t = a->base;
            continue;
        }
        if (a->kind != cc::AstTypeKind::Array)
            return;
        if ((a->flags & cc::AstTypeFlagVla) && a->n &&
            ast_node(c, a->n)->op != cc::AstNodeKind::Number &&
            !(pure && codegen_expression_has_side_effects(c, a->n))) {
            /* Already captured by this declaration/typedef in this instance.
			   The original store still executes on every loop iteration. */
            if (state->vla_generations[a->n] == state->generation &&
                state->vla_instances[a->n] == state->instance) {
                t = a->base;
                continue;
            }
            CodegenValue v = walk_value_convert_t<Target>(
                e, walk_value_emit_t<Target>(e, a->n), ast_node(c, a->n)->ty,
                codegen_word_type(c));
            int r = walk_value_to_register_t<Target>(e, &v);
            CodegenLvalue l = {.kind = CodegenLvalueFrame,
                               .align = 8,
                               .offset = walk_slot_permanent_t<Target>(
                                   e, 8, 8)}; /* (sizeof reads it later) */

            Target::op_store(e, r, &l, 8);
            Target::op_tfree(e, r);
            state->vla_generations[a->n] = state->generation;
            state->vla_instances[a->n] = state->instance;
            state->vla_offsets[a->n] = l.offset;
        }
        t = a->base;
    }
}

template <class Target>
static CodegenValue walk_vla_bytes_t(CodegenContext *e, cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    const cc::Ctype *a = ast_type(c, t);
    CodegenValue n{}, b{};

    if (a->kind != cc::AstTypeKind::Array || !(a->flags & cc::AstTypeFlagVla))
        return codegen_value_constant(codegen_type_size(c, t));
    n = walk_vla_length_t<Target>(e, a->n);
    b = walk_vla_bytes_t<Target>(e, a->base);
    return walk_arithmetic_emit_t<Target>(
        e, lex::LexTokenStar, codegen_word_type(e->compile_context), n, b);
}

/* p +- i elements of a pointer to a VLA */
template <class Target>
static CodegenValue walk_pointer_add_vla_t(CodegenContext *e, CodegenValue p,
                                           CodegenValue i,
                                           cc::AstQualifiedType it,
                                           cc::AstQualifiedType pt, bool sub)
{
    cc::Unit *c = e->compile_context;
    if (codegen_type_is_bitint_big(c, it) ||
        walk_type_is_wide_t<Target>(c, it)) {
        i = walk_value_convert_t<Target>(e, i, it,
                                         e->compile_context->t_ptrdiff);
        it = e->compile_context->t_ptrdiff;
    }
    int ri = walk_value_to_register_t<Target>(e, &i);

    if (walk_type_size_t<Target>(c, it) < 8)
        Target::op_ext(e, ri, walk_type_size_t<Target>(c, it),
                       walk_type_is_signed_t<Target>(c, it));
    i = walk_arithmetic_emit_t<Target>(
        e, lex::LexTokenStar, codegen_word_type(e->compile_context),
        walk_value_from_register_t<Target>(ri),
        walk_vla_bytes_t<Target>(e, ast_type(c, pt)->base));
    return walk_pointer_offset_t<Target>(e, p, i, sub);
}

template <class Target>
void walk_vla_declare_t(CodegenContext *e, uint32_t s, bool zero)
{
    cc::Unit *c = e->compile_context;
    int64_t off = walk_local_slot_t<Target>(e, s);
    CodegenLvalue la = {.kind = CodegenLvalueFrame, .align = 8, .offset = off},
                  lsp = la, ln = la;
    CodegenValue n = walk_vla_bytes_t<Target>(e, c->syms[s].ty), p{};
    int r = 0;

    uint32_t align = codegen_symbol_alignment(c, s);
    codegen_lvalue_advance(&lsp, 8), codegen_lvalue_advance(&ln, 16);
    r = walk_value_to_register_t<Target>(e, &n);
    Target::op_store(e, r, &ln, 8);
    if (e->walk_state->vla_zero_generations[s] == e->walk_state->generation) {
        /* reached again (a goto back): the previous instance freed first */
        uint32_t fresh = walk_label_new_t<Target>(e);
        int t = Target::op_treg(e);

        Target::op_load(e, t, &lsp, 8, false);
        Target::op_brz(e, walk_value_from_register_t<Target>(t), 8, false,
                       fresh);
        t = Target::op_treg(e);
        Target::op_load(e, t, &lsp, 8, false);
        Target::op_spset(e, t);
        walk_label_place_t<Target>(e, fresh);
    }
    {
        int t = Target::op_spget(e);

        Target::op_store(e, t, &lsp, 8);
        Target::op_tfree(e, t);
    }
    /* Leave enough padding to round the returned pointer up independently
	   of the stack pointer; the saved stack pointer still releases it all. */
    if (align > 16) {
        n = walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenPlus, codegen_word_type(e->compile_context),
            walk_value_from_register_t<Target>(r),
            codegen_value_constant(align - 16));
        r = walk_value_to_register_t<Target>(e, &n);
    }
    p = Target::op_alloca(e, walk_value_from_register_t<Target>(r));
    if (align > 16) {
        p = walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenPlus, codegen_word_type(e->compile_context), p,
            codegen_value_constant(align - 1));
        p = walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenAmpersand, codegen_word_type(e->compile_context), p,
            codegen_value_constant(-static_cast<int64_t>(align)));
        walk_value_to_register_t<Target>(e, &p);
    }
    Target::op_store(e, p.register_number, &la, 8);
    if (zero) {
        /* = {}: the bytes rounded up to 8 (still inside the 16-aligned allocation) */
        uint32_t top = walk_label_new_t<Target>(e),
                 done = walk_label_new_t<Target>(e);
        int k = Target::op_treg(e), z = 0;
        CodegenValue zv = codegen_value_constant(0);

        Target::op_load(e, k, &ln, 8, false);
        k = Target::op_bin(e, lex::LexTokenPlus, 8, false,
                           walk_value_from_register_t<Target>(k),
                           codegen_value_constant(7))
                .register_number;
        k = Target::op_bin(e, lex::LexTokenAmpersand, 8, false,
                           walk_value_from_register_t<Target>(k),
                           codegen_value_constant(-8))
                .register_number;
        walk_label_place_t<Target>(e, top);
        Target::op_brz(e, walk_value_from_register_t<Target>(k), 8, false,
                       done);
        Target::op_tkeep(e, k);
        z = Target::op_toreg(e, &zv);
        {
            CodegenLvalue d = {.kind = CodegenLvalueRegister,
                               .register_number = p.register_number,
                               .align = 8};

            Target::op_store(e, z, &d, 8);
        }
        Target::op_tfree(e, z);
        p = Target::op_bin(e, lex::LexTokenPlus, 8, false, p,
                           codegen_value_constant(8));
        k = Target::op_bin(e, lex::LexTokenMinus, 8, false,
                           walk_value_from_register_t<Target>(k),
                           codegen_value_constant(8))
                .register_number;
        Target::op_jump(e, top);
        walk_label_place_t<Target>(e, done);
        Target::op_tfree(e, k);
    }
    Target::op_tfree(e, p.register_number);
}

/* few temporaries of the kind a value of type t is held in are left: it waits in a slot */
template <class Target>
static bool walk_temporaries_are_short_t(CodegenContext *e,
                                         cc::AstQualifiedType t)
{
    if (walk_type_is_in_float_register_t<Target>(e, t)) {
        return Target::op_nffree(e) < 3;
    }
    return Target::op_nfree(e) < 3;
}

/* the right operand next: if temporaries are short, the left waits in a slot */
template <class Target>
static CodegenValue walk_right_operand_emit_t(CodegenContext *e,
                                              CodegenValue *a, uint32_t rn,
                                              cc::AstQualifiedType at)
{
    if (a->kind == CodegenValueRegister &&
        walk_temporaries_are_short_t<Target>(e, at)) {
        int64_t sl = walk_slot_temporary_t<Target>(e, 8, 8);
        CodegenLvalue l = {
            .kind = CodegenLvalueFrame, .align = 8, .offset = sl};
        CodegenValue b{};

        Target::op_store(e, a->register_number, &l, 8);
        Target::op_tfree(e, a->register_number);
        b = walk_value_emit_t<Target>(e, rn);
        a->register_number =
            static_cast<uint8_t>(walk_register_temporary_new_t<Target>(e, at));
        Target::op_load(e, a->register_number, &l, 8, false);
        return b;
    }
    return walk_value_emit_t<Target>(e, rn);
}

/* a comparison of scalars of type t: 0 or 1 */
template <class Target>
static CodegenValue walk_comparison_value_t(CodegenContext *e, int op,
                                            cc::AstQualifiedType t,
                                            CodegenValue a, CodegenValue b)
{
    cc::Unit *c = e->compile_context;

    if (codegen_type_is_float(c, t))
        return Target::op_fcmp(e, op, t, a, b);
    if (walk_type_is_wide_t<Target>(c, t))
        return Target::op_wcmp(e, op, walk_type_is_signed_t<Target>(c, t), a,
                               b);
    if (a.kind == CodegenValueConstant && b.kind == CodegenValueConstant)
        return codegen_value_constant(walk_comparison_fold_t<Target>(
            op, walk_type_is_signed_t<Target>(c, t),
            codegen_integer_truncate(c, a.integer, t),
            codegen_integer_truncate(c, b.integer, t)));
    return Target::op_cmp(e, op,
                          codegen_type_is_pointer(c, t)
                              ? 8
                              : walk_operation_width_t<Target>(c, t),
                          walk_type_is_signed_t<Target>(c, t), a, b);
}

/* lane i of the vector at r (type t), or (t a scalar) a copy of the scalar in r */
template <class Target>
static CodegenValue
walk_vector_lane_t(CodegenContext *e, cc::AstQualifiedType t, int r, unsigned i)
{
    cc::Unit *c = e->compile_context;

    if (codegen_type_is_vector(c, t)) {
        cc::AstQualifiedType et = ast_type(c, t)->base;
        CodegenLvalue l = {.kind = CodegenLvalueRegister,
                           .register_number = static_cast<uint8_t>(r),
                           .align = codegen_type_alignment(c, et),
                           .offset =
                               static_cast<int64_t>(i) *
                               static_cast<int64_t>(codegen_type_size(c, et))};

        if (codegen_type_is_bool_vector(c, t))
            l.offset = i / 8, l.is_bitfield = 1, l.width = 1,
            l.bit_offset = i % 8;
        return walk_lvalue_reload_t<Target>(e, &l, et);
    }
    {
        int d = walk_register_temporary_new_t<Target>(e, t);

        Target::op_mov(e, d, r);
        return walk_value_from_register_t<Target>(d);
    }
}

/* k as a lane of type t */
template <class Target>
static CodegenValue walk_lane_constant_t(CodegenContext *e,
                                         cc::AstQualifiedType t, int k)
{
    cc::Unit *c = e->compile_context;

    if (walk_type_is_wide_t<Target>(c, t))
        return Target::op_wconst(e, k);
    if (codegen_type_is_float(c, t))
        return walk_value_convert_t<Target>(
            e, codegen_value_constant(k),
            codegen_type_primitive(cc::AstTypeKind::Int), t);
    return codegen_value_constant(k);
}

/*
 * A GNU vector operation, lane by lane through memory (vectors are values by
 * address): a op b, one side may be a scalar; unary (b unused) - ~ !;
 * comparisons give -1 / 0 lanes of rt's element type.  The result is a new
 * frame object of type rt.
 */
template <class Target>
static CodegenValue
walk_vector_lanes_emit_t(CodegenContext *e, int op, cc::AstQualifiedType at,
                         CodegenValue a, cc::AstQualifiedType bt,
                         CodegenValue b, cc::AstQualifiedType rt, bool unary)
{
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType vt = codegen_type_is_vector(c, at) ? at : bt,
                         et = ast_type(c, vt)->base, re = ast_type(c, rt)->base;
    uint64_t es = codegen_type_size(c, re);
    unsigned nl = ast_type(c, vt)->n;
    int ra = 0, rb = -1;
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = codegen_type_alignment(c, re),
                       .offset = walk_slot_temporary_t<Target>(
                           e, codegen_type_size(c, rt), 16)};
    /* a constant of a lane type (__int128 and long double lanes are objects, by address) */

    ra = walk_value_to_register_t<Target>(e, &a);
    if (!unary)
        rb = walk_value_to_register_t<Target>(e, &b);
    if (Target::op_vector_operation(e, op, vt, codegen_type_is_vector(c, at),
                                    codegen_type_is_vector(c, bt), ra, rb, &d,
                                    unary))
        nl = 0;
    for (unsigned i = 0; i < nl; i++) {
        CodegenValue x = walk_vector_lane_t<Target>(e, at, ra, i), r{};

        if (unary) {
            if (op == lex::LexTokenExclamation)
                r = walk_arithmetic_emit_t<Target>(
                    e, lex::LexTokenMinus, re,
                    walk_lane_constant_t<Target>(e, re, 0),
                    walk_value_convert_t<Target>(
                        e,
                        walk_comparison_value_t<Target>(
                            e, lex::LexTokenEqualEqual, et, x,
                            walk_lane_constant_t<Target>(e, et, 0)),
                        codegen_type_primitive(cc::AstTypeKind::Int), re));
            else if (op == lex::LexTokenMinus)
                r = codegen_type_is_float(c, et)
                        ? Target::op_fneg(e, et, x)
                        : walk_arithmetic_emit_t<Target>(
                              e, lex::LexTokenMinus, et,
                              walk_lane_constant_t<Target>(e, et, 0), x);
            else
                r = walk_arithmetic_emit_t<Target>(
                    e, lex::LexTokenCaret, et, x,
                    walk_lane_constant_t<Target>(e, et, -1));
        } else {
            CodegenValue y = walk_vector_lane_t<Target>(e, bt, rb, i);

            if (walk_operator_is_comparison(op))
                r = walk_arithmetic_emit_t<Target>(
                    e, lex::LexTokenMinus, re,
                    walk_lane_constant_t<Target>(e, re, 0),
                    walk_value_convert_t<Target>(
                        e, walk_comparison_value_t<Target>(e, op, et, x, y),
                        codegen_type_primitive(cc::AstTypeKind::Int), re));
            else if ((op == lex::LexTokenLessLess ||
                      op == lex::LexTokenGreaterGreater) &&
                     walk_type_is_wide_t<Target>(
                         c, et)) /* (a 128-bit shift counts in an int) */
                r = walk_arithmetic_emit_t<Target>(
                    e, op, et, x,
                    walk_value_convert_t<Target>(
                        e, y,
                        codegen_type_is_vector(c, bt) ? ast_type(c, bt)->base
                                                      : bt,
                        codegen_type_primitive(cc::AstTypeKind::Int)));
            else
                r = walk_arithmetic_emit_t<Target>(e, op, et, x, y);
        }
        {
            CodegenLvalue l = d;

            if (codegen_type_is_bool_vector(c, rt)) {
                l.offset += i / 8;
                l.is_bitfield = 1, l.width = 1, l.bit_offset = i % 8;
                int rr = walk_value_to_register_t<Target>(e, &r);
                walk_lvalue_store_register_t<Target>(e, &l, re, rr);
                Target::op_tfree(e, rr);
                continue;
            }
            l.offset += static_cast<int64_t>(i * es);
            if (walk_type_is_in_memory_t<Target>(e, re)) {
                r = walk_lvalue_store_memory_t<Target>(e, &l, re, r);
                walk_value_free_t<Target>(e, &r);
            } else {
                int rr = walk_value_to_register_t<Target>(e, &r);

                Target::op_store(e, rr, &l, static_cast<int>(es));
                Target::op_tfree(e, rr);
            }
        }
    }
    Target::op_tfree(e, ra);
    if (rb >= 0)
        Target::op_tfree(e, rb);
    return walk_value_from_register_t<Target>(Target::op_laddr(e, &d));
}

/* n without the casts that keep a vector's bits */
static uint32_t walk_without_casts(cc::Unit *c, uint32_t n)
{
    while (ast_node(c, n)->op == cc::AstNodeKind::Cast && ast_node(c, n)->a &&
           codegen_type_is_vector(c, ast_node(c, n)->ty) &&
           codegen_type_is_vector(c, ast_node(c, ast_node(c, n)->a)->ty))
        n = ast_node(c, n)->a;
    return n;
}

/* the variable that vector node n reads, else 0 */
static uint32_t walk_vector_variable(cc::Unit *c, uint32_t n)
{
    n = walk_without_casts(c, n);
    if (ast_node(c, n)->op != cc::AstNodeKind::Variable)
        return 0;
    return n;
}

/* the front end's minimum or maximum of two integer vectors held in variables,
   y ^ ((x ^ y) & (x < y)) with < or > (cc::vector_minmax), as the target's one
   instruction.  False: x is not one, or the target has none */
template <class Target>
static bool walk_vector_choice_emit_t(CodegenContext *e, const cc::Node *x,
                                      CodegenValue *result)
{
    cc::Unit *c = e->compile_context;
    if (x->op != cc::AstNodeKind::Binary || x->aux != lex::LexTokenCaret ||
        !codegen_type_is_vector(c, x->ty))
        return false;
    const cc::Node *masked = ast_node(c, x->b);
    if (masked->op != cc::AstNodeKind::Binary ||
        masked->aux != lex::LexTokenAmpersand)
        return false;
    const cc::Node *difference = ast_node(c, masked->a);
    const cc::Node *compare = ast_node(c, walk_without_casts(c, masked->b));
    if (difference->op != cc::AstNodeKind::Binary ||
        difference->aux != lex::LexTokenCaret ||
        compare->op != cc::AstNodeKind::Binary ||
        (compare->aux != lex::LexTokenLess &&
         compare->aux != lex::LexTokenGreater))
        return false;
    const uint32_t left = walk_vector_variable(c, compare->a);
    const uint32_t right = walk_vector_variable(c, compare->b);
    if (!left || !right)
        return false;
    const std::array<uint32_t, 3> read = {
        walk_vector_variable(c, difference->a),
        walk_vector_variable(c, difference->b), walk_vector_variable(c, x->a)};
    if (!read[0] || !read[1] || !read[2] ||
        ast_node(c, read[0])->a != ast_node(c, left)->a ||
        ast_node(c, read[1])->a != ast_node(c, right)->a ||
        ast_node(c, read[2])->a != ast_node(c, right)->a ||
        ((ast_node(c, left)->ty | ast_node(c, right)->ty) &
         cc::AstQualifierVolatile))
        return false;
    /* (the comparison's signedness, whatever the variables') */
    const cc::AstQualifiedType type = ast_node(c, compare->a)->ty;
    if (!codegen_type_is_vector(c, type) ||
        codegen_type_is_float(c, ast_type(c, type)->base) ||
        codegen_type_is_bool_vector(c, type))
        return false;
    CodegenValue a = walk_value_emit_t<Target>(e, compare->a);
    CodegenValue b =
        walk_right_operand_emit_t<Target>(e, &a, compare->b, c->t_size);
    const int ra = walk_value_to_register_t<Target>(e, &a);
    const int rb = walk_value_to_register_t<Target>(e, &b);
    CodegenLvalue d = {.kind = CodegenLvalueFrame,
                       .align = 16,
                       .offset = walk_slot_temporary_t<Target>(
                           e, codegen_type_size(c, type), 16)};
    const bool made = Target::op_vector_choice(
        e, compare->aux == lex::LexTokenGreater, type, ra, rb, &d);
    Target::op_tfree(e, ra);
    Target::op_tfree(e, rb);
    if (!made)
        return false;
    *result = walk_value_from_register_t<Target>(Target::op_laddr(e, &d));
    return true;
}

template <class Target>
static CodegenValue walk_binary_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    int op = x->aux;
    cc::AstQualifiedType lt = ast_node(c, x->a)->ty, rt = ast_node(c, x->b)->ty;
    CodegenValue a{}, b{};
    uint32_t operand = 0;
    int bound = em_cmpbounds(e, n, &operand);
    int repeated = em_repeated_integer(e, n);

    if (repeated == EmIdZero)
        return codegen_value_constant(0);
    if (repeated == EmIdTrue)
        return codegen_value_constant(1);
    if (repeated == EmIdLeft)
        return walk_value_emit_t<Target>(e, x->a);

    if (bound >= 0) {
        CodegenValue v = walk_value_emit_t<Target>(e, operand);
        walk_value_free_t<Target>(e, &v);
        return codegen_value_constant(bound);
    }
    if (em_sibling_values(e, n)) {
        int ra = 0, rb = 0;
        a = walk_value_emit_t<Target>(e, x->a);
        if (a.kind == CodegenValueConstant)
            return walk_arithmetic_emit_t<Target>(e, op, x->ty, a, a);
        ra = walk_value_to_register_t<Target>(e, &a);
        rb = Target::op_treg(e);
        Target::op_mov(e, rb, ra);
        return walk_arithmetic_emit_t<Target>(
            e, op, x->ty, a, walk_value_from_register_t<Target>(rb));
    }
    if (codegen_type_is_vector(c, x->ty) || codegen_type_is_vector(c, lt) ||
        codegen_type_is_vector(c, rt)) [[unlikely]] {
        if (walk_vector_choice_emit_t<Target>(e, x, &a))
            return a;
        a = walk_value_emit_t<Target>(e, x->a);
        b = walk_right_operand_emit_t<Target>(
            e, &a, x->b,
            codegen_type_is_vector(c, lt)
                ? codegen_word_type(e->compile_context)
                : lt);
        return walk_vector_lanes_emit_t<Target>(e, op, lt, a, rt, b, x->ty,
                                                false);
    }
    if (walk_operator_is_comparison(op)) {
        walk_scalar_check_t<Target>(e, x->a, lt);
        walk_scalar_check_t<Target>(e, x->b, rt);
        a = walk_value_emit_t<Target>(e, x->a);
        /* x != x on one node (the front end's NaN tests, complex products): one read of x,
           compared with itself, as clang's fcmp uno x, x */
        if (x->a == x->b && codegen_type_is_float(c, lt) &&
            a.kind == CodegenValueRegister &&
            !codegen_expression_has_side_effects(c, x->a)) {
            int ra = walk_value_to_register_t<Target>(e, &a),
                rb = walk_register_temporary_new_t<Target>(e, lt);
            Target::op_mov(e, rb, ra);
            return Target::op_fcmp(e, op, lt, a,
                                   walk_value_from_register_t<Target>(rb));
        }
        b = walk_right_operand_emit_t<Target>(e, &a, x->b, lt);
        if (codegen_type_is_float(c, lt))
            return Target::op_fcmp(e, op, lt, a, b);
        if (codegen_type_is_bitint_big(c, lt))
            return Target::op_bigcmp(e, op, lt, a, b);
        if (walk_type_is_wide_t<Target>(c, lt))
            return Target::op_wcmp(e, op, walk_type_is_signed_t<Target>(c, lt),
                                   a, b);
        if (a.kind == CodegenValueConstant && b.kind == CodegenValueConstant)
            return codegen_value_constant(walk_comparison_fold_t<Target>(
                op, walk_type_is_signed_t<Target>(c, lt),
                codegen_integer_truncate(c, a.integer, lt),
                codegen_integer_truncate(c, b.integer, lt)));
        /* a string literal's address is not null (props[N - 1].name == NULL for a const table of names) */
        if ((op == lex::LexTokenEqualEqual ||
             op == lex::LexTokenExclamationEqual) &&
            codegen_type_is_pointer(c, lt)) {
            bool a_string =
                     a.kind == CodegenValueAddress &&
                     reference_kind(a.reference) == CodegenReferenceString,
                 b_string =
                     b.kind == CodegenValueAddress &&
                     reference_kind(b.reference) == CodegenReferenceString;

            if ((a_string && b.kind == CodegenValueConstant &&
                 b.integer == 0) ||
                (b_string && a.kind == CodegenValueConstant && a.integer == 0))
                return codegen_value_constant(op ==
                                              lex::LexTokenExclamationEqual);
        }
        return Target::op_cmp(e, op,
                              codegen_type_is_pointer(c, lt)
                                  ? 8
                                  : walk_operation_width_t<Target>(c, lt),
                              walk_type_is_signed_t<Target>(c, lt), a, b);
    }
    walk_scalar_check_t<Target>(e, n, x->ty);
    a = walk_value_emit_t<Target>(e, x->a);
    b = walk_right_operand_emit_t<Target>(e, &a, x->b, lt);
    if (codegen_type_is_pointer(c, lt) && codegen_type_is_pointer(c, rt) &&
        op == lex::LexTokenMinus && codegen_type_is_pointer_to_vla(c, lt)) {
        CodegenValue d = walk_pointer_difference_t<Target>(e, a, b);

        return walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenSlash, e->compile_context->t_ptrdiff, d,
            walk_vla_bytes_t<Target>(e, ast_type(c, lt)->base));
    }
    if (codegen_type_is_pointer(c, lt) &&
        codegen_type_is_pointer_to_vla(c, lt) &&
        (op == lex::LexTokenPlus || op == lex::LexTokenMinus))
        return walk_pointer_add_vla_t<Target>(e, a, b, rt, lt,
                                              op == lex::LexTokenMinus);
    if (codegen_type_is_pointer(c, rt) &&
        codegen_type_is_pointer_to_vla(c, rt) && op == lex::LexTokenPlus)
        return walk_pointer_add_vla_t<Target>(e, b, a, lt, rt, false);
    if (codegen_type_is_pointer(c, lt) && codegen_type_is_pointer(c, rt) &&
        op == lex::LexTokenMinus) {
        auto es =
            static_cast<int64_t>(codegen_type_size(c, ast_type(c, lt)->base));
        CodegenValue d = walk_pointer_difference_t<Target>(e, a, b);

        if (es <= 1)
            return d;
        /* (d is a multiple of es, C11 6.5.6p9: a power of two is an arithmetic shift, as
           clang's exact division) */
        if (std::has_single_bit(static_cast<uint64_t>(es)))
            return walk_arithmetic_emit_t<Target>(
                e, lex::LexTokenGreaterGreater, e->compile_context->t_ptrdiff,
                d,
                codegen_value_constant(
                    std::countr_zero(static_cast<uint64_t>(es))));
        return walk_arithmetic_emit_t<Target>(e, lex::LexTokenSlash,
                                              e->compile_context->t_ptrdiff, d,
                                              codegen_value_constant(es));
    }
    if (codegen_type_is_pointer(c, lt) &&
        (op == lex::LexTokenPlus || op == lex::LexTokenMinus))
        return walk_pointer_add_t<Target>(
            e, a, b, rt,
            common::nonzero_or<int64_t>(static_cast<int64_t>(codegen_type_size(
                                            c, ast_type(c, lt)->base)),
                                        1),
            op == lex::LexTokenMinus);
    if (codegen_type_is_pointer(c, rt) && op == lex::LexTokenPlus)
        return walk_pointer_add_t<Target>(
            e, b, a, lt,
            common::nonzero_or<int64_t>(static_cast<int64_t>(codegen_type_size(
                                            c, ast_type(c, rt)->base)),
                                        1),
            false);
    /* Wide integer values are addresses; shift helpers need a scalar count. */
    if ((op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater) &&
        (walk_type_is_wide_t<Target>(c, rt) ||
         codegen_type_is_bitint_big(c, rt)))
        b = walk_value_convert_t<Target>(
            e, b, rt, codegen_type_primitive(cc::AstTypeKind::Int));
    return walk_arithmetic_emit_t<Target>(e, op, x->ty, a, b);
}

/* a value 0 or 1 from a condition */
template <class Target>
static CodegenValue walk_condition_value_t(CodegenContext *e, uint32_t n)
{
    int64_t sl = walk_slot_temporary_t<Target>(e, 4, 4);
    CodegenLvalue l = {.kind = CodegenLvalueFrame, .align = 4, .offset = sl};
    uint32_t lf = walk_label_new_t<Target>(e), lj = walk_label_new_t<Target>(e);
    CodegenValue one = codegen_value_constant(1),
                 zero = codegen_value_constant(0);
    int r = 0;

    e->walk_state->condition_jumped = false;
    walk_condition_emit_t<Target>(e, n, false, lf);
    if (e->walk_state->condition_jumped) {
        /* false whatever it evaluated (x && 0, the operands' effects done): the constant, so an
		   inlined function returning it (dax_mapping) folds its callers' tests */
        e->walk_state->condition_jumped = false;
        Target::op_label(e, lf);
        return codegen_value_constant(0);
    }
    walk_lvalue_store_t<Target>(
        e, &l, codegen_type_primitive(cc::AstTypeKind::Int), &one);
    Target::op_jump(e, lj);
    walk_label_place_t<Target>(e, lf);
    walk_lvalue_store_t<Target>(
        e, &l, codegen_type_primitive(cc::AstTypeKind::Int), &zero);
    walk_label_place_t<Target>(e, lj);
    r = Target::op_treg(e);
    Target::op_load(e, r, &l, 4, false);
    return walk_value_from_register_t<Target>(r);
}

/* a ? b : c (b == 0: a ?: c) */
template <class Target>
static CodegenValue walk_ternary_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    cc::AstQualifiedType t = x->ty;
    bool vd = ast_type_kind(c, t) == cc::AstTypeKind::Void;
    int64_t sl = 0;
    if (vd) {
        sl = 0;
    } else {
        sl = walk_slot_temporary_t<Target>(e, 8, 8);
    }
    CodegenLvalue l = {.kind = CodegenLvalueFrame, .align = 8, .offset = sl};
    /* (the slot's width: 8, a half's 2, which is its bits in a float
       register, not a float or double a word reads back) */
    int width = 8;
    if (!vd && codegen_type_is_float(c, t) && codegen_type_size(c, t) == 2)
        width = 2;
    uint32_t lf = walk_label_new_t<Target>(e), lj = walk_label_new_t<Target>(e);
    CodegenValue v{};
    int r = 0;

    if (x->b && walk_expression_is_constant_t<Target>(e, x->a) &&
        !walk_branch_entry_check_t<Target>(c, x->b) &&
        !walk_branch_entry_check_t<Target>(c, x->c)) {
        CodegenValue k = walk_value_emit_t<Target>(e, x->a);
        if (k.kind == CodegenValueConstant) {
            uint32_t selected = 0;
            if (k.integer) {
                selected = x->b;
            } else {
                selected = x->c;
            }
            return walk_value_emit_t<Target>(e, selected);
        }
        walk_value_free_t<Target>(e, &k);
    }
    if (!vd)
        walk_scalar_check_t<Target>(e, n, t);
    if (!x->b) {
        CodegenValue a = walk_value_emit_t<Target>(e, x->a);
        int ra = walk_value_to_register_t<Target>(e, &a);

        Target::op_store(e, ra, &l, 8);
        a = walk_value_convert_t<Target>(
            e, a, ast_node(c, x->a)->ty,
            codegen_type_primitive(cc::AstTypeKind::Bool));
        Target::op_brz(e, a, 4, false, lf);
        Target::op_jump(e, lj);
    } else {
        int k = -1;

        /* a condition known here (after inlining, or from its form): one arm only, as
		   clang -O2 (an error() call or a link_error in the other is gone) */
        if (!(e->unit->node_flags[x->b] & CodegenNodeHasLabel) &&
            !(e->unit->node_flags[x->c] & CodegenNodeHasLabel)) {
            cc::Value kc{};

            k = codegen_condition_fold(e, x->a);
            if (k < 0 && cc::eval(c, x->a, &kc) &&
                kc.kind == cc::ValueKind::Integer)
                k = kc.i !=
                    0; /* (sizeof(t) == sizeof(t[1]) && ...: the kernel's _IOC_TYPECHECK) */
            if (k < 0 && !codegen_expression_has_side_effects(c, x->a) &&
                walk_expression_is_constant_t<Target>(e, x->a)) {
                CodegenValue kv = walk_value_convert_t<Target>(
                    e, walk_value_emit_t<Target>(e, x->a),
                    ast_node(c, x->a)->ty,
                    codegen_type_primitive(cc::AstTypeKind::Bool));

                if (kv.kind == CodegenValueConstant) {
                    k = static_cast<int>(kv.integer != 0);
                } else {
                    k = (walk_value_free_t<Target>(e, &kv), -1);
                }
            }
        }
        if (k >= 0) {
            uint32_t selected_2 = 0;
            if (k) {
                selected_2 = x->b;
            } else {
                selected_2 = x->c;
            }
            v = walk_value_emit_t<Target>(e, selected_2);
            if (vd)
                return walk_value_free_t<Target>(e, &v),
                       codegen_value_constant(0);
            if (v.kind == CodegenValueConstant &&
                codegen_type_is_integer(
                    c, t)) /* (stays a constant: an asm "i" operand) */
                return codegen_value_constant(
                    codegen_integer_truncate(c, v.integer, t));
            r = walk_value_to_register_t<Target>(e, &v);
            Target::op_store(e, r, &l, width);
            Target::op_tfree(e, r);
            r = walk_register_temporary_new_t<Target>(e, t);
            Target::op_load(e, r, &l, width, false);
            return walk_value_from_register_t<Target>(r);
        }
        walk_state_get_t<Target>(e)->condition_jumped = false;
        walk_condition_emit_t<Target>(e, x->a, false, lf);
        if (walk_state_get_t<Target>(e)
                ->condition_jumped) { /* (false whatever its operands: b is dead) */
            walk_state_get_t<Target>(e)->condition_jumped = false;
        } else {
            v = walk_value_emit_t<Target>(e, x->b);
            if (vd) {
                walk_value_free_t<Target>(e, &v);
            } else {
                r = walk_value_to_register_t<Target>(e, &v);
                Target::op_store(e, r, &l, width);
                Target::op_tfree(e, r);
            }
            Target::op_jump(e, lj);
        }
    }
    walk_label_place_t<Target>(e, lf);
    v = walk_value_emit_t<Target>(e, x->c);
    if (vd) {
        walk_value_free_t<Target>(e, &v);
    } else {
        r = walk_value_to_register_t<Target>(e, &v);
        Target::op_store(e, r, &l, width);
        Target::op_tfree(e, r);
    }
    walk_label_place_t<Target>(e, lj);
    if (vd)
        return codegen_value_constant(0);
    r = walk_register_temporary_new_t<Target>(e, t);
    Target::op_load(e, r, &l, width, false);
    return walk_value_from_register_t<Target>(r);
}

/* l's value in a new register (l and its register stay) */
template <class Target>
CodegenValue walk_lvalue_reload_t(CodegenContext *e, const CodegenLvalue *l,
                                  cc::AstQualifiedType t)
{
    int r = 0;

    if (l->is_bitfield) {
        e->volatile_untag_depth +=
            (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) != 0;
        CodegenValue v = walk_bitfield_load_t<Target>(e, l, t);

        e->volatile_untag_depth -=
            (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) != 0;
        return v;
    }
    if (walk_type_is_in_memory_t<Target>(e, t)) {
        /* the object's address in a new register (l keeps its own) */
        CodegenLvalue t2 = *l;

        if (t2.kind == CodegenLvalueRegister) {
            t2.register_number = static_cast<uint8_t>(Target::op_treg(e));
            Target::op_mov(e, t2.register_number, l->register_number);
        }
        if ((cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) &&
            walk_value_is_computed(e->compile_context, t))
            return walk_volatile_value_load_t<Target>(e, &t2, t);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &t2));
    }
    r = walk_register_temporary_new_t<Target>(e, t);
    e->volatile_untag_depth +=
        (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) != 0;
    {
        codegen::WalkAliasAccess alias(e, l, t);

        Target::op_load(e, r, l,
                        walk_type_size_t<Target>(e->compile_context, t),
                        walk_type_is_signed_t<Target>(e->compile_context, t));
    }
    e->volatile_untag_depth -=
        (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) != 0;
    return walk_value_from_register_t<Target>(r);
}

/* the bytes of the object at v (type t, held by address) into l; l's address is the value,
   or v's when l is volatile and t is computed with: it is not read again */
template <class Target>
CodegenValue walk_lvalue_store_memory_t(CodegenContext *e, CodegenLvalue *l,
                                        cc::AstQualifiedType t, CodegenValue v)
{
    int rs = walk_value_to_register_t<Target>(e, &v);
    const bool is_volatile =
        (cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) != 0;

    if (l->is_bitfield) {
        e->volatile_untag_depth += is_volatile;
        walk_bitfield_store_t<Target>(e, l, t, rs);
        e->volatile_untag_depth -= is_volatile;
        /* the value is the field's: the low bits of the one at rs */
        CodegenLvalue low = {.kind = CodegenLvalueRegister,
                             .register_number = static_cast<uint8_t>(rs),
                             .is_bitfield = l->is_bitfield,
                             .is_signed = l->is_signed,
                             .align = 8,
                             .width = l->width};
        CodegenValue result = walk_bitfield_load_t<Target>(e, &low, t);
        Target::op_tfree(e, rs);
        walk_lvalue_free_t<Target>(e, l);
        return result;
    }
    int rd = Target::op_laddr(e, l);

    if (codegen_type_is_record(e->compile_context, t) &&
        (ast_type(e->compile_context, t)->flags & cc::AstTypeFlagAtomic)) {
        int size = walk_atomic_record_size_t<Target>(e, t);
        uint64_t payload = codegen_type_size(
            e->compile_context,
            cc::ast_qualified_type(ast_type(e->compile_context, t)->n, 0));
        CodegenLvalue tmp = {
            .kind = CodegenLvalueFrame,
            .align = static_cast<uint32_t>(size),
            .offset = walk_slot_temporary_t<Target>(
                e, static_cast<uint64_t>(size), static_cast<uint32_t>(size))};
        int snapshot = Target::op_laddr(e, &tmp);
        int value = 0;

        /* Padding belongs to the atomic representation, not the RHS object. */
        Target::op_zero(e, snapshot, static_cast<uint64_t>(size));
        Target::op_copy(e, snapshot, rs, payload);
        Target::op_tfree(e, rs);
        value = Target::op_treg(e);
        Target::op_load(e, value, &tmp, size, false);
        Target::op_atomic(e, WalkAtomicStore, size, rd, value, -1);
        Target::op_tfree(e, value);
        Target::op_tfree(e, rd);
        /* Assignment yields the stored value even if another writer changes l. */
        return walk_value_from_register_t<Target>(snapshot);
    }
    if (codegen_type_is_vector(e->compile_context, t))
        codegen_copied_vector_set(e, t, v.align_log2, l->align);
    WalkVolatileCopy target(e, false, is_volatile);
    Target::op_copy(e, rd, rs, codegen_type_size(e->compile_context, t));
    e->copied_vector = 0;
    if (is_volatile && walk_value_is_computed(e->compile_context, t)) {
        Target::op_tfree(e, rd);
        return walk_value_from_register_t<Target>(rs);
    }
    Target::op_tfree(e, rs);
    return walk_value_from_register_t<Target>(rd);
}

/* the type l op r is computed in, for l of type lt op= r of type rt */
template <class Target>
static cc::AstQualifiedType walk_operation_type_t(cc::Unit *c, int op,
                                                  cc::AstQualifiedType lt,
                                                  cc::AstQualifiedType rt)
{
    cc::AstQualifiedType pl = 0;
    if (walk_type_size_t<Target>(c, lt) >= 4) {
        pl = lt;
    } else {
        pl = codegen_type_primitive(cc::AstTypeKind::Int);
    }

    if (codegen_type_is_bitint_big(c, lt) ||
        codegen_type_is_bitint_big(c, rt)) {
        if (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater)
            return lt;
        unsigned lb = 0;
        if (codegen_type_is_bitint_big(c, lt)) {
            lb = ast_type(c, lt)->n;
        } else {
            lb = static_cast<unsigned>(codegen_type_size(c, lt)) * 8;
        }
        unsigned rb = 0;
        if (codegen_type_is_bitint_big(c, rt)) {
            rb = ast_type(c, rt)->n;
        } else {
            rb = static_cast<unsigned>(codegen_type_size(c, rt)) * 8;
        }
        if (rb > lb || (rb == lb && !walk_type_is_signed_t<Target>(c, rt))) {
            return rt;
        }
        return lt;
    }

    if (codegen_type_is_float(c, lt) || codegen_type_is_float(c, rt)) {
        if (!codegen_type_is_float(c, lt) ||
            (codegen_type_is_float(c, rt) &&
             ast_type_kind(c, rt) > ast_type_kind(c, lt))) {
            return rt;
        }
        return lt;
    }
    if (op == lex::LexTokenLessLess || op == lex::LexTokenGreaterGreater)
        return pl;
    if (walk_type_size_t<Target>(c, rt) > walk_type_size_t<Target>(c, pl) ||
        (walk_type_size_t<Target>(c, rt) == walk_type_size_t<Target>(c, pl) &&
         !walk_type_is_signed_t<Target>(c, rt)))
        return rt;
    return pl;
}

/* Compound assignments reload their lvalue directly instead of through
 * walk_value_emit. Normalize that snapshot before arithmetic sees ABI padding. */
template <class Target>
static CodegenValue walk_bitint_value_normalize_t(CodegenContext *e,
                                                  CodegenValue v,
                                                  cc::AstQualifiedType t)
{
    cc::Unit *c = e->compile_context;
    {
        unsigned bits = ast_type(c, t)->n;

        if (bits > 64)
            return Target::op_wbitint(e, v, bits, codegen_type_is_signed(c, t));
        if (v.kind == CodegenValueConstant)
            return walk_value_constant_t<Target>(c, v.integer, t);
        if (bits < 64) {
            v = Target::op_bin(e, lex::LexTokenLessLess, 8, false, v,
                               codegen_value_constant(64 - bits));
            v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8,
                               codegen_type_is_signed(c, t), v,
                               codegen_value_constant(64 - bits));
        }
    }
    return v;
}

/* x = y, x op= y: the value stored */
template <class Target>
static CodegenValue walk_assignment_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    uint32_t as = 0;
    int64_t ak = 0;
    bool ael = !x->aux && walk_array_element_of_t<Target>(e, x->a, &as, &ak);
    CodegenValue v = walk_assignment_emit_inner_t<Target>(e, n);
    WalkState *state = e->walk_state;

    cc::Value cv{};

    if (ael && state->array_element_count < 16 &&
        (v.kind == CodegenValueConstant ||
         (cc::eval(c, x->b, &cv) && cv.kind == cc::ValueKind::Integer))) {
        int i = state->array_element_count++;

        state->array_elements[i].symbol = as,
        state->array_elements[i].generation = state->generation,
        state->array_elements[i].instance = state->instance;
        state->array_elements[i].index = ak,
        state->array_elements[i].value = codegen_integer_truncate(
            c, v.kind == CodegenValueConstant ? v.integer : cv.i,
            ast_node(c, x->a)->ty);
    }
    return v;
}

template <class Target>
static CodegenValue walk_assignment_emit_inner_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    cc::AstQualifiedType lt = ast_node(c, x->a)->ty;
    CodegenLvalue l{};
    CodegenValue v{};

    walk_scalar_check_t<Target>(e, x->a, lt);
    if (walk_type_is_in_memory_t<Target>(e, lt) && !x->aux) {
        /* the bytes of the right side's object, then the left's address as the value */
        CodegenValue s = walk_value_emit_t<Target>(e, x->b);

        l = walk_lvalue_emit_t<Target>(e, x->a);
        /* a volatile right side (a complex volatile taken whole into a temporary): its
           bytes are read as volatile accesses, as clang's two loads */
        WalkVolatileCopy source(e, walk_volatile_object(c, x->b), false);
        return walk_lvalue_store_memory_t<Target>(e, &l, lt, s);
    }
    if (x->aux && (ast_type(c, lt)->flags & cc::AstTypeFlagAtomic)) [[unlikely]]
        return walk_atomic_read_modify_write_t<Target>(e, n);
    if (x->aux && codegen_type_is_vector(c, lt)) [[unlikely]] {
        /* v op= w: the right side first, the lanes into a temporary, its bytes into v */
        cc::AstQualifiedType rt = ast_node(c, x->b)->ty;
        CodegenValue b = walk_value_emit_t<Target>(e, x->b), a{};

        l = walk_lvalue_emit_t<Target>(e, x->a);
        a = walk_lvalue_reload_t<Target>(e, &l, lt);
        v = walk_vector_lanes_emit_t<Target>(e, x->aux, lt, a, rt, b, lt,
                                             false);
        return walk_lvalue_store_memory_t<Target>(e, &l, lt, v);
    }
    if (!x->aux) {
        v = walk_value_emit_t<Target>(e, x->b);
        l = walk_lvalue_emit_t<Target>(e, x->a);
    } else {
        cc::AstQualifiedType rt = ast_node(c, x->b)->ty;
        CodegenValue a{}, b{};

        /* as clang: the right side first, then the left's address and value */
        b = walk_value_emit_t<Target>(e, x->b);
        if ((x->aux == lex::LexTokenLessLess ||
             x->aux == lex::LexTokenGreaterGreater) &&
            (walk_type_is_wide_t<Target>(c, rt) ||
             codegen_type_is_bitint_big(c, rt))) {
            b = walk_value_convert_t<Target>(
                e, b, rt, codegen_type_primitive(cc::AstTypeKind::Int));
            rt = codegen_type_primitive(cc::AstTypeKind::Int);
        }
        if (b.kind == CodegenValueRegister &&
            walk_temporaries_are_short_t<Target>(e, rt)) {
            int64_t sl = walk_slot_temporary_t<Target>(e, 8, 8);
            CodegenLvalue t = {
                .kind = CodegenLvalueFrame, .align = 8, .offset = sl};

            Target::op_store(e, b.register_number, &t, 8);
            Target::op_tfree(e, b.register_number);
            l = walk_lvalue_emit_t<Target>(e, x->a);
            a = walk_lvalue_reload_t<Target>(e, &l, lt);
            b.register_number = static_cast<uint8_t>(
                walk_register_temporary_new_t<Target>(e, rt));
            Target::op_load(e, b.register_number, &t, 8, false);
        } else {
            l = walk_lvalue_emit_t<Target>(e, x->a);
            a = walk_lvalue_reload_t<Target>(e, &l, lt);
        }
        if (codegen_type_is_bitint(c, lt) && !codegen_type_is_bitint_big(c, lt))
            a = walk_bitint_value_normalize_t<Target>(e, a, lt);
        if (codegen_type_is_pointer(c, lt) &&
            codegen_type_is_pointer_to_vla(c, lt)) {
            v = walk_pointer_add_vla_t<Target>(e, a, b, rt, lt,
                                               x->aux == lex::LexTokenMinus);
        } else if (codegen_type_is_pointer(c, lt)) {
            v = walk_pointer_add_t<Target>(
                e, a, b, rt,
                common::nonzero_or<int64_t>(
                    static_cast<int64_t>(
                        codegen_type_size(c, ast_type(c, lt)->base)),
                    1),
                x->aux == lex::LexTokenMinus);
        } else {
            cc::AstQualifiedType ct =
                walk_operation_type_t<Target>(c, x->aux, lt, rt);

            a = walk_value_convert_t<Target>(e, a, lt, ct);
            if (x->aux != lex::LexTokenLessLess &&
                x->aux != lex::LexTokenGreaterGreater)
                b = walk_value_convert_t<Target>(
                    e, b, rt, ct); /* (a shift count stays as it is) */
            v = walk_value_convert_t<Target>(
                e, walk_arithmetic_emit_t<Target>(e, x->aux, ct, a, b), ct, lt);
        }
    }
    if (walk_type_is_in_memory_t<Target>(e, lt))
        return walk_lvalue_store_memory_t<Target>(e, &l, lt, v);
    {
        int r = walk_value_to_register_t<Target>(e, &v);

        walk_lvalue_store_register_t<Target>(e, &l, lt, r);
        if (ast_type(c, lt)->flags & cc::AstTypeFlagAtomic) [[unlikely]]
            Target::op_atomic(e, WalkAtomicFence, 8, -1, -1,
                              -1); /* a sequentially consistent store */
        if (l.is_bitfield) {
            /* the value is the field's (truncated to its width) */
            v = walk_bitfield_stored_value_t<Target>(e, &l, lt, r);
            walk_lvalue_free_t<Target>(e, &l);
            return v;
        }
        walk_lvalue_free_t<Target>(e, &l);
        return walk_value_from_register_t<Target>(r);
    }
}

/* a ++ or -- of the value a of type t: the new value */
template <class Target>
static CodegenValue walk_increment_value_t(CodegenContext *e,
                                           cc::AstQualifiedType t, bool dec,
                                           CodegenValue a)
{
    cc::Unit *c = e->compile_context;

    if (ast_type_kind(c, t) == cc::AstTypeKind::Bool) {
        /* ++ gives 1; -- gives a - 1 != 0, which is !a */
        if (!dec) {
            walk_value_free_t<Target>(e, &a);
            return codegen_value_constant(1);
        }
        return Target::op_cmp(e, lex::LexTokenEqualEqual, 4, false, a,
                              codegen_value_constant(0));
    }
    if (codegen_type_is_pointer(c, t) && codegen_type_is_pointer_to_vla(c, t))
        return walk_pointer_add_vla_t<Target>(e, a, codegen_value_constant(1),
                                              e->compile_context->t_ptrdiff, t,
                                              dec);
    if (codegen_type_is_pointer(c, t))
        return walk_pointer_offset_t<Target>(
            e, a,
            codegen_value_constant(common::nonzero_or<int64_t>(
                static_cast<int64_t>(
                    codegen_type_size(c, ast_type(c, t)->base)),
                1)),
            dec);
    return walk_arithmetic_emit_t<Target>(
        e, dec ? lex::LexTokenMinus : lex::LexTokenPlus, t, a,
        codegen_type_is_float(c, t)
            ? walk_value_convert_t<Target>(
                  e, codegen_value_constant(1),
                  codegen_type_primitive(cc::AstTypeKind::Int), t)
            : codegen_value_constant(1));
}

/*
 * x op= y, ++x, x++ ... on an _Atomic x: one compare-and-swap loop.  The
 * operator's usual code runs on a copy in a frame slot (so it is the same
 * for every type), y evaluated once before the loop:
 *   old = load [p]
 * top: slot = old;  new = slot op y;  slot = new
 *   got = CAS([p], old, slot's bits);  if got != old: old = got, to top
 */
template <class Target>
static CodegenValue walk_atomic_read_modify_write_t(CodegenContext *e,
                                                    uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    bool asg = x->op == cc::AstNodeKind::Assign,
         post = x->op == cc::AstNodeKind::PostIncrement ||
                x->op == cc::AstNodeKind::PostDecrement;
    bool dec = x->op == cc::AstNodeKind::PreDecrement ||
               x->op == cc::AstNodeKind::PostDecrement;
    cc::AstQualifiedType lt = ast_node(c, x->a)->ty,
                         rt = asg ? ast_node(c, x->b)->ty : lt;
    int sz = walk_type_size_t<Target>(c, lt), ra = 0, o = 0, res = -1,
        oldr = -1;
    CodegenLvalue l{}, bs = {.kind = CodegenLvalueFrame, .align = 8},
                       s = {.kind = CodegenLvalueFrame, .align = 8};
    uint32_t top = walk_label_new_t<Target>(e),
             done = walk_label_new_t<Target>(e);

    if (walk_type_is_in_memory_t<Target>(e, lt) ||
        (asg && walk_type_is_in_memory_t<Target>(e, rt)) ||
        (sz != 1 && sz != 2 && sz != 4 && sz != 8))
        walk_unsupported_fail(e, n, "this operation on an _Atomic object");
    if (asg) {
        CodegenValue b = walk_value_emit_t<Target>(e, x->b);
        int rb = walk_value_to_register_t<Target>(e, &b);

        bs.offset = walk_slot_temporary_t<Target>(e, 8, 8);
        Target::op_store(e, rb, &bs, 8);
        Target::op_tfree(e, rb);
    }
    l = walk_lvalue_emit_t<Target>(e, x->a);
    if (l.is_bitfield)
        walk_unsupported_fail(e, n, "an _Atomic bit-field");
    ra = Target::op_laddr(e, &l);
    s.offset = walk_slot_temporary_t<Target>(e, 8, 8);
    o = Target::op_atomic(e, WalkAtomicLoad, sz, ra, -1, -1);
    walk_label_place_t<Target>(e, top);
    Target::op_store(e, o, &s, sz);
    {
        CodegenValue a = walk_lvalue_reload_t<Target>(e, &s, lt), v{};
        int r = 0, nw = 0, got = 0;

        if (post) {
            CodegenValue ov = walk_lvalue_reload_t<Target>(e, &s, lt);

            oldr = walk_value_to_register_t<Target>(e, &ov);
        }
        if (asg) {
            CodegenValue b = walk_value_from_register_t<Target>(
                walk_register_temporary_new_t<Target>(e, rt));

            Target::op_load(e, b.register_number, &bs, 8, false);
            if (codegen_type_is_pointer(c, lt) &&
                codegen_type_is_pointer_to_vla(c, lt)) {
                v = walk_pointer_add_vla_t<Target>(
                    e, a, b, rt, lt, x->aux == lex::LexTokenMinus);
            } else if (codegen_type_is_pointer(c, lt)) {
                v = walk_pointer_add_t<Target>(
                    e, a, b, rt,
                    common::nonzero_or<int64_t>(
                        static_cast<int64_t>(
                            codegen_type_size(c, ast_type(c, lt)->base)),
                        1),
                    x->aux == lex::LexTokenMinus);
            } else {
                cc::AstQualifiedType ct =
                    walk_operation_type_t<Target>(c, x->aux, lt, rt);

                a = walk_value_convert_t<Target>(e, a, lt, ct);
                if (x->aux != lex::LexTokenLessLess &&
                    x->aux != lex::LexTokenGreaterGreater)
                    b = walk_value_convert_t<Target>(e, b, rt, ct);
                v = walk_value_convert_t<Target>(
                    e, walk_arithmetic_emit_t<Target>(e, x->aux, ct, a, b), ct,
                    lt);
            }
        } else {
            v = walk_increment_value_t<Target>(e, lt, dec, a);
        }
        r = walk_value_to_register_t<Target>(e, &v);
        Target::op_store(e, r, &s, sz);
        nw = Target::op_treg(e);
        Target::op_load(e, nw, &s, sz, false);
        got = Target::op_atomic(e, WalkAtomicCompareExchange, sz, ra, nw, o);
        Target::op_tfree(e, nw);
        Target::op_cmpbr(e, lex::LexTokenEqualEqual, 8, false,
                         walk_value_from_register_t<Target>(got),
                         walk_value_from_register_t<Target>(o), done);
        Target::op_tkeep(e, got);
        Target::op_tkeep(e, o);
        Target::op_mov(e, o, got);
        Target::op_tfree(e, got);
        Target::op_tfree(e, r);
        if (oldr >= 0)
            Target::op_tfree(e, oldr);
        Target::op_jump(e, top);
        walk_label_place_t<Target>(e, done);
        if (post) {
            res = oldr;
        } else {
            res = r;
        }
        Target::op_tkeep(e, res);
    }
    Target::op_tfree(e, o);
    Target::op_tfree(e, ra);
    walk_lvalue_free_t<Target>(e, &l);
    return walk_value_from_register_t<Target>(res);
}

/* ++x, x++, --x, x-- */
template <class Target>
static CodegenValue walk_increment_emit_t(CodegenContext *e, uint32_t n)
{
    return walk_increment_emit_kept_t<Target>(e, n, nullptr);
}

/* ++x, --x (and x++, x--); kept: for ++x and --x of a scalar in a register, x's lvalue, kept for the caller
   (C++: ++x is x, an lvalue; 0 kind when it is not kept), the value none */
template <class Target>
static CodegenValue walk_increment_emit_kept_t(CodegenContext *e, uint32_t n,
                                               CodegenLvalue *kept)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    cc::AstQualifiedType t = ast_node(c, x->a)->ty;
    bool post = x->op == cc::AstNodeKind::PostIncrement ||
                x->op == cc::AstNodeKind::PostDecrement,
         dec = x->op == cc::AstNodeKind::PreDecrement ||
               x->op == cc::AstNodeKind::PostDecrement;
    int64_t d = 0;
    if (codegen_type_is_pointer(c, t)) {
        d = static_cast<int64_t>(codegen_type_size(c, ast_type(c, t)->base));
    } else {
        d = 1;
    }
    cc::AstQualifiedType ot = 0;
    if (codegen_type_is_pointer(c, t)) {
        ot = codegen_word_type(e->compile_context);
    } else {
        ot = t;
    }
    CodegenLvalue l{};
    CodegenValue old = {.kind = 0}, nv{};
    int r = 0;

    (void)d, (void)ot;
    walk_scalar_check_t<Target>(e, x->a, t);
    if (ast_type(c, t)->flags & cc::AstTypeFlagAtomic) [[unlikely]]
        return walk_atomic_read_modify_write_t<Target>(e, n);
    l = walk_lvalue_emit_t<Target>(e, x->a);
    if (post && walk_type_is_in_memory_t<Target>(e, t)) {
        /* the old value of an object held by address: a copy */
        CodegenLvalue cp = {
            .kind = CodegenLvalueFrame,
            .align = codegen_type_alignment(c, t),
            .offset = walk_slot_temporary_t<Target>(
                e, codegen_type_size(c, t), codegen_type_alignment(c, t))};

        cc::AstQualifiedType kept_type = cc::ast_type_unqualified(t);
        old = walk_lvalue_store_memory_t<Target>(
            e, &cp, kept_type, walk_lvalue_reload_t<Target>(e, &l, t));
        nv = walk_increment_value_t<Target>(
            e, t, dec, walk_lvalue_reload_t<Target>(e, &cp, kept_type));
    } else {
        nv = walk_lvalue_reload_t<Target>(e, &l, t);
        if (post) {
            /* One lvalue read supplies both results. The arithmetic consumes
			 * its register, so keep the old value and increment a typed copy.
			 */
            old = nv;
            int copy = walk_register_temporary_new_t<Target>(e, t);

            Target::op_mov(e, copy, walk_value_to_register_t<Target>(e, &nv));
            nv = walk_value_from_register_t<Target>(copy);
        }
        nv = walk_increment_value_t<Target>(e, t, dec, nv);
    }
    if (walk_type_is_in_memory_t<Target>(e, t)) {
        nv = walk_lvalue_store_memory_t<Target>(e, &l, t, nv);
        if (post) {
            walk_value_free_t<Target>(e, &nv);
            return old;
        }
        return nv;
    }
    r = walk_value_to_register_t<Target>(e, &nv);
    walk_lvalue_store_register_t<Target>(e, &l, t, r);
    if (kept && !post && !l.is_bitfield) {
        Target::op_tfree(e, r);
        *kept = l;
        return codegen_value_constant(0);
    }
    if (l.is_bitfield && !post) {
        nv = walk_bitfield_stored_value_t<Target>(e, &l, t, r);
        walk_lvalue_free_t<Target>(e, &l);
        return nv;
    }
    walk_lvalue_free_t<Target>(e, &l);
    if (post) {
        Target::op_tfree(e, r);
        return old;
    }
    return walk_value_from_register_t<Target>(r);
}

template <class Target>
static CodegenValue walk_unary_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    uint32_t operand = em_double_unary(e, n);
    CodegenValue a{};

    if (operand)
        return walk_value_emit_t<Target>(e, operand);
    if (codegen_type_is_vector(c, x->ty)) [[unlikely]] {
        a = walk_value_emit_t<Target>(e, x->a);
        if (x->aux == lex::LexTokenPlus)
            return a;
        return walk_vector_lanes_emit_t<Target>(
            e, x->aux, ast_node(c, x->a)->ty, a, ast_node(c, x->a)->ty,
            codegen_value_constant(0), x->ty, true);
    }
    if (x->aux == lex::LexTokenExclamation) {
        /* !call() with the call folded or inlined to a constant (!__builtin_strcmp(op, "<")):
		   the constant; else as a condition */
        uint32_t tc = x->a;

        while (ast_node(c, tc)->op == cc::AstNodeKind::Cast &&
               ast_node(c, tc)->a)
            tc = ast_node(c, tc)->a;
        if ((ast_node(c, tc)->op == cc::AstNodeKind::Call ||
             (!codegen_expression_has_side_effects(c, x->a) &&
              walk_expression_is_constant_t<Target>(e, x->a)) ||
             ast_node(c, tc)->op == cc::AstNodeKind::Unary) &&
            !codegen_type_is_float(c, ast_node(c, x->a)->ty) &&
            !walk_type_is_in_memory_t<Target>(e, ast_node(c, x->a)->ty)) {
            CodegenValue v = walk_value_emit_t<Target>(e, x->a);

            if (v.kind == CodegenValueConstant)
                return codegen_value_constant(v.integer == 0);
            if (v.kind == CodegenValueAddress)
                return walk_value_free_t<Target>(e, &v),
                       codegen_value_constant(0);
            v = walk_value_convert_t<Target>(
                e, v, ast_node(c, x->a)->ty,
                codegen_type_primitive(cc::AstTypeKind::Bool));
            return walk_arithmetic_emit_t<Target>(
                e, lex::LexTokenCaret,
                codegen_type_primitive(cc::AstTypeKind::Int),
                walk_value_convert_t<Target>(
                    e, v, codegen_type_primitive(cc::AstTypeKind::Bool),
                    codegen_type_primitive(cc::AstTypeKind::Int)),
                codegen_value_constant(1));
        }
        return walk_condition_value_t<Target>(e, n);
    }
    walk_scalar_check_t<Target>(e, n, x->ty);
    a = walk_value_emit_t<Target>(e, x->a);
    if (x->aux == lex::LexTokenPlus)
        return a;
    if (codegen_type_is_float(c, x->ty))
        return Target::op_fneg(e, x->ty, a);
    if (codegen_type_is_bitint_big(c, x->ty)) {
        I128 selected = 0;
        if (x->aux == lex::LexTokenMinus) {
            selected = 0;
        } else {
            selected = -1;
        }
        return Target::op_bigbin(
            e,
            x->aux == lex::LexTokenMinus ? lex::LexTokenMinus
                                         : lex::LexTokenCaret,
            x->ty, Target::op_bigconst(e, x->ty, nullptr, selected), a);
    }
    if (walk_type_is_wide_t<Target>(c, x->ty))
        return Target::op_wun(e, x->aux, a);
    if (a.kind == CodegenValueConstant) {
        I128 selected_2 = 0;
        if (x->aux == lex::LexTokenMinus) {
            selected_2 = -a.integer;
        } else {
            selected_2 = ~a.integer;
        }
        return walk_value_constant_t<Target>(c, selected_2, x->ty);
    }
    {
        CodegenValue v = Target::op_un(
            e, x->aux, walk_operation_width_t<Target>(c, x->ty), a);

        if (walk_type_size_t<Target>(c, x->ty) < 4)
            Target::op_ext(e, v.register_number,
                           walk_type_size_t<Target>(c, x->ty),
                           walk_type_is_signed_t<Target>(c, x->ty));
        return v;
    }
}

/* ---------------- calls ---------------- */

/* v (of type t) into the argument a's slot: a scalar extended, a record's bytes */
template <class Target>
static void walk_argument_slot_store_t(CodegenContext *e, WalkArgument *a,
                                       cc::AstQualifiedType t, CodegenValue v)
{
    cc::Unit *c = e->compile_context;
    CodegenLvalue l{};

    uint64_t size_2 = 0;
    if (a->size > 8) {
        size_2 = (a->size + 7) & ~static_cast<uint64_t>(7);
    } else {
        size_2 = 8;
    }
    a->slot = walk_slot_temporary_t<Target>(e, size_2, a->align);
    l = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueFrame, .align = 8,
                    .offset = a->slot);
    if (walk_type_is_in_memory_t<Target>(e, t)) {
        int rs = walk_value_to_register_t<Target>(e, &v),
            rd = Target::op_laddr(e, &l);

        /* (a vector argument is one value: promotable) */
        if (codegen_type_is_vector(c, t))
            codegen_copied_vector_set(e, t, v.align_log2, l.align);
        if (a->size)
            Target::op_copy(e, rd, rs, a->size);
        e->copied_vector = 0;
        Target::op_tfree(e, rs);
        Target::op_tfree(e, rd);
        return;
    }
    {
        int r = walk_value_to_register_t<Target>(e, &v);

        if (walk_type_size_t<Target>(c, t) < 4 && !codegen_type_is_float(c, t))
            Target::op_ext(e, r, walk_type_size_t<Target>(c, t),
                           walk_type_is_signed_t<Target>(c, t));
        Target::op_store(e, r, &l, 8);
        Target::op_tfree(e, r);
    }
}

/* fabs(x) and fabsf(x) of the C library: the sign bit cleared, as clang's
   library builtin (VIR only) */
template <class Target>
static bool walk_fabs_call_t(CodegenContext *e, uint32_t n, uint32_t s,
                             CodegenValue *out)
{
    {
        cc::Unit *c = e->compile_context;
        const cc::Node *x = ast_node(c, n);
        uint32_t id = c->syms[s].name;

        if (x->c != 1 || c->syms[s].body ||
            c->syms[s].sc == cc::AstStorageClass::Static ||
            !e->unit->options->opt || e->unit->options->no_builtin ||
            codegen_symbol_attributes(c, s)->asmname)
            return false;
        cc::AstQualifiedType at = ast_node(c, c->lists[x->b])->ty;
        bool single = codegen_identifier_is(id, "fabsf");

        if (!single && !codegen_identifier_is(id, "fabs"))
            return false;
        cc::AstTypeKind wanted = cc::AstTypeKind::Double;

        if (single)
            wanted = cc::AstTypeKind::Float;
        if (ast_type_kind(c, at) != wanted || ast_type_kind(c, x->ty) != wanted)
            return false;
        *out = Target::op_fabs(e, x->ty,
                               walk_value_emit_t<Target>(e, c->lists[x->b]));
        return true;
    }
}

/* f((double)x) for x a float and f floor, ceil, ... (exact in float): fN in float
   (clang -O2's shrinking of library calls): FN_* + 1, 0 when not */
template <class Target>
static int walk_library_call_shrink_t(CodegenContext *e, uint32_t n, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n), *a = nullptr;
    uint32_t id = c->syms[s].name;

    if (x->c != 1 || c->syms[s].sc == cc::AstStorageClass::Static ||
        ast_type_kind(c, ast_node(c, n)->ty) != cc::AstTypeKind::Double ||
        !e->unit->options->opt || codegen_symbol_attributes(c, s)->asmname ||
        e->unit->options->no_builtin)
        return 0; /* (an asm-renamed floor is not the library's) */
    a = ast_node(c, c->lists[x->b]);
    if (a->op != cc::AstNodeKind::Cast ||
        ast_type_kind(c, a->ty) != cc::AstTypeKind::Double ||
        ast_type_kind(c, ast_node(c, a->a)->ty) != cc::AstTypeKind::Float)
        return 0;
    /* (CodegenLibraryFloorf and those behind it) */
    constexpr std::array<std::string_view, 7> names = {
        "floor", "ceil", "trunc", "round", "rint", "nearbyint", "fabs"};
    static_assert(CodegenLibraryFabsf - CodegenLibraryFloorf + 1 ==
                  names.size());
    for (uint32_t i = 0; i < names.size(); i++)
        if (codegen_identifier_is_equal(id, names[i].data(), names[i].size()))
            return CodegenLibraryFloorf + 1 + static_cast<int>(i);
    return 0;
}

/* memcpy/memmove/memset (kind) of a constant size up to 64 bytes: inline, as clang (a freestanding vDSO
   has no memcpy); memset only of a constant byte.  The value is the destination, as the call returns. */
template <class Target>
static bool walk_memory_call_inline_t(CodegenContext *e, uint32_t n,
                                      cc::LibraryKind kind, CodegenValue *out)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    cc::Value cv{};
    int64_t limit = 64;

    /* (a vector of several registers copied whole: its bytes) */
    if (kind == cc::LibraryKind::Memcpy && x->c == 3 &&
        cc::eval(c, c->lists[x->b + 2], &cv) &&
        cv.kind == cc::ValueKind::Integer && cv.i > 64 && cv.i <= 512)
        for (uint32_t side = 0; side < 2; side++) {
            uint32_t arg_node = c->lists[x->b + side];

            while (ast_node(c, arg_node)->op == cc::AstNodeKind::Cast &&
                   codegen_type_is_pointer(
                       c, ast_node(c, ast_node(c, arg_node)->a)->ty))
                arg_node = ast_node(c, arg_node)->a;
            if (!codegen_type_is_pointer(c, ast_node(c, arg_node)->ty))
                continue;
            cc::AstQualifiedType pointee =
                ast_type(c, ast_node(c, arg_node)->ty)->base;

            if (codegen_type_is_vector(c, pointee) &&
                static_cast<int64_t>(codegen_type_size(c, pointee)) == cv.i)
                limit = static_cast<int64_t>(cv.i);
        }
    if (!(kind >= cc::LibraryKind::Memcpy && kind <= cc::LibraryKind::Memset) ||
        !(cc::eval(c, c->lists[x->b + 2], &cv) &&
          cv.kind == cc::ValueKind::Integer && cv.i >= 0 && cv.i <= limit) ||
        (kind == cc::LibraryKind::Memset &&
         !(cc::eval(c, c->lists[x->b + 1], &cv) &&
           cv.kind == cc::ValueKind::Integer)))
        return false;
    {
        uint64_t len = 0;
        CodegenValue d = walk_value_emit_t<Target>(e, c->lists[x->b]), v2{};
        int rd = walk_value_to_register_t<Target>(e, &d);

        cc::eval(c, c->lists[x->b + 2], &cv);
        len = static_cast<uint64_t>(cv.i);
        if (kind == cc::LibraryKind::Memset) {
            cc::eval(c, c->lists[x->b + 1], &cv);
            uint64_t byte = static_cast<uint64_t>(cv.i) & 0xff;

            v2 = walk_value_emit_t<Target>(e, c->lists[x->b + 1]);
            walk_value_free_t<Target>(e, &v2);
            if (len && !byte)
                Target::op_zero(e, rd, len);
            /* another byte: the widest stores of it repeated */
            for (uint64_t off = 0; byte && off < len;) {
                int width = 8;

                while (static_cast<uint64_t>(width) > len - off)
                    width /= 2;
                CodegenValue pattern =
                    codegen_value_constant(static_cast<int64_t>(
                        (byte * 0x0101010101010101ull) >> (64 - 8 * width)));
                int r = walk_value_to_register_t<Target>(e, &pattern);
                CodegenLvalue at = {.kind = CodegenLvalueRegister,
                                    .register_number = static_cast<uint8_t>(rd),
                                    .offset = static_cast<int64_t>(off)};

                Target::op_store(e, r, &at, width);
                Target::op_tfree(e, r);
                off += static_cast<uint64_t>(width);
            }
        } else {
            CodegenValue sv = walk_value_emit_t<Target>(e, c->lists[x->b + 1]);
            int rs = walk_value_to_register_t<Target>(e, &sv);

            if (len &&
                kind ==
                    cc::LibraryKind::
                        Memmove) { /* memmove: through a slot (the two may overlap) */
                CodegenLvalue t = {
                    .kind = CodegenLvalueFrame,
                    .align = 8,
                    .offset = walk_slot_temporary_t<Target>(e, len, 8)};
                int rt = Target::op_laddr(e, &t);

                Target::op_copy(e, rt, rs, len);
                Target::op_copy(e, rd, rt, len);
                Target::op_tfree(e, rt);
            } else if (len) {
                /* (memcpy of a vector's bytes -- load<F>, store<F>, bit_pun
                   -- moves one vector value: promotable) */
                for (uint32_t side = 0; side < 2; side++) {
                    uint32_t arg_node = c->lists[x->b + side];

                    /* (the pointer converted to void * for the call) */
                    while (ast_node(c, arg_node)->op == cc::AstNodeKind::Cast &&
                           codegen_type_is_pointer(
                               c, ast_node(c, ast_node(c, arg_node)->a)->ty))
                        arg_node = ast_node(c, arg_node)->a;
                    cc::AstQualifiedType pt = ast_node(c, arg_node)->ty;

                    if (!codegen_type_is_pointer(c, pt))
                        continue;
                    cc::AstQualifiedType pointee = ast_type(c, pt)->base;

                    if (codegen_type_is_vector(c, pointee) &&
                        codegen_type_size(c, pointee) == len)
                        codegen_copied_vector_set(e, pointee, 0, 1);
                }
                Target::op_copy(e, rd, rs, len);
                e->copied_vector = 0;
            }
            Target::op_tfree(e, rs);
        }
        *out = walk_value_from_register_t<Target>(rd);
    }
    return true;
}

/* alloca(n) */
template <class Target>
static CodegenValue walk_alloca_t(CodegenContext *e, uint32_t an)
{
    cc::Unit *c = e->compile_context;
    CodegenValue v = walk_value_convert_t<Target>(
        e, walk_value_emit_t<Target>(e, an), ast_node(c, an)->ty,
        codegen_word_type(e->compile_context));
    const WalkInlineCall *copy = e->walk_state->inline_call;

    /* A constant size in an inlined function's entry block is a static
       object of the caller, as LLVM's inliner makes it: it outlives the
       copy, and a call in a loop reuses it. */
    if (copy && v.kind == CodegenValueConstant && v.integer >= 0 &&
        copy->entry_labels == e->walk_state->label_count) {
        auto size = static_cast<uint64_t>(v.integer);
        if (!size)
            size = 1;
        CodegenLvalue object = {.kind = CodegenLvalueFrame,
                                .align = 16,
                                .offset =
                                    walk_slot_permanent_t<Target>(e, size, 16)};

        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number =
                               (uint8_t)Target::op_laddr(e, &object));
    }
    e->dynamic_frame = true;
    CodegenValue p = Target::op_alloca(e, v);
    /* Preserve this allocation across every currently active VLA scope. */
    if (e->walk_state->vla_count) {
        int sp = Target::op_spget(e);

        for (int i = e->walk_state->inline_call
                         ? e->walk_state->inline_call->vla_base
                         : 0;
             i < e->walk_state->vla_count; ++i) {
            CodegenLvalue saved = {
                .kind = CodegenLvalueFrame,
                .align = 8,
                .offset =
                    walk_local_slot_t<Target>(e, e->walk_state->vla[i]) + 8};
            Target::op_store(e, sp, &saved, 8);
        }
        Target::op_tfree(e, sp);
    }
    return p;
}

/* (not inlined: its argbuf, 3 KB, would be in the frame of every level of
   the expression recursion, walk_value_emit_inner_t's) */
template <class Target>
VNOINLINE static CodegenValue walk_call_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const cc::Node *fx = ast_node(c, x->a);
    cc::AstQualifiedType pt = fx->ty, ft = codegen_type_is_pointer(c, pt)
                                               ? ast_type(c, pt)->base
                                               : pt;
    const cc::Ctype *f = ast_type(c, ft);
    uint32_t ref = 0;
    CodegenValue fn = {.kind = 0};
    /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): filled per argument; zeroing 3 KB at every call costs */
    std::array<WalkArgument, 64> argbuf;
    WalkArgument *args = argbuf.data(), r = {.eightbyte_count = 0};
    bool musttail = x->aux == cc::AstCallMusttail;
    /* (WebAssembly: a call without a prototype passes its arguments as a
       prototype of their promoted types would, as clang: a variadic call's
       are in a buffer, which no K&R definition reads) */
    bool var = (f->flags & cc::AstTypeFlagVariadic) != 0 ||
               ((f->flags & cc::AstTypeFlagNoPrototype) != 0 &&
                !target_is_wasm(c)),
         rec_ = walk_type_is_in_memory_t<Target>(e, f->base);
    CodegenValue mv{};
    uint32_t na =
        x->c; /* the arguments passed (a fortified call drops the object size) */
    /* (this call's, not one of its arguments') */
    int64_t into = e->call_destination;
    e->call_destination = 0;

    /* Keep common calls on the stack; large calls scale with their arity. */
    if (x->c > argbuf.size() &&
        !(args = static_cast<WalkArgument *>(
              malloc(static_cast<size_t>(x->c) * sizeof *args))))
        codegen_fatal_report(e, x->loc, "out of memory");
    if (musttail) {
        codegen_musttail_check(e, n, e->walk_state->function_symbol);
        if (e->walk_state->inline_call || e->walk_state->instance)
            codegen_musttail_refuse(e, "the function is inlined");
        if (!e->walk_state->cleanups.empty())
            codegen_musttail_refuse(e, "an object to destroy after the call");
    }
    if (ast_type_kind(c, f->base) != cc::AstTypeKind::Void)
        walk_scalar_check_t<Target>(e, n, f->base);
    uint32_t direct_sym = 0;
    if ((fx->op == cc::AstNodeKind::Cast &&
         fx->cast_kind() == cc::AstCastKind::FunctionDecay &&
         ast_node(c, fx->a)->op == cc::AstNodeKind::Variable) ||
        (fx->op == cc::AstNodeKind::Address &&
         ast_node(c, fx->a)->op == cc::AstNodeKind::Variable &&
         c->syms[codegen_symbol_canonical(c, ast_node(c, fx->a)->a)].kind ==
             cc::AstSymbolKind::Function)) {
        direct_sym = codegen_symbol_canonical(c, ast_node(c, fx->a)->a);
    } else if (!musttail && fx->op == cc::AstNodeKind::Variable &&
               e->walk_state->constant_generations[fx->a] ==
                   e->walk_state->generation &&
               e->walk_state->constant_values[fx->a].kind ==
                   CodegenValueAddress &&
               !e->walk_state->constant_values[fx->a].integer &&
               reference_kind(
                   e->walk_state->constant_values[fx->a].reference) ==
                   CodegenReferenceSymbol) {
        uint32_t cand = codegen_symbol_canonical(
            c,
            reference_index(e->walk_state->constant_values[fx->a].reference));
        if (c->syms[cand].kind == cc::AstSymbolKind::Function)
            direct_sym = cand;
    }
    /* an unprototyped call of a function this unit defines is a call of that definition, which
       is not variadic: no %al count of vector registers on x86-64, as clang (Dhrystone's
       Proc4();, defined after its caller) */
    if (direct_sym && c->syms[direct_sym].body &&
        !(f->flags & cc::AstTypeFlagVariadic))
        var = false;
    if (direct_sym) {
        uint32_t s = direct_sym;

        // NOLINTNEXTLINE(bugprone-branch-clone): the ways to make a call, in the order they are tried
        if (musttail) {
            /* the call itself: nothing folded, inlined or replaced */
            codegen_reference_note(e,
                                   reference_make(CodegenReferenceSymbol, s));
            ref = reference_make(CodegenReferenceSymbol, s);
        } else if (c->syms[s].kind == cc::AstSymbolKind::Builtin) {
            cc::LibraryKind kind = cc::builtin_library_kind(c->syms[s].val);
            int64_t bi = c->syms[s].val;

            if (kind == cc::LibraryKind::Checked && x->c >= 3) {
                cc::Value ov{}, lv{};
                bool oc = cc::eval(c, c->lists[x->b + x->c - 1], &ov) &&
                          ov.kind == cc::ValueKind::Integer;
                bool lc = x->c >= 4 &&
                          cc::eval(c, c->lists[x->b + x->c - 2], &lv) &&
                          lv.kind == cc::ValueKind::Integer;
                uint64_t selected = 0;
                if (oc) {
                    selected = static_cast<uint64_t>(ov.i);
                    /* ((size_t)-1, "unknown", of a size_t of 32 bits) */
                    if (codegen_type_size(c, c->t_size) == 4 &&
                        selected == UINT32_MAX)
                        selected = UINT64_MAX;
                } else {
                    selected = 0;
                }
                uint64_t selected_2 = 0;
                if (lc) {
                    selected_2 = static_cast<uint64_t>(lv.i);
                } else {
                    selected_2 = 0;
                }
                int64_t p = cc::builtin_checked_simplify(
                    bi, static_cast<int>(x->c), oc, selected, lc, selected_2);

                if (p >= 0 && !codegen_expression_has_side_effects(
                                  c, c->lists[x->b + x->c - 1])) {
                    bi = p;
                    kind = cc::builtin_library_kind(p);
                    na--;
                }
            }

            if (x->c == 2 && kind == cc::LibraryKind::Strcmp) {
                /* two string literals: folded (the kernel's vruntime_cmp(a, "<", b)) */
                uint32_t sa = c->lists[x->b], sb = c->lists[x->b + 1];

                while (ast_node(c, sa)->op == cc::AstNodeKind::Cast)
                    sa = ast_node(c, sa)->a;
                while (ast_node(c, sb)->op == cc::AstNodeKind::Cast)
                    sb = ast_node(c, sb)->a;
                if (ast_node(c, sa)->op == cc::AstNodeKind::String &&
                    ast_node(c, sb)->op == cc::AstNodeKind::String &&
                    c->strs[ast_node(c, sa)->a].esz == 1 &&
                    c->strs[ast_node(c, sb)->a].esz == 1) {
                    int r3 = strcmp(c->strs[ast_node(c, sa)->a].s,
                                    c->strs[ast_node(c, sb)->a].s);

                    I128 selected_3 = 0;
                    if (r3 < 0) {
                        selected_3 = -1;
                    } else {
                        selected_3 = static_cast<I128>(r3 > 0);
                    }
                    return codegen_value_constant(selected_3);
                }
            }
            if (na == 3 && walk_memory_call_inline_t<Target>(e, n, kind, &mv))
                return mv;
            ref = reference_make(
                CodegenReferenceName,
                static_cast<uint32_t>(bi)); /* a library function by name */
        } else if (
            codegen_memory_function_kind(e, s, static_cast<int>(x->c)) !=
                cc::LibraryKind::Other &&
            walk_memory_call_inline_t<Target>(
                e, n,
                codegen_memory_function_kind(e, s, static_cast<int>(x->c)),
                // NOLINTNEXTLINE(bugprone-branch-clone): the order they are tried
                &mv)) {
            if (args != argbuf.data())
                free(args);
            return mv;
        } else if (!into && walk_call_can_inline_t<Target>(e, s, n)) {
            if (args != argbuf.data())
                free(args);
            return walk_call_inline_t<Target>(e, n, s);
        } else if (codegen_symbol_attributes(c, s)->error_fn && e->is_reachable)
            [[unlikely]] {
            /* a call to an error() function folding did not remove (__compiletime_assert_N,
			   __bad_copy_to): clang -O2 removed it with value ranges vcc lacks.  The kernel's
			   own -O0 fallback drops it (arm64's call.c does the same); elsewhere an error */
            if (!e->unit->options->vcc_kernel) {
                const port::Vident *nm = &port::intern_ents[c->syms[s].name];
                const cc::Attrs *at = codegen_symbol_attributes(c, s);

                const char *selected_4 = nullptr;
                if (at->errmsg) {
                    selected_4 = c->strs[at->errmsg - 1].s;
                } else {
                    selected_4 = "";
                }
                codegen_error_report(
                    e, ast_node(c, x->a)->loc,
                    "call to '%.*s' declared with 'error' attribute: %s",
                    static_cast<int>(nm->len), nm->s, selected_4);
            }
            for (uint32_t i = 0; i < x->c;
                 i++) { /* (the arguments' side effects) */
                CodegenValue v =
                    walk_value_emit_t<Target>(e, c->lists[x->b + i]);

                walk_value_free_t<Target>(e, &v);
            }
            return codegen_value_constant(0);
        } else if (walk_fabs_call_t<Target>(e, n, s, &mv)) {
            if (args != argbuf.data())
                free(args);
            return mv;
        } else if (walk_library_call_shrink_t<Target>(e, n, s)) {
            int k = walk_library_call_shrink_t<Target>(e, n, s) - 1;
            uint32_t an = ast_node(c, c->lists[x->b])->a; /* the float */
            WalkArgument fa{};
            CodegenValue v{};

            em_abi(e, 0);
            Target::op_classify(e, ast_node(c, an)->ty, &fa, false);
            walk_argument_slot_store_t<Target>(
                e, &fa, ast_node(c, an)->ty, walk_value_emit_t<Target>(e, an));
            e->has_calls = true;
            em_abi(e, 0);
            v = Target::op_call(e, fixed_reference(k), nullptr, &fa, 1, false,
                                nullptr,
                                codegen_type_primitive(cc::AstTypeKind::Float));
            return walk_value_convert_t<Target>(
                e, v, codegen_type_primitive(cc::AstTypeKind::Float),
                codegen_type_primitive(cc::AstTypeKind::Double));
        } else {
            codegen_reference_note(e,
                                   reference_make(CodegenReferenceSymbol, s));
            ref = reference_make(CodegenReferenceSymbol, s);
        }
    }
    /* an indirect callee first, then the arguments, as clang ([expr.call]: the order is
       unspecified; f(x)->g(x) then keeps no argument across the inner call: methcall) */
    if (!ref) {
        fn = walk_value_emit_t<Target>(e, x->a);
        walk_value_to_register_t<Target>(e, &fn);
    }
    for (uint32_t i = 0; i < na; i++) {
        uint32_t an = c->lists[x->b + i];
        cc::AstQualifiedType at = ast_node(c, an)->ty;

        walk_scalar_check_t<Target>(e, an, at);
        em_abi(e, ft);
        Target::op_classify(e, at, &args[i],
                            (f->flags & cc::AstTypeFlagVariadic) && i >= f->n);
        if (f->flags & cc::AstTypeFlagVariadic)
            virbuild_variadic_argument(e, &args[i]);
        CodegenValue v = walk_value_emit_t<Target>(e, an);
        WalkVolatileCopy source(e, walk_volatile_object(c, an), false);
        walk_argument_slot_store_t<Target>(e, &args[i], at, v);
    }
    /* Windows: _setjmp(buffer) is told its caller's frame too, which longjmp unwinds to, as
       cl and clang do (MinGW's header passes it itself: two arguments) */
    if (target_is_windows(c) && direct_sym && !musttail && na == 1 &&
        !c->syms[direct_sym].body &&
        c->syms[direct_sym].sc != cc::AstStorageClass::Static &&
        codegen_name_is_underscore_setjmp(c->syms[direct_sym].name)) {
        cc::AstQualifiedType buffer = ast_node(c, c->lists[x->b])->ty;
        Target::op_classify(e, buffer, &args[na], false);
        walk_argument_slot_store_t<Target>(e, &args[na], buffer,
                                           virbuild_jump_frame(e));
        na++;
    }
    if (rec_) {
        em_abi(e, ft);
        Target::op_classify(e, f->base, &r, false);
        r.slot = walk_slot_temporary_t<Target>(
            e,
            common::nonzero_or<uint64_t>(
                (r.size + 7) & ~static_cast<uint64_t>(7), 8),
            r.align);
        r.destination = into;
    }
    e->has_calls = true;
    em_abi(e, ft);
    {
        if (musttail)
            e->current_location = x->loc;
        e->musttail = musttail;
        e->sibling = false;
        if (!musttail && em_tail_site(e, n) && !e->walk_state->inline_call &&
            !e->walk_state->instance && e->walk_state->cleanups.empty() &&
            !e->walk_state->eh_fn)
            e->sibling =
                !ref || (reference_kind(ref) == CodegenReferenceSymbol &&
                         em_tail_target_ok(e, reference_index(ref)));
        CodegenValue *selected_5 = nullptr;
        if (ref) {
            selected_5 = nullptr;
        } else {
            selected_5 = &fn;
        }
        WalkArgument *selected_6 = nullptr;
        if (rec_) {
            selected_6 = &r;
        } else {
            selected_6 = nullptr;
        }
        /* -g: the call is at the callee's name, as clang's, which is where a copy inlined on VIR is called from */
        const uint32_t statement_location = e->current_location;
        if (e->saves_functions && e->unit->options->debug &&
            !e->walk_state->inline_call && x->a && ast_node(c, x->a)->loc)
            e->current_location = ast_node(c, x->a)->loc;
        CodegenValue v =
            Target::op_call(e, ref, selected_5, args, static_cast<int>(na), var,
                            selected_6, f->base);
        e->current_location = statement_location;
        /* a noreturn callee: what follows is dead until a label, not
           generated (as the direct emitter and clang, which then neither
           reference nor emit what only that code calls) */
        if (direct_sym &&
            (c->syms[direct_sym].flags & cc::AstSymbolFlagNoreturn)) {
            Target::op_trap(e); /* (what is live behind it is not kept) */
            e->is_reachable = false;
        }
        CodegenLvalue l = {
            .kind = CodegenLvalueFrame, .align = 8, .offset = r.slot};

        if (args != argbuf.data())
            free(args);
        if (!rec_)
            return v;
        return walk_value_from_register_t<Target>(Target::op_laddr(
            e, &l)); /* a record result: its object's address */
    }
}

/* ({ ...; expr; }): the statements, then the last one's value */
template <class Target>
static CodegenValue walk_statement_expression_emit_t(CodegenContext *e,
                                                     uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *b = ast_node(c, ast_node(c, n)->a);

    uint32_t cmark = e->walk_state->cleanups.size();
    CodegenValue v = codegen_value_constant(0);
    /* (as an inlined call's body: walk_call_inline) */
    bool condition_jumped = e->walk_state->condition_jumped;

    for (uint32_t i = 0; i + 1 < b->c; i++)
        walk_statement_emit_t<Target>(e, c->lists[b->b + i]);
    e->walk_state->condition_jumped = condition_jumped;
    if (b->c) {
        uint32_t last = c->lists[b->b + b->c - 1];

        if (ast_node(c, last)->op == cc::AstNodeKind::Expression &&
            ast_node(c, last)->a)
            v = walk_value_emit_t<Target>(e, ast_node(c, last)->a);
        else {
            walk_statement_emit_t<Target>(e, last);
            e->walk_state->condition_jumped = condition_jumped;
        }
    }
    if (e->walk_state->cleanups.size() > cmark) {
        /* (a register value survives the calls: they save the live temporaries) */
        if (v.kind == CodegenValueRegister || v.kind == CodegenValueConstant)
            walk_cleanups_run_t<Target>(e, cmark);
        else
            walk_unsupported_fail(
                e, n, "a statement expression's value with cleanups");
        e->walk_state->cleanups.resize(cmark);
    }
    Target::op_product_forget(e, v);
    return v;
}

/* ---------------- builtins ---------------- */

/* the initializer of the const global object that expression n names (a variable, an element at a constant
   index, a member): *init is its AST node, 0 for a zero-initialized part; *ty its type */
template <class Target>
static bool walk_const_object_find_t(CodegenContext *e, uint32_t n,
                                     uint32_t *init, cc::AstQualifiedType *ty)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);

    switch (x->op) {
    case cc::AstNodeKind::Cast:
        if (x->cast_kind() != cc::AstCastKind::ArrayDecay)
            return false;
        return walk_const_object_find_t<Target>(e, x->a, init, ty);
    case cc::AstNodeKind::Variable: {
        uint32_t s = codegen_symbol_canonical(c, x->a);
        const cc::Sym *y = &c->syms[s];
        cc::AstQualifiedType et = y->ty;

        while (codegen_type_is_array(c, et))
            et = ast_type(c, et)->base;
        if (y->kind != cc::AstSymbolKind::Variable ||
            codegen_symbol_is_local_variable(c, s) || !y->body ||
            ast_node(c, y->body)->op != cc::AstNodeKind::Initializer ||
            (cc::ast_type_qualifiers(et) &
             (cc::AstQualifierConst | cc::AstQualifierVolatile)) !=
                cc::AstQualifierConst ||
            (y->flags & cc::AstSymbolFlagWeak))
            return false;
        *init = y->body;
        *ty = y->ty;
        return true;
    }
    case cc::AstNodeKind::Index: {
        uint32_t base = 0;
        cc::AstQualifiedType bt = 0;
        const cc::Node *b = nullptr;

        if (x->aux == 1 || codegen_expression_has_side_effects(c, x->b) ||
            !walk_const_object_find_t<Target>(e, x->a, &base, &bt) ||
            !codegen_type_is_array(c, bt))
            return false;
        if (!walk_expression_is_constant_t<Target>(e, x->b))
            return false;
        CodegenValue iv = walk_value_emit_t<Target>(e, x->b);
        if (iv.kind != CodegenValueConstant)
            return false;
        I128 k = iv.integer;
        uint64_t es = codegen_type_size(c, ast_type(c, bt)->base);
        if (k < 0 || !es ||
            static_cast<uint64_t>(k) >= codegen_type_size(c, bt) / es)
            return false;
        *ty = ast_type(c, bt)->base;
        *init = 0;
        if (!base)
            return true;
        b = ast_node(c, base);
        if (b->op != cc::AstNodeKind::Initializer || b->aux != 1)
            return false;
        const uint32_t *v = &c->lists[b->b];
        for (uint32_t i = 0; i < b->c; i++)
            if (static_cast<I128>(v[3 * i]) <= k &&
                k <= static_cast<I128>(v[3 * i + 1]))
                *init = v[3 * i +
                          2]; /* (the last initializer of the element wins) */
        return true;
    }
    case cc::AstNodeKind::Member: {
        uint32_t base = 0;
        cc::AstQualifiedType bt = 0;
        const cc::Field *f = &c->types.tags[x->b].f[x->c];
        const cc::Node *b = nullptr;

        if (f->bitfield ||
            !walk_const_object_find_t<Target>(e, x->a, &base, &bt) ||
            !codegen_type_is_record(c, bt))
            return false;
        *ty = f->ty;
        *init = 0;
        if (!base)
            return true;
        b = ast_node(c, base);
        if (b->op != cc::AstNodeKind::Initializer || b->aux == 1)
            return false;
        if (b->aux == 2) { /* a union: its initialized member */
            if (b->a != x->c)
                return false;
            *init = c->lists[b->b + x->c];
            return true;
        }
        if (x->c < b->c)
            *init = c->lists[b->b + x->c];
        return true;
    }
    default:
        return false;
    }
}

/* a read of a scalar element of a const global object with a visible initializer: that initializer (clang -O2
   folds it; an error() call under `if (props[N - 1].name == NULL)` depends on it).  probe: only whether it does */
template <class Target>
static bool walk_const_object_read_t(CodegenContext *e, uint32_t n,
                                     CodegenValue *out, bool probe)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    uint32_t init = 0;
    cc::AstQualifiedType ty = 0;
    cc::Value cv = {};

    if ((x->op != cc::AstNodeKind::Member && x->op != cc::AstNodeKind::Index) ||
        !(codegen_type_is_integer(c, x->ty) ||
          codegen_type_is_pointer(c, x->ty)) ||
        codegen_type_is_bitint(c, x->ty) ||
        (cc::ast_type_qualifiers(x->ty) & cc::AstQualifierVolatile) ||
        !walk_const_object_find_t<Target>(e, n, &init, &ty))
        return false;
    if (!init) { /* zero-initialized */
        *out = codegen_value_constant(0);
        return true;
    }
    if (ast_node(c, init)->op == cc::AstNodeKind::Initializer ||
        codegen_expression_has_side_effects(c, init))
        return false;
    if (codegen_type_is_integer(c, ty) && cc::eval(c, init, &cv) &&
        cv.kind == cc::ValueKind::Integer) {
        *out = codegen_value_constant(codegen_integer_truncate(c, cv.i, ty));
        return true;
    }
    if (codegen_type_is_pointer(c, ty) &&
        ast_node(c, codegen_expression_casts_strip(c, init))->op ==
            cc::AstNodeKind::String) {
        /* a string's address is not null */
        if (!probe)
            *out = walk_value_emit_t<Target>(
                e, codegen_expression_casts_strip(c, init));
        return true;
    }
    return false;
}

/* n is a constant once the bound constants are known (no loads, calls or side effects) */
template <class Target>
bool walk_expression_is_constant_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    CodegenValue k{};

    if ((x->op == cc::AstNodeKind::Member || x->op == cc::AstNodeKind::Index) &&
        e->walk_state->const_object_probe_depth < 4) {
        CodegenValue unused = {};
        bool known = false;

        e->walk_state->const_object_probe_depth++;
        known = walk_const_object_read_t<Target>(e, n, &unused, true);
        e->walk_state->const_object_probe_depth--;
        return known;
    }
    if (!codegen_type_is_integer(c, x->ty) &&
        !(codegen_type_is_pointer(c, x->ty) &&
          (x->op == cc::AstNodeKind::Cast || x->op == cc::AstNodeKind::Number)))
        return false;

    switch (x->op) {
    case cc::AstNodeKind::Number:
    case cc::AstNodeKind::BitintNumber:
        return true;
    case cc::AstNodeKind::Builtin:
        return x->builtin_id() == cc::BuiltinId::ConstantP;
    case cc::AstNodeKind::Variable:
        return c->syms[x->a].kind == cc::AstSymbolKind::Enumerator ||
               walk_symbol_constant_get_t<Target>(e, x->a, &k);
    case cc::AstNodeKind::Cast:
        return x->cast_kind() != cc::AstCastKind::ArrayDecay &&
               x->cast_kind() != cc::AstCastKind::FunctionDecay &&
               x->cast_kind() != cc::AstCastKind::VectorAddress &&
               walk_expression_is_constant_t<Target>(e, x->a);
    case cc::AstNodeKind::Unary:
        return walk_expression_is_constant_t<Target>(e, x->a);
    case cc::AstNodeKind::Binary:
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
        return walk_expression_is_constant_t<Target>(e, x->a) &&
               walk_expression_is_constant_t<Target>(e, x->b);
    case cc::AstNodeKind::Conditional:
        return walk_expression_is_constant_t<Target>(e, x->a) &&
               (!x->b || walk_expression_is_constant_t<Target>(e, x->b)) &&
               walk_expression_is_constant_t<Target>(e, x->c);
    default:
        return false;
    }
}

/* a va_list operand's address in a temporary (x86-64's is an array: it decays; Apple's is
 * a char *, an lvalue like AAPCS64's record) */
template <class Target>
static int walk_valist_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;

    /* System V's va_list is an array (a parameter's decays to a pointer to it); the Microsoft one
	   is a char * variable, so its address */
    if (target_is_x64(c) && codegen_type_is_pointer(c, ast_node(c, n)->ty) &&
        !cc::valist_is_ms(c, ast_node(c, n)->ty)) {
        CodegenValue v = walk_value_emit_t<Target>(e, n);

        return walk_value_to_register_t<Target>(e, &v);
    }
    {
        CodegenLvalue l = walk_lvalue_emit_t<Target>(e, n);

        return Target::op_laddr(e, &l);
    }
}

/* a new temporary holding r's value */
template <class Target>
static int walk_register_duplicate_t(CodegenContext *e, int r)
{
    int k = Target::op_treg(e);

    Target::op_mov(e, k, r);
    return k;
}

/*
 * __atomic_* and __sync_* (frontend/cplusplus/c/builtin.c normalized them: the memory orders
 * are the last arguments, evaluated and then ignored, every access is
 * sequentially consistent).  Values travel as integers of the object's size
 * (the generic forms through their pointers); and/or/xor and the op_fetch
 * forms other than add/sub are a compare-and-swap loop.
 */
template <class Target>
static CodegenValue walk_atomic_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const uint32_t *arg = &c->lists[x->b];
    const cc::BuiltinId id = x->builtin_id();
    int nmo = id == cc::BuiltinId::AtomicCmpxchgN ||
                      id == cc::BuiltinId::AtomicCmpxchg
                  ? 2
                  : 1,
        nargs = static_cast<int>(x->c);
    cc::AstQualifiedType t =
        cc::ast_type_unqualified(ast_type(c, ast_node(c, arg[0])->ty)->base);
    int sz = static_cast<int>(codegen_type_size(c, t)), rp = 0, r1 = -1,
        r2 = -1, r = -1;
    bool sg = codegen_type_is_integer(c, t) && !codegen_type_is_pointer(c, t) &&
              codegen_type_is_signed(c, t),
         byptr = id >= cc::BuiltinId::AtomicLoad &&
                 id <= cc::BuiltinId::AtomicCmpxchg;
    CodegenValue p{}, v{};

    if (sz != 1 && sz != 2 && sz != 4 && sz != 8)
        walk_unsupported_fail(e, n, "a 16-byte atomic");
    p = walk_value_emit_t<Target>(e, arg[0]);
    rp = walk_value_to_register_t<Target>(e, &p);
    if (nargs - nmo > 1) {
        v = walk_value_emit_t<Target>(e, arg[1]);
        r1 = walk_value_to_register_t<Target>(e, &v);
    }
    if (nargs - nmo > 2) {
        v = walk_value_emit_t<Target>(e, arg[2]);
        r2 = walk_value_to_register_t<Target>(e, &v);
    }
    for (int k = nmo + 3 < nargs ? 3 : nargs - nmo; k < nargs;
         k++) { /* weak, the orders */
        v = walk_value_emit_t<Target>(e, arg[k]);
        walk_value_free_t<Target>(e, &v);
    }
    if (byptr) {
        /* the generic forms: the value operands' bytes */
        CodegenLvalue l = {.kind = CodegenLvalueRegister, .align = 1};
        int k = 0;

        if (id == cc::BuiltinId::AtomicStore ||
            id == cc::BuiltinId::AtomicExchange) {
            l.register_number = static_cast<uint8_t>(r1);
            k = Target::op_treg(e);
            Target::op_load(e, k, &l, sz, false);
            Target::op_tfree(e, r1);
            r1 = k;
        }
        if (id == cc::BuiltinId::AtomicCmpxchg) {
            l.register_number = static_cast<uint8_t>(r2);
            k = Target::op_treg(e);
            Target::op_load(e, k, &l, sz, false);
            Target::op_tfree(e, r2);
            r2 = k;
        }
    }
    switch (id) {
    case cc::BuiltinId::AtomicLoadN:
    case cc::BuiltinId::AtomicLoad:
        r = Target::op_atomic(e, WalkAtomicLoad, sz, rp, -1, -1);
        if (id == cc::BuiltinId::AtomicLoad) {
            CodegenLvalue d = {.kind = CodegenLvalueRegister,
                               .register_number = static_cast<uint8_t>(r1),
                               .align = 1};

            Target::op_store(e, r, &d, sz);
            Target::op_tfree(e, r);
            Target::op_tfree(e, r1);
            r = -1;
        }
        break;
    case cc::BuiltinId::AtomicStoreN:
    case cc::BuiltinId::AtomicStore:
        Target::op_atomic(e, WalkAtomicStore, sz, rp, r1, -1);
        Target::op_tfree(e, r1);
        break;
    case cc::BuiltinId::AtomicExchangeN:
    case cc::BuiltinId::AtomicExchange:
        r = Target::op_atomic(e, WalkAtomicExchange, sz, rp, r1, -1);
        Target::op_tfree(e, r1);
        if (id == cc::BuiltinId::AtomicExchange) {
            CodegenLvalue d = {.kind = CodegenLvalueRegister,
                               .register_number = static_cast<uint8_t>(r2),
                               .align = 1};

            Target::op_store(e, r, &d, sz);
            Target::op_tfree(e, r);
            Target::op_tfree(e, r2);
            r = -1;
        }
        break;
    case cc::BuiltinId::AtomicCmpxchgN:
    case cc::BuiltinId::AtomicCmpxchg: {
        /* ok = CAS(p, *expected, desired) == *expected; if !ok, *expected = what p held */
        CodegenLvalue le = {.kind = CodegenLvalueRegister,
                            .register_number = static_cast<uint8_t>(r1),
                            .align = 1};
        int ex = Target::op_treg(e), old = 0;
        uint32_t done = walk_label_new_t<Target>(e);
        CodegenValue ok{};

        Target::op_load(e, ex, &le, sz, false);
        old = Target::op_atomic(e, WalkAtomicCompareExchange, sz, rp, r2, ex);
        ok = Target::op_cmp(e, lex::LexTokenEqualEqual, 8, false,
                            walk_value_from_register_t<Target>(
                                walk_register_duplicate_t<Target>(e, old)),
                            walk_value_from_register_t<Target>(
                                walk_register_duplicate_t<Target>(e, ex)));
        Target::op_brz(e, ok, 4, true, done);
        Target::op_tkeep(e, ok.register_number);
        Target::op_store(e, old, &le, sz);
        walk_label_place_t<Target>(e, done);
        Target::op_tfree(e, old);
        Target::op_tfree(e, ex);
        Target::op_tfree(e, r1);
        Target::op_tfree(e, r2);
        r = ok.register_number;
        sg = false;
        break;
    }
    case cc::BuiltinId::SyncValCas:
    case cc::BuiltinId::SyncBoolCas: {
        int ex = walk_register_duplicate_t<Target>(e, r1);

        Target::op_ext(e, ex, sz, false);
        r = Target::op_atomic(e, WalkAtomicCompareExchange, sz, rp, r2, ex);
        Target::op_tfree(e, r1);
        Target::op_tfree(e, r2);
        if (id == cc::BuiltinId::SyncBoolCas) {
            r = Target::op_cmp(e, lex::LexTokenEqualEqual, 8, false,
                               walk_value_from_register_t<Target>(r),
                               walk_value_from_register_t<Target>(ex))
                    .register_number;
            sg = false;
        } else {
            Target::op_tfree(e, ex);
        }
        break;
    }
    case cc::BuiltinId::AtomicFetchAdd:
    case cc::BuiltinId::AtomicFetchSub:
    case cc::BuiltinId::AtomicAddFetch:
    case cc::BuiltinId::AtomicSubFetch: {
        bool sub = id == cc::BuiltinId::AtomicFetchSub ||
                   id == cc::BuiltinId::AtomicSubFetch;
        int a = 0;
        if (sub) {
            a = static_cast<int>(
                Target::op_un(e, lex::LexTokenMinus, 8,
                              walk_value_from_register_t<Target>(
                                  walk_register_duplicate_t<Target>(e, r1)))
                    .register_number);
        } else {
            a = r1;
        }

        r = Target::op_atomic(e, WalkAtomicAdd, sz, rp, a, -1);
        if (sub)
            Target::op_tfree(e, a);
        if (id == cc::BuiltinId::AtomicAddFetch ||
            id == cc::BuiltinId::AtomicSubFetch)
            r = Target::op_bin(e, sub ? lex::LexTokenMinus : lex::LexTokenPlus,
                               8, false, walk_value_from_register_t<Target>(r),
                               walk_value_from_register_t<Target>(r1))
                    .register_number;
        else
            Target::op_tfree(e, r1);
        break;
    }
    default: {
        /* and, or, xor, nand, max, min: old = *p; do new = old op v while CAS(p, old, new) != old
		   (old = what it held) */
        const uint32_t base = id >= cc::BuiltinId::AtomicAddFetch
                                  ? id - cc::BuiltinId::AtomicAddFetch
                                  : id - cc::BuiltinId::AtomicFetchAdd;
        static constexpr std::array bop = std::to_array<int>(
            {lex::LexTokenPlus, lex::LexTokenMinus, lex::LexTokenAmpersand,
             lex::LexTokenPipe, lex::LexTokenCaret});
        if (base >= 2 && base < 5) {
            const int token = bop[base];
            r = Target::op_atomic_bits(e, token, sz, rp, r1);
            if (r >= 0 && id >= cc::BuiltinId::AtomicAddFetch)
                r = Target::op_bin(e, token, 8, false,
                                   walk_value_from_register_t<Target>(r),
                                   walk_value_from_register_t<Target>(r1))
                        .register_number;
            else if (r >= 0)
                Target::op_tfree(e, r1);
            if (r >= 0)
                break;
        }
        uint32_t top = walk_label_new_t<Target>(e),
                 done = walk_label_new_t<Target>(e);
        int old = Target::op_atomic(e, WalkAtomicLoad, sz, rp, -1, -1), nw = 0,
            got = 0;

        walk_label_place_t<Target>(e, top);
        if (base < 5) {
            nw = Target::op_bin(e, bop[base], 8, false,
                                walk_value_from_register_t<Target>(
                                    walk_register_duplicate_t<Target>(e, old)),
                                walk_value_from_register_t<Target>(
                                    walk_register_duplicate_t<Target>(e, r1)))
                     .register_number;
        } else if (base == 5) { /* nand: ~(old & v) */
            nw = Target::op_bin(e, lex::LexTokenAmpersand, 8, false,
                                walk_value_from_register_t<Target>(
                                    walk_register_duplicate_t<Target>(e, old)),
                                walk_value_from_register_t<Target>(
                                    walk_register_duplicate_t<Target>(e, r1)))
                     .register_number;
            nw = Target::op_un(e, lex::LexTokenTilde, 8,
                               walk_value_from_register_t<Target>(nw))
                     .register_number;
        } else { /* max, min as the object's type compares */
            uint32_t keep = walk_label_new_t<Target>(e);
            int a = walk_register_duplicate_t<Target>(e, old),
                b = walk_register_duplicate_t<Target>(e, r1);

            if (sz < 4) {
                Target::op_ext(e, a, sz, sg);
                Target::op_ext(e, b, sz, sg);
            }
            nw = walk_register_duplicate_t<Target>(e, old);
            Target::op_cmpbr(
                e,
                base == 6 ? lex::LexTokenGreaterEqual : lex::LexTokenLessEqual,
                sz > 4 ? 8 : 4, sg, walk_value_from_register_t<Target>(a),
                walk_value_from_register_t<Target>(b), keep);
            Target::op_mov(e, nw, r1);
            walk_label_place_t<Target>(e, keep);
        }
        got = Target::op_atomic(e, WalkAtomicCompareExchange, sz, rp, nw, old);
        Target::op_cmpbr(e, lex::LexTokenEqualEqual, 8, false,
                         walk_value_from_register_t<Target>(got),
                         walk_value_from_register_t<Target>(old), done);
        Target::op_tkeep(e, got);
        Target::op_tkeep(e, old);
        Target::op_mov(e, old, got);
        Target::op_tfree(e, got);
        Target::op_tfree(e, nw);
        Target::op_jump(e, top);
        walk_label_place_t<Target>(e, done);
        Target::op_tfree(e, r1);
        if (id >= cc::BuiltinId::AtomicAddFetch) {
            Target::op_tfree(e, old);
            r = nw;
            Target::op_tkeep(e, nw);
        } else {
            Target::op_tfree(e, nw);
            r = old;
        }
        break;
    }
    }
    Target::op_tfree(e, rp);
    if (r < 0)
        return codegen_value_constant(0);
    if (sz < 8)
        Target::op_ext(e, r, sz, sg);
    return walk_value_from_register_t<Target>(r);
}

/* a float value parked in the frame slot sl (16 bytes): by address, its bytes; else stored */
template <class Target>
static CodegenValue walk_float_park_t(CodegenContext *e, CodegenValue v,
                                      cc::AstQualifiedType t, int64_t sl)
{
    CodegenLvalue l = {.kind = CodegenLvalueFrame, .align = 16, .offset = sl};

    if (walk_type_is_in_memory_t<Target>(e, t))
        return walk_lvalue_store_memory_t<Target>(e, &l, t, v);
    {
        int r = walk_value_to_register_t<Target>(e, &v);

        Target::op_store(e, r, &l,
                         walk_type_size_t<Target>(e->compile_context, t));
        Target::op_tfree(e, r);
        return codegen_value_constant(0);
    }
}

/*
 * The class of the float parked at slot sl as a 64-bit pattern without its
 * sign: the exponent's eb bits at the top, a nonzero mantissa nonzero below
 * (x87: the explicit integer bit dropped; __float128: its low word as a
 * sticky bit).
 */
template <class Target>
static CodegenValue walk_float_pattern_t(CodegenContext *e,
                                         cc::AstQualifiedType t, int64_t sl,
                                         int *eb)
{
    cc::Unit *c = e->compile_context;
    CodegenLvalue l = {.kind = CodegenLvalueFrame, .align = 16, .offset = sl},
                  h = l;
    cc::AstTypeKind k = ast_type_kind(c, t);
    int r = Target::op_treg(e);
    cc::AstQualifiedType u = codegen_word_type(e->compile_context);

    if (k == cc::AstTypeKind::LongDouble && walk_type_size_t<Target>(c, t) == 8)
        k = cc::AstTypeKind::Double; /* (MSVC's long double is a double) */
    codegen_lvalue_advance(&h, 8);
    if (k == cc::AstTypeKind::Float16 || k == cc::AstTypeKind::Bfloat16) {
        Target::op_load(e, r, &l, 2, false);
        if (k == cc::AstTypeKind::Bfloat16) {
            *eb = 8;
        } else {
            *eb = 5;
        }
        return walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenLessLess, u, walk_value_from_register_t<Target>(r),
            codegen_value_constant(49));
    }
    if (k == cc::AstTypeKind::Float || k == cc::AstTypeKind::Double) {
        int selected = 0;
        if (k == cc::AstTypeKind::Float) {
            selected = 4;
        } else {
            selected = 8;
        }
        Target::op_load(e, r, &l, selected, false);
        if (k == cc::AstTypeKind::Float) {
            *eb = 8;
        } else {
            *eb = 11;
        }
        return walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenLessLess, u, walk_value_from_register_t<Target>(r),
            codegen_value_constant(k == cc::AstTypeKind::Float ? 33 : 1));
    }
    {
        int m = Target::op_treg(e);
        CodegenValue s{};

        *eb = 15;
        Target::op_load(e, m, &l, 8, false);
        if (k == cc::AstTypeKind::LongDouble &&
            !walk_type_is_quad_t<Target>(c, t)) { /* x87 */
            Target::op_load(e, r, &h, 2, false);
            s = walk_arithmetic_emit_t<Target>(
                e, lex::LexTokenLessLess, u,
                walk_value_from_register_t<Target>(m),
                codegen_value_constant(1));
            s = Target::op_cmp(e, lex::LexTokenExclamationEqual, 8, false, s,
                               codegen_value_constant(0));
            return walk_arithmetic_emit_t<Target>(
                e, lex::LexTokenPipe, u,
                walk_arithmetic_emit_t<Target>(
                    e, lex::LexTokenLessLess, u,
                    walk_value_from_register_t<Target>(r),
                    codegen_value_constant(49)),
                s);
        }
        Target::op_load(e, r, &h, 8, false);
        s = Target::op_cmp(e, lex::LexTokenExclamationEqual, 8, false,
                           walk_value_from_register_t<Target>(m),
                           codegen_value_constant(0));
        return walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenPipe, u,
            walk_arithmetic_emit_t<Target>(
                e, lex::LexTokenLessLess, u,
                walk_value_from_register_t<Target>(r),
                codegen_value_constant(1)),
            s);
    }
}

/* one class test of the parked float: 0 or 1 */
template <class Target>
static CodegenValue walk_float_class_test_t(CodegenContext *e, cc::BuiltinId bi,
                                            cc::AstQualifiedType t, int64_t sl)
{
    int eb = 0;
    CodegenValue p = walk_float_pattern_t<Target>(e, t, sl, &eb);
    uint64_t top =
        ~0ull << (64 - eb); /* the exponent all ones, a zero mantissa */

    if (bi == cc::BuiltinId::Isnormal) {
        /* exponent - 1 below all ones - 1: neither zero/subnormal nor inf/NaN */
        p = walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenGreaterGreater,
            codegen_word_type(e->compile_context), p,
            codegen_value_constant(64 - eb));
        p = walk_arithmetic_emit_t<Target>(
            e, lex::LexTokenMinus, codegen_word_type(e->compile_context), p,
            codegen_value_constant(1));
        return Target::op_cmp(
            e, lex::LexTokenLess, 8, false, p,
            codegen_value_constant(static_cast<I128>((1ull << eb) - 2)));
    }
    if (bi == cc::BuiltinId::None) /* zero */
        return Target::op_cmp(e, lex::LexTokenEqualEqual, 8, false, p,
                              codegen_value_constant(0));
    auto order = lex::LexTokenLess;
    if (bi == cc::BuiltinId::Isnan)
        order = lex::LexTokenGreater;
    else if (bi == cc::BuiltinId::Isinf)
        order = lex::LexTokenEqualEqual;
    return Target::op_cmp(e, order, 8, false, p,
                          codegen_value_constant(static_cast<I128>(top)));
}

/* isnan, isinf, isfinite, isnormal, isinf_sign, fpclassify on a value */
template <class Target>
static CodegenValue walk_float_class_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const uint32_t *arg = &c->lists[x->b];
    uint32_t vn = 0;
    if (x->builtin_id() == cc::BuiltinId::Fpclassify) {
        vn = arg[5];
    } else {
        vn = arg[0];
    }
    cc::AstQualifiedType t = ast_node(c, vn)->ty;
    int64_t sl = walk_slot_temporary_t<Target>(e, 16, 16);
    CodegenValue v{};

    if (!codegen_type_is_float(c, t))
        walk_unsupported_fail(e, n,
                              "a floating-point class builtin on an integer");
    if (x->builtin_id() == cc::BuiltinId::Fpclassify) {
        /* fpclassify(nan, inf, normal, subnormal, zero, x): the five values evaluated first */
        int64_t rs = walk_slot_temporary_t<Target>(e, 4 * 5, 4);
        static constexpr std::array<cc::BuiltinId, 4> test = {
            cc::BuiltinId::Isnan, cc::BuiltinId::Isinf, cc::BuiltinId::Isnormal,
            cc::BuiltinId::None};
        static constexpr std::array<int, 4> which = {0, 1, 2, 4};
        uint32_t done = walk_label_new_t<Target>(e);
        CodegenLvalue out = {
            .kind = CodegenLvalueFrame, .align = 4, .offset = rs};

        for (int k = 0; k < 5; k++) {
            CodegenLvalue d = {
                .kind = CodegenLvalueFrame, .align = 4, .offset = rs + 4 * k};
            CodegenValue a = walk_value_convert_t<Target>(
                e, walk_value_emit_t<Target>(e, arg[k]),
                ast_node(c, arg[k])->ty,
                codegen_type_primitive(cc::AstTypeKind::Int));
            int r = walk_value_to_register_t<Target>(e, &a);

            Target::op_store(e, r, &d, 4);
            Target::op_tfree(e, r);
        }
        v = walk_float_park_t<Target>(e, walk_value_emit_t<Target>(e, vn), t,
                                      sl);
        walk_value_free_t<Target>(e, &v);
        /* the result in the subnormal entry (3) unless a test picks another */
        for (int k = 0; k < 4; k++) {
            uint32_t skip = walk_label_new_t<Target>(e);
            CodegenLvalue s = {.kind = CodegenLvalueFrame,
                               .align = 4,
                               .offset =
                                   rs + 4 * which[static_cast<size_t>(k)]},
                          d = out;
            int r = 0;

            d.offset = rs + 12;
            Target::op_brz(e,
                           walk_float_class_test_t<Target>(
                               e, test[static_cast<size_t>(k)], t, sl),
                           4, false, skip);
            r = Target::op_treg(e);
            Target::op_load(e, r, &s, 4, false);
            Target::op_store(e, r, &d, 4);
            Target::op_tfree(e, r);
            Target::op_jump(e, done);
            walk_label_place_t<Target>(e, skip);
        }
        walk_label_place_t<Target>(e, done);
        out.offset = rs + 12;
        {
            int r = Target::op_treg(e);

            Target::op_load(e, r, &out, 4, true);
            return walk_value_from_register_t<Target>(r);
        }
    }
    v = walk_float_park_t<Target>(e, walk_value_emit_t<Target>(e, vn), t, sl);
    walk_value_free_t<Target>(e, &v);
    if (x->builtin_id() == cc::BuiltinId::IsinfSign) {
        /* isinf(x) ? (signbit(x) ? -1 : 1) : 0 */
        CodegenLvalue l = {
            .kind = CodegenLvalueFrame, .align = 16, .offset = sl};
        cc::AstTypeKind k = ast_type_kind(c, t);
        int r = 0;
        CodegenValue inf = walk_float_class_test_t<Target>(
                         e, cc::BuiltinId::Isinf, t, sl),
                     sg{};

        if (k == cc::AstTypeKind::Float16 || k == cc::AstTypeKind::Bfloat16) {
            codegen_lvalue_advance(&l, 1);
        } else if (k == cc::AstTypeKind::Float) {
            codegen_lvalue_advance(&l, 3);
        } else if (k == cc::AstTypeKind::Double ||
                   (k == cc::AstTypeKind::LongDouble &&
                    walk_type_size_t<Target>(c, t) == 8)) {
            codegen_lvalue_advance(&l, 7);
        } else if (walk_type_is_quad_t<Target>(c, t)) {
            codegen_lvalue_advance(&l, 15);
        } else {
            codegen_lvalue_advance(&l, 9);
        }
        r = Target::op_treg(e);
        Target::op_load(e, r, &l, 1, false);
        sg = Target::op_bin(e, lex::LexTokenGreaterGreater, 4, false,
                            walk_value_from_register_t<Target>(r),
                            codegen_value_constant(7));
        sg = Target::op_bin(e, lex::LexTokenStar, 4, false, sg,
                            codegen_value_constant(-2));
        sg = Target::op_bin(e, lex::LexTokenPlus, 4, false, sg,
                            codegen_value_constant(1)); /* 1 or -1 */
        return Target::op_bin(e, lex::LexTokenStar, 4, false, sg, inf);
    }
    return walk_float_class_test_t<Target>(e, x->builtin_id(), t, sl);
}

template <class Target>
static CodegenValue walk_float_constant_t(CodegenContext *e,
                                          cc::AstQualifiedType t, double d,
                                          U128 q)
{
    cc::Unit *c = e->compile_context;

    if (walk_type_is_in_memory_t<Target>(e, t)) {
        /* a long double constant: its bytes stored to a new object */
        std::array<uint8_t, 10> b{};
        uint64_t lo = 0, hi = 0;
        CodegenLvalue l = {.kind = CodegenLvalueFrame,
                           .align = 16,
                           .offset = walk_slot_temporary_t<Target>(e, 16, 16)},
                      h{};
        CodegenValue v{};
        int r = 0;

        if (walk_type_is_quad_t<Target>(c, t)) {
            lo = static_cast<uint64_t>(q), hi = static_cast<uint64_t>(q >> 64);
        } else {
            common::softfloat_to_x87(q, b.data());
            memcpy(&lo, b.data(), 8);
            hi = static_cast<uint64_t>(b[8]) | static_cast<uint64_t>(b[9]) << 8;
        }
        v = codegen_value_constant(static_cast<I128>(static_cast<int64_t>(lo)));
        r = Target::op_toreg(e, &v);
        Target::op_store(e, r, &l, 8);
        Target::op_tfree(e, r);
        v = codegen_value_constant(static_cast<I128>(hi));
        r = Target::op_toreg(e, &v);
        h = l;
        codegen_lvalue_advance(&h, 8);
        Target::op_store(e, r, &h, 8);
        Target::op_tfree(e, r);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &l));
    }
    {
        auto f = static_cast<float>(d);
        uint64_t bits = 0;
        if (common::softfloat_is_nan(q)) {
            int sz = walk_type_size_t<Target>(c, t);
            int fraction = 52, exponent = 11;
            if (ast_type_kind(c, t) == cc::AstTypeKind::Bfloat16)
                fraction = 7, exponent = 8;
            else if (sz == 2)
                fraction = 10, exponent = 5;
            else if (sz == 4)
                fraction = 23, exponent = 8;
            return Target::op_fconst(
                e, common::softfloat_nan_storage(q, fraction, exponent), sz);
        }

        if (ast_type_kind(c, t) == cc::AstTypeKind::Bfloat16)
            return Target::op_fconst(
                e,
                common::softfloat_to_bfloat16(common::softfloat_of_double(d)),
                2);
        if (ast_type_kind(c, t) == cc::AstTypeKind::Float16)
            return Target::op_fconst(
                e, common::softfloat_to_half(common::softfloat_of_double(d)),
                2);
        if (ast_type_kind(c, t) == cc::AstTypeKind::Float)
            memcpy(&bits, &f, 4);
        else
            memcpy(&bits, &d, 8);
        return Target::op_fconst(
            e, bits, ast_type_kind(c, t) == cc::AstTypeKind::Float ? 4 : 8);
    }
}

/* Wide overflow arithmetic uses an exact 256-bit two's-complement value.
 * Base-2^32 limbs keep every multiply/add/carry inside an unsigned 64-bit
 * operation, including unsigned 128-bit multiplication and mixed signs. */
template <class Target>
static CodegenValue walk_overflow_limb_load_t(CodegenContext *e, int64_t slot,
                                              int limb)
{
    CodegenLvalue l = {
        .kind = CodegenLvalueFrame, .align = 4, .offset = slot + limb * 4};
    int r = Target::op_treg(e);
    Target::op_load(e, r, &l, 4, false);
    return walk_value_from_register_t<Target>(r);
}

template <class Target>
static void walk_overflow_limb_store_t(CodegenContext *e, int64_t slot,
                                       int limb, CodegenValue v)
{
    CodegenLvalue l = {
        .kind = CodegenLvalueFrame, .align = 4, .offset = slot + limb * 4};
    int r = walk_value_to_register_t<Target>(e, &v);
    Target::op_store(e, r, &l, 4);
    Target::op_tfree(e, r);
}

template <class Target>
static int64_t walk_overflow_extend_t(CodegenContext *e, CodegenValue v,
                                      cc::AstQualifiedType t)
{
    int64_t slot = walk_slot_temporary_t<Target>(e, 32, 16);
    CodegenLvalue lo = {
        .kind = CodegenLvalueFrame, .align = 16, .offset = slot};
    CodegenValue wide = walk_value_convert_t<Target>(
        e, v, t, codegen_type_primitive(cc::AstTypeKind::Int128));
    wide = walk_lvalue_store_memory_t<Target>(
        e, &lo, codegen_type_primitive(cc::AstTypeKind::Int128), wide);
    walk_value_free_t<Target>(e, &wide);
    for (int i = 4; i < 8; i++) {
        CodegenValue sign =
            walk_type_is_signed_t<Target>(e->compile_context, t)
                ? Target::op_bin(e, lex::LexTokenGreaterGreater, 4, true,
                                 walk_overflow_limb_load_t<Target>(e, slot, 3),
                                 codegen_value_constant(31))
                : codegen_value_constant(0);
        walk_overflow_limb_store_t<Target>(e, slot, i, sign);
    }
    return slot;
}

template <class Target>
static CodegenValue walk_overflow_wide_emit_t(CodegenContext *e,
                                              const uint32_t *arg, int op)
{
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType ta = ast_node(c, arg[0])->ty,
                         tb = ast_node(c, arg[1])->ty,
                         tr = ast_type(c, ast_node(c, arg[2])->ty)->base;
    int64_t as = walk_overflow_extend_t<Target>(
        e, walk_value_emit_t<Target>(e, arg[0]), ta);
    int64_t bs = walk_overflow_extend_t<Target>(
        e, walk_value_emit_t<Target>(e, arg[1]), tb);
    int64_t rs = walk_slot_temporary_t<Target>(e, 32, 16),
            carry = walk_slot_temporary_t<Target>(e, 4, 4);
    CodegenLvalue dst = walk_lvalue_from_value_t<Target>(
        e, walk_value_emit_t<Target>(e, arg[2]), tr);
    for (int i = 0; i < 8; i++)
        walk_overflow_limb_store_t<Target>(e, rs, i, codegen_value_constant(0));
    if (op == lex::LexTokenStar) {
        for (int i = 0; i < 8; i++) {
            walk_overflow_limb_store_t<Target>(e, carry, 0,
                                               codegen_value_constant(0));
            for (int j = 0; j < 8 - i; j++) {
                CodegenValue left = walk_overflow_limb_load_t<Target>(e, as, i);
                CodegenValue right =
                    walk_overflow_limb_load_t<Target>(e, bs, j);
                CodegenValue v =
                    Target::op_bin(e, lex::LexTokenStar, 8, false, left, right);
                CodegenValue partial =
                    walk_overflow_limb_load_t<Target>(e, rs, i + j);
                v = Target::op_bin(e, lex::LexTokenPlus, 8, false, v, partial);
                CodegenValue carried =
                    walk_overflow_limb_load_t<Target>(e, carry, 0);
                v = Target::op_bin(e, lex::LexTokenPlus, 8, false, v, carried);
                int r = walk_value_to_register_t<Target>(e, &v);
                walk_overflow_limb_store_t<Target>(
                    e, rs, i + j,
                    walk_value_from_register_t<Target>(
                        walk_register_duplicate_t<Target>(e, r)));
                walk_overflow_limb_store_t<Target>(
                    e, carry, 0,
                    Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false, v,
                                   codegen_value_constant(32)));
            }
        }
    } else {
        walk_overflow_limb_store_t<Target>(
            e, carry, 0, codegen_value_constant(op == lex::LexTokenMinus));
        for (int i = 0; i < 8; i++) {
            CodegenValue b = walk_overflow_limb_load_t<Target>(e, bs, i);
            if (op == lex::LexTokenMinus)
                b = Target::op_bin(e, lex::LexTokenCaret, 8, false, b,
                                   codegen_value_constant(0xffffffffu));
            CodegenValue v =
                Target::op_bin(e, lex::LexTokenPlus, 8, false,
                               walk_overflow_limb_load_t<Target>(e, as, i), b);
            v = Target::op_bin(e, lex::LexTokenPlus, 8, false, v,
                               walk_overflow_limb_load_t<Target>(e, carry, 0));
            int r = walk_value_to_register_t<Target>(e, &v);
            walk_overflow_limb_store_t<Target>(
                e, rs, i,
                walk_value_from_register_t<Target>(
                    walk_register_duplicate_t<Target>(e, r)));
            walk_overflow_limb_store_t<Target>(
                e, carry, 0,
                Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false, v,
                               codegen_value_constant(32)));
        }
    }
    CodegenLvalue result = {
        .kind = CodegenLvalueFrame, .align = 16, .offset = rs};
    CodegenValue v = walk_value_convert_t<Target>(
        e, walk_value_from_register_t<Target>(Target::op_laddr(e, &result)),
        codegen_type_primitive(cc::AstTypeKind::Int128), tr);
    if (codegen_type_is_bitint(c, tr)) {
        unsigned bits = ast_type(c, tr)->n;
        if (bits > 64 && bits < 128)
            v = Target::op_wbitint(e, v, bits,
                                   walk_type_is_signed_t<Target>(c, tr));
        else if (bits < 64) {
            v = Target::op_bin(e, lex::LexTokenLessLess, 8, false, v,
                               codegen_value_constant(64 - bits));
            v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8,
                               walk_type_is_signed_t<Target>(c, tr), v,
                               codegen_value_constant(64 - bits));
        }
    }
    /* Compare the exact value with the destination conversion, sign-extended
	 * according to its own type.  Snapshot it before writing an aliased output. */
    int64_t back = walk_overflow_extend_t<Target>(e, v, tr);
    CodegenLvalue converted = {
        .kind = CodegenLvalueFrame, .align = 16, .offset = back};
    v = walk_value_convert_t<Target>(
        e, walk_value_from_register_t<Target>(Target::op_laddr(e, &converted)),
        codegen_type_primitive(cc::AstTypeKind::Int128), tr);
    if (walk_type_size_t<Target>(c, tr) > 8) {
        v = walk_lvalue_store_memory_t<Target>(e, &dst, tr, v);
        walk_value_free_t<Target>(e, &v);
    } else {
        int r = walk_value_to_register_t<Target>(e, &v);
        Target::op_store(e, r, &dst, walk_type_size_t<Target>(c, tr));
        Target::op_tfree(e, r);
        walk_lvalue_free_t<Target>(e, &dst);
    }
    CodegenValue different = codegen_value_constant(0);
    for (int i = 0; i < 8; i++) {
        CodegenValue d =
            Target::op_bin(e, lex::LexTokenCaret, 4, false,
                           walk_overflow_limb_load_t<Target>(e, rs, i),
                           walk_overflow_limb_load_t<Target>(e, back, i));
        different =
            Target::op_bin(e, lex::LexTokenPipe, 4, false, different, d);
    }
    return Target::op_cmp(e, lex::LexTokenExclamationEqual, 4, false, different,
                          codegen_value_constant(0));
}

/* The same non-emitting constant_p policy serves values and control proofs. */
template <class Target>
static int walk_builtin_constant_p_t(CodegenContext *e, uint32_t arg)
{
    cc::Unit *c = e->compile_context;
    cc::Value cv{};

    if (cc::eval(c, arg, &cv) &&
        (cv.kind == cc::ValueKind::Integer || cv.kind == cc::ValueKind::Float ||
         (cv.kind == cc::ValueKind::Address && cv.str && cv.i == 0 && !cv.sym &&
          !cv.label)))
        return 1;
    if (codegen_expression_has_side_effects(c, arg))
        return 0;
    {
        /* a local whose initializer generated to a constant (float a = move(1)), through conversions */
        uint32_t r = arg;

        while (ast_node(c, r)->op == cc::AstNodeKind::Cast &&
               ast_node(c, r)->cast_kind() != cc::AstCastKind::ArrayDecay &&
               ast_node(c, r)->cast_kind() != cc::AstCastKind::FunctionDecay &&
               ast_node(c, r)->cast_kind() != cc::AstCastKind::VectorAddress)
            r = ast_node(c, r)->a;
        if (ast_node(c, r)->op == cc::AstNodeKind::Variable &&
            e->walk_state->constant_p_generations[ast_node(c, r)->a] ==
                e->walk_state->generation &&
            e->walk_state->generation)
            return 1;
    }
    return walk_expression_is_constant_t<Target>(e, arg);
}

template <class Target>
static CodegenValue walk_builtin_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    const uint32_t *arg = &c->lists[x->b];
    std::array<char, 64> b{};

    switch (x->builtin_id()) {
    case cc::BuiltinId::X86Instruction:
    case cc::BuiltinId::X86Stencil:
        return Target::op_x86_instruction(e, n);
    case cc::BuiltinId::Wasm:
        return Target::op_wasm_builtin(e, n);
    case cc::BuiltinId::WasmFunctionTest:
        return Target::op_wasm_function_test(e, n);
    case cc::BuiltinId::X86Pcmpstr:
    case cc::BuiltinId::X86Blendvb:
    case cc::BuiltinId::X86Crc32:
        return Target::op_pcmpstr(e, n);
    case cc::BuiltinId::FastSqrt:
        return Target::op_fsqrt(e, x->ty, walk_value_emit_t<Target>(e, arg[0]));
    case cc::BuiltinId::FastRoot4:
        return Target::op_root4(e, walk_value_emit_t<Target>(e, arg[0]));
    case cc::BuiltinId::ConstantP:
        return codegen_value_constant(
            walk_builtin_constant_p_t<Target>(e, arg[0]));
    case cc::BuiltinId::EhReturnDataRegno:
    case cc::BuiltinId::Expect:
    case cc::BuiltinId::ExpectProb:
    case cc::BuiltinId::AssumeAligned:
    case cc::BuiltinId::ExtractReturnAddress: {
        /* the value of the first argument; the others are evaluated first */
        CodegenValue v{};

        for (uint32_t i = 1; i < x->c; i++) {
            v = walk_value_emit_t<Target>(e, arg[i]);
            walk_value_free_t<Target>(e, &v);
        }
        return walk_value_emit_t<Target>(e, arg[0]);
    }
    case cc::BuiltinId::AssumeSeparateStorage:
        /* an optimization hint: the pointers are evaluated, nothing is
         * emitted for the claim */
        for (auto entry : common::vspan(arg, 2)) {
            CodegenValue v = walk_value_emit_t<Target>(e, entry);

            walk_value_free_t<Target>(e, &v);
        }
        return codegen_value_constant(0);
    case cc::BuiltinId::Assume:
    case cc::BuiltinId::IsConstantEvaluated:
        return codegen_value_constant(0);
    case cc::BuiltinId::ClearCache: {
        /* (as clang: libgcc's function, and nothing on x86-64, whose
           instruction cache follows what is written) */
        if (target_is_x64(c)) {
            for (uint32_t i = 0; i < 2; i++) {
                CodegenValue v = walk_value_emit_t<Target>(e, arg[i]);
                walk_value_free_t<Target>(e, &v);
            }
            return codegen_value_none();
        }
        std::array<WalkArgument, 2> passed;
        em_abi(e, 0);
        for (uint32_t i = 0; i < 2; i++) {
            Target::op_classify(e, ast_node(c, arg[i])->ty, &passed[i], false);
            walk_argument_slot_store_t<Target>(
                e, &passed[i], ast_node(c, arg[i])->ty,
                walk_value_emit_t<Target>(e, arg[i]));
        }
        e->has_calls = true;
        em_abi(e, 0);
        Target::op_call(e, fixed_reference(CodegenLibraryClearCache), nullptr,
                        passed.data(), 2, false, nullptr,
                        codegen_type_primitive(cc::AstTypeKind::Void));
        return codegen_value_none();
    }
    case cc::BuiltinId::Prefetch: {
        CodegenValue v = walk_value_emit_t<Target>(e, arg[0]);

        if (!target_is_x64(c)) {
            walk_value_free_t<Target>(e, &v);
            return codegen_value_constant(0);
        }
        /* the address, whether for a write (0) and the locality (3): as clang
         * picks the instruction */
        std::array<int64_t, 2> hint = {0, 3};

        for (uint32_t i = 1; i < x->c && i < 3; i++) {
            cc::Value constant{};

            if (cc::eval(c, arg[i], &constant) &&
                constant.kind == cc::ValueKind::Integer)
                hint[i - 1] = static_cast<int64_t>(constant.i);
        }
        uint32_t function = e->walk_state->function_symbol;

        if (e->walk_state->inline_call)
            function = e->walk_state->inline_call->function;
        int kind = static_cast<int>(hint[1] & 3);

        if ((hint[0] & 1) &&
            x64::x86_feature_has(cc::x86_features_get(c, function),
                                 X86_FEATURE_PRFCHW))
            kind = WALK_PREFETCH_WRITE;
        int r = walk_value_to_register_t<Target>(e, &v);

        Target::op_prefetch(e, r, kind);
        Target::op_tfree(e, r);
        return codegen_value_constant(0);
    }
    case cc::BuiltinId::Unreachable:
    case cc::BuiltinId::Trap:
        Target::op_trap(e);
        return codegen_value_constant(0);
    case cc::BuiltinId::ArmNop:
    case cc::BuiltinId::ArmYield:
    case cc::BuiltinId::ArmWfe:
    case cc::BuiltinId::ArmWfi:
    case cc::BuiltinId::ArmSev:
    case cc::BuiltinId::ArmSevl:
    case cc::BuiltinId::ArmClrex:
    case cc::BuiltinId::ArmIsb:
    case cc::BuiltinId::ArmDmb:
    case cc::BuiltinId::ArmDsb: {
        /* (the words of arm64's hint and barrier instructions; barriers take CRm, their operand) */
        static constexpr std::array words = std::to_array<uint32_t>(
            {0xd503201f, 0xd503203f, 0xd503205f, 0xd503207f, 0xd503209f,
             0xd50320bf, 0xd5033f5f, 0xd50330df, 0xd50330bf, 0xd503309f});
        static_assert(cc::BuiltinId::ArmDsb - cc::BuiltinId::ArmNop == 9);
        uint32_t word = words[x->builtin_id() - cc::BuiltinId::ArmNop];
        if (x->builtin_id() >= cc::BuiltinId::ArmIsb) {
            cc::Value cv{};
            if (!cc::eval(c, arg[0], &cv) || cv.kind != cc::ValueKind::Integer)
                break;
            word |= static_cast<uint32_t>(cv.i & 15) << 8;
        }
        if (e->is_reachable)
            Target::op_hint(e, word);
        return codegen_value_none();
    }
    case cc::BuiltinId::FltRounds:
        return Target::op_flt_rounds(e, n);
    case cc::BuiltinId::Debugtrap:
    case cc::BuiltinId::ArmTrap: {
        uint32_t immediate = 0xf000;
        if (x->builtin_id() == cc::BuiltinId::ArmTrap) {
            cc::Value cv{};
            if (!cc::eval(c, arg[0], &cv) || cv.kind != cc::ValueKind::Integer)
                break;
            immediate = static_cast<uint32_t>(cv.i & 0xffff);
        }
        if (e->is_reachable)
            Target::op_debugtrap(e, immediate);
        return codegen_value_none();
    }
    case cc::BuiltinId::Setjmp:
    case cc::BuiltinId::Longjmp: {
        CodegenValue p = walk_value_emit_t<Target>(e, arg[0]);
        int r = walk_value_to_register_t<Target>(e, &p);

        if (x->builtin_id() == cc::BuiltinId::Setjmp) {
            return Target::op_set_jump(e, r);
        }
        {
            CodegenValue k =
                walk_value_emit_t<Target>(e, arg[1]); /* (GCC requires 1) */

            walk_value_free_t<Target>(e, &k);
        }
        Target::op_long_jump(e, r);
        return codegen_value_constant(0);
    }
    case cc::BuiltinId::ResultAddress: {
        /* (no in-memory result, no hidden pointer: null) */
        if (!e->walk_state->return_record.is_in_memory)
            return codegen_value_constant(0);
        CodegenLvalue at = {.kind = CodegenLvalueFrame,
                            .align = 8,
                            .offset = e->walk_state->return_record.slot};
        int r = Target::op_treg(e);

        Target::op_load(e, r, &at, 8, false);
        return codegen_value_register(r);
    }
    case cc::BuiltinId::StackAddress:
        /* the stack pointer, after the prologue (as clang) */
        return codegen_value_register(Target::op_spget(e));
    case cc::BuiltinId::ReturnAddress:
    case cc::BuiltinId::FrameAddress: {
        CodegenValue v = walk_value_emit_t<Target>(e, arg[0]);

        if (v.kind != CodegenValueConstant)
            walk_unsupported_fail(
                e, n, "a return or frame address of a level not a constant");
        return Target::op_frame(e,
                                x->builtin_id() == cc::BuiltinId::ReturnAddress,
                                static_cast<uint32_t>(v.integer));
    }
    case cc::BuiltinId::ObjectSize:
    case cc::BuiltinId::DynamicObjectSize: {
        cc::Value cv{};
        I128 size = 0;
        WalkInlineCall *inl = e->walk_state->inline_call;
        if (inl && codegen_inline_object_size(e, inl->function, inl->call,
                                              arg[0], arg[1], &size))
            return codegen_value_constant(size);
        if (cc::eval(c, n, &cv) && cv.kind == cc::ValueKind::Integer)
            return codegen_value_constant(cv.i);
        return codegen_value_constant(
            static_cast<I128>(static_cast<uint64_t>(-1)));
    }
    case cc::BuiltinId::Shufflevector:
    case cc::BuiltinId::Convertvector: {
        /* lane by lane through a frame object (vectors are addresses) */
        cc::AstQualifiedType at = ast_node(c, arg[0])->ty,
                             ae = ast_type(c, at)->base,
                             re = ast_type(c, x->ty)->base;
        auto na = common::nonzero_or<int64_t>(ast_type(c, at)->ext,
                                              ast_type(c, at)->n);
        auto nr = common::nonzero_or<int64_t>(ast_type(c, x->ty)->ext,
                                              ast_type(c, x->ty)->n);
        bool sh = x->builtin_id() == cc::BuiltinId::Shufflevector;
        CodegenValue a = walk_value_emit_t<Target>(e, arg[0]),
                     bv = sh ? walk_right_operand_emit_t<Target>(
                                   e, &a, arg[1],
                                   codegen_word_type(e->compile_context))
                             : codegen_value_constant(0);
        int ra = walk_value_to_register_t<Target>(e, &a),
            rb = sh ? walk_value_to_register_t<Target>(e, &bv) : -1;
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = codegen_type_alignment(c, re),
                           .offset = walk_slot_temporary_t<Target>(
                               e, codegen_type_size(c, x->ty), 16)};

        constexpr uint32_t PICKED_MAX = gen::LaneOperations::SHUFFLE_LANES_MAX;
        const uint64_t lane_bytes = codegen_type_size(c, re);
        if (sh && nr <= PICKED_MAX && !codegen_type_is_bool_vector(c, at) &&
            codegen_type_size(c, at) ==
                static_cast<uint64_t>(na) * lane_bytes &&
            codegen_type_size(c, x->ty) ==
                static_cast<uint64_t>(nr) * lane_bytes) {
            std::array<int32_t, PICKED_MAX> from{};
            for (uint32_t i = 0; i < nr; i++)
                from[i] =
                    static_cast<int32_t>(c->ipool[ast_node(c, arg[2 + i])->a]);
            if (Target::op_vector_pick(e, from.data(),
                                       static_cast<uint32_t>(nr),
                                       static_cast<uint32_t>(lane_bytes), ra,
                                       rb, codegen_type_size(c, at), &d))
                nr = 0;
        }
        if (nr && sh && codegen_type_size(c, at) == 16 &&
            codegen_type_size(c, x->ty) == 16 &&
            !codegen_type_is_bool_vector(c, at) &&
            codegen_type_size(c, ae) == codegen_type_size(c, re)) {
            std::array<int, 16> bytes{};
            int size = static_cast<int>(codegen_type_size(c, ae));

            for (int i = 0; i < 16; i++) {
                auto k = static_cast<int64_t>(
                    c->ipool[ast_node(c, arg[2 + i / size])->a]);

                bytes[static_cast<size_t>(i)] = -1;
                if (k >= 0)
                    bytes[static_cast<size_t>(i)] =
                        static_cast<int>(k) * size + i % size;
            }
            if (Target::op_vector_shuffle(e, bytes.data(), ra, rb, &d))
                nr = 0;
        }
        if (!sh && na == nr && Target::op_vector_convert(e, ra, at, x->ty, &d))
            nr = 0;
        for (int64_t i = 0; i < nr; i++) {
            CodegenLvalue dl = d, sl = {.kind = CodegenLvalueRegister,
                                        .align = codegen_type_alignment(c, ae)};
            CodegenValue v{};
            int r = 0;

            if (codegen_type_is_bool_vector(c, x->ty))
                dl.offset += i / 8,
                    dl.is_bitfield = 1, dl.width = 1,
                    dl.bit_offset = static_cast<uint16_t>(i % 8);
            else
                dl.offset += i * static_cast<int64_t>(codegen_type_size(c, re));
            if (sh) {
                auto k =
                    static_cast<int64_t>(c->ipool[ast_node(c, arg[2 + i])->a]);

                if (k < 0)
                    continue; /* an undefined lane */
                uint8_t selected = 0;
                if (k < na) {
                    selected = static_cast<uint8_t>(ra);
                } else {
                    selected = static_cast<uint8_t>(rb);
                }
                sl.register_number = selected;
                sl.offset = (k < na ? k : k - na) *
                            static_cast<int64_t>(codegen_type_size(c, ae));
                if (codegen_type_is_bool_vector(c, at)) {
                    int64_t j = 0;
                    if (k < na) {
                        j = k;
                    } else {
                        j = k - na;
                    }
                    sl.offset = j / 8, sl.is_bitfield = 1, sl.width = 1,
                    sl.bit_offset = static_cast<uint16_t>(j % 8);
                }
                v = walk_lvalue_reload_t<Target>(e, &sl, ae);
            } else {
                sl.register_number = static_cast<uint8_t>(ra);
                sl.offset = i * static_cast<int64_t>(codegen_type_size(c, ae));
                if (codegen_type_is_bool_vector(c, at))
                    sl.offset = i / 8, sl.is_bitfield = 1, sl.width = 1,
                    sl.bit_offset = static_cast<uint16_t>(i % 8);
                v = walk_value_convert_t<Target>(
                    e, walk_lvalue_reload_t<Target>(e, &sl, ae), ae, re);
            }
            r = walk_value_to_register_t<Target>(e, &v);
            walk_lvalue_store_register_t<Target>(e, &dl, re, r);
            Target::op_tfree(e, r);
        }
        Target::op_tfree(e, ra);
        if (rb >= 0)
            Target::op_tfree(e, rb);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &d));
    }
    case cc::BuiltinId::AtomicLoadN:
    case cc::BuiltinId::AtomicStoreN:
    case cc::BuiltinId::AtomicExchangeN:
    case cc::BuiltinId::AtomicCmpxchgN:
    case cc::BuiltinId::AtomicLoad:
    case cc::BuiltinId::AtomicStore:
    case cc::BuiltinId::AtomicExchange:
    case cc::BuiltinId::AtomicCmpxchg:
    case cc::BuiltinId::AtomicFetchAdd:
    case cc::BuiltinId::AtomicFetchSub:
    case cc::BuiltinId::AtomicFetchAnd:
    case cc::BuiltinId::AtomicFetchOr:
    case cc::BuiltinId::AtomicFetchXor:
    case cc::BuiltinId::AtomicAddFetch:
    case cc::BuiltinId::AtomicSubFetch:
    case cc::BuiltinId::AtomicAndFetch:
    case cc::BuiltinId::AtomicOrFetch:
    case cc::BuiltinId::AtomicXorFetch:
    case cc::BuiltinId::SyncValCas:
    case cc::BuiltinId::SyncBoolCas:
    case cc::BuiltinId::AtomicFetchNand:
    case cc::BuiltinId::AtomicFetchMax:
    case cc::BuiltinId::AtomicFetchMin:
    case cc::BuiltinId::AtomicNandFetch:
    case cc::BuiltinId::AtomicMaxFetch:
    case cc::BuiltinId::AtomicMinFetch:
        return walk_atomic_emit_t<Target>(e, n);
    case cc::BuiltinId::AtomicThreadFence:
    case cc::BuiltinId::AtomicSignalFence: {
        CodegenValue m = walk_value_emit_t<Target>(e, arg[0]);

        walk_value_free_t<Target>(e, &m);
        if (x->builtin_id() == cc::BuiltinId::AtomicThreadFence)
            Target::op_atomic(e, WalkAtomicFence, 8, -1, -1, -1);
        return codegen_value_constant(0);
    }
    case cc::BuiltinId::AtomicLockFree: {
        for (auto entry : common::vspan(arg, x->c)) {
            CodegenValue a = walk_value_emit_t<Target>(e, entry);
            walk_value_free_t<Target>(e, &a);
        }
        return codegen_value_constant(1);
    }
    case cc::BuiltinId::Alloca:
    case cc::BuiltinId::AllocaUninitialized:
        return walk_alloca_t<Target>(e, arg[0]);
    case cc::BuiltinId::Clz:
    case cc::BuiltinId::Clzl:
    case cc::BuiltinId::Clzll:
    case cc::BuiltinId::Ctz:
    case cc::BuiltinId::Ctzl:
    case cc::BuiltinId::Ctzll:
    case cc::BuiltinId::Ffs:
    case cc::BuiltinId::Ffsl:
    case cc::BuiltinId::Ffsll:
    case cc::BuiltinId::Popcount:
    case cc::BuiltinId::Popcountl:
    case cc::BuiltinId::Popcountll:
    case cc::BuiltinId::Parity:
    case cc::BuiltinId::Parityl:
    case cc::BuiltinId::Parityll:
    case cc::BuiltinId::Bswap16:
    case cc::BuiltinId::Bswap32:
    case cc::BuiltinId::Bswap64: {
        cc::AstQualifiedType at = ast_node(c, arg[0])->ty;
        CodegenValue v = walk_value_emit_t<Target>(e, arg[0]);
        int sz = 0;
        if (walk_type_size_t<Target>(c, at) > 4) {
            sz = 8;
        } else {
            sz = 4;
        }

        if (walk_type_size_t<Target>(c, at) < 4)
            v = walk_value_convert_t<Target>(
                e, v, at, codegen_type_primitive(cc::AstTypeKind::UnsignedInt));
        return Target::op_bitop(e, x->builtin_id(), sz, v);
    }
    case cc::BuiltinId::Clrsb:
    case cc::BuiltinId::Clrsbl:
    case cc::BuiltinId::Clrsbll: {
        /* clz(((x ^ (x >> (bits - 1))) << 1) | 1): the redundant sign bits, never clz of 0 */
        cc::AstQualifiedType at = ast_node(c, arg[0])->ty;
        int sz = 0;
        if (walk_type_size_t<Target>(c, at) > 4) {
            sz = 8;
        } else {
            sz = 4;
        }
        CodegenValue v = walk_value_convert_t<Target>(
                         e, walk_value_emit_t<Target>(e, arg[0]), at,
                         sz == 8
                             ? codegen_type_primitive(cc::AstTypeKind::LongLong)
                             : codegen_type_primitive(cc::AstTypeKind::Int)),
                     t{};
        int r = walk_value_to_register_t<Target>(e, &v);

        t = Target::op_bin(e, lex::LexTokenGreaterGreater, sz, true,
                           walk_value_from_register_t<Target>(
                               walk_register_duplicate_t<Target>(e, r)),
                           codegen_value_constant(sz * 8 - 1));
        v = Target::op_bin(e, lex::LexTokenCaret, sz, false,
                           walk_value_from_register_t<Target>(r), t);
        v = Target::op_bin(e, lex::LexTokenLessLess, sz, false, v,
                           codegen_value_constant(1));
        v = Target::op_bin(e, lex::LexTokenPipe, sz, false, v,
                           codegen_value_constant(1));
        return Target::op_bitop(
            e, sz == 8 ? cc::BuiltinId::Clzll : cc::BuiltinId::Clz, sz, v);
    }
    case cc::BuiltinId::Rotl8:
    case cc::BuiltinId::Rotl16:
    case cc::BuiltinId::Rotl32:
    case cc::BuiltinId::Rotl64:
    case cc::BuiltinId::Rotr8:
    case cc::BuiltinId::Rotr16:
    case cc::BuiltinId::Rotr32:
    case cc::BuiltinId::Rotr64: {
        int bits = 8 << ((x->builtin_id() - cc::BuiltinId::Rotl8) & 3);
        int size = 0;
        if (bits == 64) {
            size = 8;
        } else {
            size = 4;
        }
        bool left = x->builtin_id() < cc::BuiltinId::Rotr8;
        CodegenValue mask = codegen_value_constant(bits - 1);
        CodegenValue value = walk_value_emit_t<Target>(e, arg[0]);
        CodegenValue count = walk_value_emit_t<Target>(e, arg[1]);
        int r = walk_value_to_register_t<Target>(e, &value);
        if (bits < 32)
            Target::op_ext(e, r, bits / 8, false);
        count =
            Target::op_bin(e, lex::LexTokenAmpersand, size, false, count, mask);
        int s = walk_value_to_register_t<Target>(e, &count);
        CodegenValue reverse = Target::op_bin(
            e, lex::LexTokenMinus, size, false, codegen_value_constant(0),
            walk_value_from_register_t<Target>(
                walk_register_duplicate_t<Target>(e, s)));
        reverse = Target::op_bin(e, lex::LexTokenAmpersand, size, false,
                                 reverse, mask);
        CodegenValue part1 = Target::op_bin(
            e, left ? lex::LexTokenLessLess : lex::LexTokenGreaterGreater, size,
            false,
            walk_value_from_register_t<Target>(
                walk_register_duplicate_t<Target>(e, r)),
            walk_value_from_register_t<Target>(s));
        CodegenValue part2 = Target::op_bin(
            e, left ? lex::LexTokenGreaterGreater : lex::LexTokenLessLess, size,
            false, walk_value_from_register_t<Target>(r), reverse);
        CodegenValue result =
            Target::op_bin(e, lex::LexTokenPipe, size, false, part1, part2);
        if (bits < 32)
            Target::op_ext(e, walk_value_to_register_t<Target>(e, &result),
                           bits / 8, false);
        return result;
    }
    case cc::BuiltinId::Bitreverse8:
    case cc::BuiltinId::Bitreverse16:
    case cc::BuiltinId::Bitreverse32:
    case cc::BuiltinId::Bitreverse64: {
        /* bits swapped in pairs, pairs in nibbles, nibbles in bytes; then the bytes; then shifted down */
        static constexpr std::array<uint64_t, 3> m = {0x5555555555555555ull,
                                                      0x3333333333333333ull,
                                                      0x0f0f0f0f0f0f0f0full};
        int bits = 8 << (x->builtin_id() - cc::BuiltinId::Bitreverse8);
        CodegenValue v = walk_value_emit_t<Target>(e, arg[0]);
        int r = 0;

        if (v.kind == CodegenValueConstant) {
            uint64_t u = static_cast<uint64_t>(v.integer) &
                         (bits == 64 ? ~0ull : (1ull << bits) - 1),
                     o = 0;

            for (int i = 0; i < bits; i++)
                o |= ((u >> i) & 1) << (bits - 1 - i);
            return codegen_value_constant(static_cast<I128>(o));
        }
        r = walk_value_to_register_t<Target>(e, &v);
        if (bits < 64)
            Target::op_ext(e, r, bits / 8, false);
        for (int k = 0; k < 3; k++) {
            CodegenValue lo =
                Target::op_bin(e, lex::LexTokenAmpersand, 8, false,
                               walk_value_from_register_t<Target>(
                                   walk_register_duplicate_t<Target>(e, r)),
                               codegen_value_constant(static_cast<I128>(
                                   m[static_cast<size_t>(k)])));
            CodegenValue hi =
                Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false,
                               walk_value_from_register_t<Target>(r),
                               codegen_value_constant(1 << k));

            hi = Target::op_bin(e, lex::LexTokenAmpersand, 8, false, hi,
                                codegen_value_constant(static_cast<I128>(
                                    m[static_cast<size_t>(k)])));
            lo = Target::op_bin(e, lex::LexTokenLessLess, 8, false, lo,
                                codegen_value_constant(1 << k));
            r = Target::op_bin(e, lex::LexTokenPipe, 8, false, lo, hi)
                    .register_number;
        }
        v = Target::op_bitop(e, cc::BuiltinId::Bswap64, 8,
                             walk_value_from_register_t<Target>(r));
        if (bits < 64)
            v = Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false, v,
                               codegen_value_constant(64 - bits));
        return v;
    }
    case cc::BuiltinId::Addc:
    case cc::BuiltinId::Subc: {
        /* (arm64 only: elsewhere the front end gives these a C body, builtin-body.cpp)
           x +- y +- carry_in; *carry_out = the carry (borrow) of either step.  Up to 32 bits
           in 64, the carry says that the exact result has bits above (2 when both steps carry); 64 bits by two compares */
        cc::AstQualifiedType ty = x->ty,
                             tc = ast_type(c, ast_node(c, arg[3])->ty)->base,
                             wide = codegen_type_primitive(
                                 cc::AstTypeKind::UnsignedLongLong);
        int bits = walk_type_size_t<Target>(c, ty) * 8;
        bool add = x->builtin_id() == cc::BuiltinId::Addc;
        int op = 0;
        if (add) {
            op = lex::LexTokenPlus;
        } else {
            op = lex::LexTokenMinus;
        }
        std::array<CodegenValue, 3> v{};
        for (int k = 0; k < 3; k++)
            v[static_cast<size_t>(k)] = walk_value_convert_t<Target>(
                e,
                walk_value_convert_t<Target>(
                    e, walk_value_emit_t<Target>(e, arg[k]),
                    ast_node(c, arg[k])->ty, ty),
                ty, wide);
        CodegenLvalue l = walk_lvalue_from_value_t<Target>(
            e, walk_value_emit_t<Target>(e, arg[3]), tc);
        CodegenValue sum{}, carry{};
        if (bits < 64) {
            sum = Target::op_bin(e, op, 8, false,
                                 Target::op_bin(e, op, 8, false, v[0], v[1]),
                                 v[2]);
            int rs = walk_value_to_register_t<Target>(e, &sum),
                cp = Target::op_treg(e);
            Target::op_mov(e, cp, rs);
            carry = Target::op_cmp(
                e, lex::LexTokenExclamationEqual, 8, false,
                Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false,
                               walk_value_from_register_t<Target>(cp),
                               codegen_value_constant(bits)),
                codegen_value_constant(0));
            sum = walk_value_from_register_t<Target>(rs);
        } else {
            std::array<int, 3> r{};
            for (int k = 0; k < 3; k++)
                r[static_cast<size_t>(k)] = walk_value_to_register_t<Target>(
                    e, &v[static_cast<size_t>(k)]);
            /* s1 = a op b; c1 = add ? s1 < a : a < b */
            int a2 = Target::op_treg(e), s1c = Target::op_treg(e);
            Target::op_mov(e, a2, r[0]);
            CodegenValue s1 = Target::op_bin(
                e, op, 8, false, walk_value_from_register_t<Target>(r[0]),
                walk_value_from_register_t<Target>(r[1]));
            int rs1 = walk_value_to_register_t<Target>(e, &s1);
            Target::op_mov(e, s1c, rs1);
            CodegenValue c1{};
            if (add) {
                c1 = Target::op_cmp(e, lex::LexTokenLess, 8, false,
                                    walk_value_from_register_t<Target>(s1c),
                                    walk_value_from_register_t<Target>(a2));
            } else {
                Target::op_tfree(e, s1c);
                c1 = Target::op_cmp(e, lex::LexTokenLess, 8, false,
                                    walk_value_from_register_t<Target>(a2),
                                    walk_value_from_register_t<Target>(r[1]));
            }
            if (add)
                Target::op_tfree(e, r[1]);
            /* s2 = s1 op ci; c2 = add ? s2 < s1 : s1 < ci */
            int s1d = Target::op_treg(e), cid = Target::op_treg(e);
            Target::op_mov(e, s1d, rs1);
            Target::op_mov(e, cid, r[2]);
            sum = Target::op_bin(e, op, 8, false,
                                 walk_value_from_register_t<Target>(rs1),
                                 walk_value_from_register_t<Target>(r[2]));
            int rs = walk_value_to_register_t<Target>(e, &sum), s2c = 0;
            CodegenValue c2{};
            if (add) {
                Target::op_tfree(e, cid);
                s2c = Target::op_treg(e);
                Target::op_mov(e, s2c, rs);
                c2 = Target::op_cmp(e, lex::LexTokenLess, 8, false,
                                    walk_value_from_register_t<Target>(s2c),
                                    walk_value_from_register_t<Target>(s1d));
            } else {
                c2 = Target::op_cmp(e, lex::LexTokenLess, 8, false,
                                    walk_value_from_register_t<Target>(s1d),
                                    walk_value_from_register_t<Target>(cid));
            }
            carry = Target::op_bin(e, lex::LexTokenPipe, 4, false, c1, c2);
            sum = walk_value_from_register_t<Target>(rs);
        }
        carry = walk_value_convert_t<Target>(
            e, carry, codegen_type_primitive(cc::AstTypeKind::Int), tc);
        int rc = walk_value_to_register_t<Target>(e, &carry);
        Target::op_store(e, rc, &l, walk_type_size_t<Target>(c, tc));
        Target::op_tfree(e, rc);
        walk_lvalue_free_t<Target>(e, &l);
        return walk_value_convert_t<Target>(e, sum, wide, ty);
    }
    case cc::BuiltinId::AddOverflow:
    case cc::BuiltinId::SubOverflow:
    case cc::BuiltinId::MulOverflow: {
        if (Target::op_i128mem() &&
            (walk_type_size_t<Target>(c, ast_node(c, arg[0])->ty) > 8 ||
             walk_type_size_t<Target>(c, ast_node(c, arg[1])->ty) > 8 ||
             (codegen_type_is_bitint(
                  c, ast_type(c, ast_node(c, arg[2])->ty)->base) &&
              walk_type_size_t<Target>(
                  c, ast_type(c, ast_node(c, arg[2])->ty)->base) > 8))) {
            int selected_3 = 0;
            if (x->builtin_id() == cc::BuiltinId::AddOverflow) {
                selected_3 = lex::LexTokenPlus;
            } else if (x->builtin_id() == cc::BuiltinId::SubOverflow) {
                selected_3 = lex::LexTokenMinus;
            } else {
                selected_3 = lex::LexTokenStar;
            }
            return walk_overflow_wide_emit_t<Target>(e, arg, selected_3);
        }
        if (walk_type_size_t<Target>(c, ast_node(c, arg[0])->ty) <= 8 &&
            walk_type_size_t<Target>(c, ast_node(c, arg[1])->ty) <= 8 &&
            (ast_type_kind(c, ast_type(c, ast_node(c, arg[2])->ty)->base) ==
                 cc::AstTypeKind::Int128 ||
             ast_type_kind(c, ast_type(c, ast_node(c, arg[2])->ty)->base) ==
                 cc::AstTypeKind::Uint128) &&
            !codegen_type_is_bitint(
                c, ast_type(c, ast_node(c, arg[2])->ty)->base) &&
            Target::op_i128mem()) {
            /*
			 * Operands of up to 64 bits, a 128-bit result: the exact value fits 128 bits
			 * (two unsigned 64-bit factors as unsigned 128, the rest as signed 128), so
			 * the overflow is its sign against the result's signedness.
			 */
            cc::AstQualifiedType ta = ast_node(c, arg[0])->ty,
                                 tb = ast_node(c, arg[1])->ty,
                                 tr =
                                     ast_type(c, ast_node(c, arg[2])->ty)->base,
                                 w = codegen_type_primitive(
                                     cc::AstTypeKind::Int128);
            int op = 0;
            if (x->builtin_id() == cc::BuiltinId::AddOverflow) {
                op = lex::LexTokenPlus;
            } else if (x->builtin_id() == cc::BuiltinId::SubOverflow) {
                op = lex::LexTokenMinus;
            } else {
                op = lex::LexTokenStar;
            }
            bool uu = op == lex::LexTokenStar &&
                      !walk_type_is_signed_t<Target>(c, ta) &&
                      !walk_type_is_signed_t<Target>(c, tb);
            CodegenValue a = walk_value_convert_t<Target>(
                             e, walk_value_emit_t<Target>(e, arg[0]), ta, w),
                         b4 = walk_value_convert_t<Target>(
                             e, walk_value_emit_t<Target>(e, arg[1]), tb, w),
                         r{}, d{};
            CodegenLvalue hi{};
            int rr = 0, s = 0;

            r = Target::op_wbin(e, op, true, a, b4);
            d = walk_value_emit_t<Target>(e, arg[2]);
            {
                CodegenLvalue l = walk_lvalue_from_value_t<Target>(e, d, tr);

                r = walk_lvalue_store_memory_t<Target>(
                    e, &l, tr, r); /* (the stored object's address) */
            }
            rr = walk_value_to_register_t<Target>(e, &r);
            if (uu == walk_type_is_signed_t<Target>(c, tr)) {
                /* unsigned x unsigned into signed, or anything else into unsigned: the sign bit */
                hi = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                                 .register_number = (uint8_t)rr, .align = 8,
                                 .offset = 8);
                s = Target::op_treg(e);
                Target::op_load(e, s, &hi, 8, false);
                Target::op_tfree(e, rr);
                return Target::op_bin(e, lex::LexTokenGreaterGreater, 8, false,
                                      walk_value_from_register_t<Target>(s),
                                      codegen_value_constant(63));
            }
            Target::op_tfree(e, rr);
            return codegen_value_constant(0);
        }
        /* the exact result in 128 bits; overflow when it differs from the stored one extended back */
        cc::AstQualifiedType ta = ast_node(c, arg[0])->ty,
                             tb = ast_node(c, arg[1])->ty,
                             tr = ast_type(c, ast_node(c, arg[2])->ty)->base,
                             w = codegen_type_primitive(
                                 cc::AstTypeKind::Int128);
        int op = 0;
        if (x->builtin_id() == cc::BuiltinId::AddOverflow) {
            op = lex::LexTokenPlus;
        } else if (x->builtin_id() == cc::BuiltinId::SubOverflow) {
            op = lex::LexTokenMinus;
        } else {
            op = lex::LexTokenStar;
        }
        CodegenValue a{}, b3{}, r{}, lo{}, back{};
        CodegenLvalue l{};
        int rr = 0, cp = 0, rs = 0;

        if (walk_type_size_t<Target>(c, ta) > 8 ||
            walk_type_size_t<Target>(c, tb) > 8 ||
            walk_type_size_t<Target>(c, tr) > 8 || !Target::op_i128mem())
            walk_unsupported_fail(e, n, "a 128-bit overflow builtin");
        a = walk_value_convert_t<Target>(
            e, walk_value_emit_t<Target>(e, arg[0]), ta, w);
        b3 = walk_value_convert_t<Target>(
            e, walk_value_emit_t<Target>(e, arg[1]), tb, w);
        r = Target::op_wbin(e, op, true, a, b3);
        l = walk_lvalue_from_value_t<Target>(
            e, walk_value_emit_t<Target>(e, arg[2]), tr);
        rr = walk_value_to_register_t<Target>(e, &r);
        cp = Target::op_treg(e);
        Target::op_mov(e, cp, rr);
        lo = walk_value_convert_t<Target>(
            e,
            VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                        .register_number = (uint8_t)cp),
            w, tr);
        if (codegen_type_is_bitint(c, tr) && ast_type(c, tr)->n < 64) {
            unsigned shift = 64 - ast_type(c, tr)->n;

            lo = Target::op_bin(e, lex::LexTokenLessLess, 8, false, lo,
                                codegen_value_constant(shift));
            lo = Target::op_bin(e, lex::LexTokenGreaterGreater, 8,
                                codegen_type_is_signed(c, tr), lo,
                                codegen_value_constant(shift));
        }
        rs = walk_value_to_register_t<Target>(e, &lo);
        Target::op_store(e, rs, &l, walk_type_size_t<Target>(c, tr));
        walk_lvalue_free_t<Target>(e, &l);
        back = walk_value_convert_t<Target>(e, lo, tr, w);
        return Target::op_wcmp(e, lex::LexTokenExclamationEqual, true,
                               VCC_LITERAL(CodegenValue,
                                           .kind = CodegenValueRegister,
                                           .register_number = (uint8_t)rr),
                               back);
    }
    case cc::BuiltinId::IsinfSign:
    case cc::BuiltinId::Fpclassify:
        return walk_float_class_emit_t<Target>(e, n);
    case cc::BuiltinId::Isnan:
    case cc::BuiltinId::Isinf:
    case cc::BuiltinId::Isfinite:
    case cc::BuiltinId::Isnormal:
    case cc::BuiltinId::Issignaling: {
        cc::AstQualifiedType at = ast_node(c, arg[0])->ty;
        if (walk_type_is_quad_t<Target>(c, at) &&
            x->builtin_id() != cc::BuiltinId::Issignaling)
            return walk_float_class_emit_t<Target>(e, n);
        CodegenValue v = walk_value_emit_t<Target>(e, arg[0]);
        int sz = walk_type_size_t<Target>(c, at);

        if (walk_type_is_quad_t<Target>(c, at)) {
            /* Signaling quad NaN: all-one exponent, nonzero fraction,
			   and a clear quiet bit. Preserve the low word as sticky. */
            CodegenLvalue l = walk_lvalue_from_value_t<Target>(e, v, at), h = l;
            int lo = Target::op_treg(e), hi = Target::op_treg(e);
            codegen_lvalue_advance(&h, 8);
            Target::op_load(e, lo, &l, 8, false);
            Target::op_load(e, hi, &h, 8, false);
            walk_lvalue_free_t<Target>(e, &l);
            CodegenValue sticky =
                Target::op_cmp(e, lex::LexTokenExclamationEqual, 8, false,
                               walk_value_from_register_t<Target>(lo),
                               codegen_value_constant(0));
            CodegenValue bits =
                Target::op_bin(e, lex::LexTokenAmpersand, 8, false,
                               walk_value_from_register_t<Target>(hi),
                               codegen_value_constant(0x7fffffffffffffffULL));
            bits = Target::op_bin(e, lex::LexTokenPipe, 8, false, bits, sticky);
            bits =
                Target::op_bin(e, lex::LexTokenMinus, 8, false, bits,
                               codegen_value_constant(0x7fff000000000001ULL));
            return Target::op_cmp(e, lex::LexTokenLess, 8, false, bits,
                                  codegen_value_constant(0x7fffffffffffULL));
        }
        if (walk_type_is_in_memory_t<Target>(e, at)) {
            /* x87 stores an explicit integer bit next to its 63 fraction bits. */
            CodegenLvalue l = walk_lvalue_from_value_t<Target>(e, v, at),
                          hi = l;
            int re = Target::op_treg(e);
            CodegenValue exp{}, mant{};

            codegen_lvalue_advance(&hi, 8);
            Target::op_load(e, re, &hi, 2, false);
            exp = Target::op_bin(e, lex::LexTokenAmpersand, 4, false,
                                 walk_value_from_register_t<Target>(re),
                                 codegen_value_constant(0x7fff));
            re = Target::op_treg(e);
            Target::op_load(e, re, &l, 8, false);
            walk_lvalue_free_t<Target>(e, &l);
            CodegenValue sig = walk_value_from_register_t<Target>(re);
            CodegenValue integer = codegen_value_constant(0);
            if (x->builtin_id() == cc::BuiltinId::Isfinite ||
                x->builtin_id() == cc::BuiltinId::Isnormal ||
                x->builtin_id() == cc::BuiltinId::Isnan)
                integer = Target::op_cmp(
                    e, lex::LexTokenGreaterEqual, 8, false,
                    walk_value_from_register_t<Target>(
                        walk_register_duplicate_t<Target>(e,
                                                          sig.register_number)),
                    codegen_value_constant(static_cast<I128>(1) << 63));
            if (x->builtin_id() == cc::BuiltinId::Isfinite ||
                x->builtin_id() == cc::BuiltinId::Isnormal) {
                CodegenValue valid = integer;
                if (x->builtin_id() == cc::BuiltinId::Isfinite) {
                    CodegenValue zeroexp =
                        Target::op_cmp(e, lex::LexTokenEqualEqual, 4, false,
                                       walk_value_from_register_t<Target>(
                                           walk_register_duplicate_t<Target>(
                                               e, exp.register_number)),
                                       codegen_value_constant(0));
                    valid = Target::op_bin(e, lex::LexTokenPipe, 4, false,
                                           valid, zeroexp);
                } else
                    exp = Target::op_bin(e, lex::LexTokenMinus, 4, false, exp,
                                         codegen_value_constant(1));
                I128 selected_4 = 0;
                if (x->builtin_id() == cc::BuiltinId::Isnormal) {
                    selected_4 = 0x7ffe;
                } else {
                    selected_4 = 0x7fff;
                }
                exp = Target::op_cmp(e, lex::LexTokenLess, 4, false, exp,
                                     codegen_value_constant(selected_4));
                Target::op_tfree(e, sig.register_number);
                return Target::op_bin(e, lex::LexTokenAmpersand, 4, false, exp,
                                      valid);
            }
            if (x->builtin_id() == cc::BuiltinId::Issignaling) {
                /* Unsupported encodings (integer bit clear) are quiet NaNs. */
                mant = Target::op_bin(
                    e, lex::LexTokenMinus, 8, false, sig,
                    codegen_value_constant((static_cast<I128>(1) << 63) + 1));
                mant = Target::op_cmp(
                    e, lex::LexTokenLess, 8, false, mant,
                    codegen_value_constant((static_cast<I128>(1) << 62) - 1));
                exp = Target::op_cmp(e, lex::LexTokenEqualEqual, 4, false, exp,
                                     codegen_value_constant(0x7fff));
                return Target::op_bin(e, lex::LexTokenAmpersand, 4, false, exp,
                                      mant);
            }
            CodegenValue unsupported = codegen_value_constant(0);
            if (x->builtin_id() == cc::BuiltinId::Isnan) {
                CodegenValue nonzero =
                    Target::op_cmp(e, lex::LexTokenExclamationEqual, 4, false,
                                   walk_value_from_register_t<Target>(
                                       walk_register_duplicate_t<Target>(
                                           e, exp.register_number)),
                                   codegen_value_constant(0));
                CodegenValue nointeger =
                    Target::op_bin(e, lex::LexTokenCaret, 4, false, integer,
                                   codegen_value_constant(1));
                unsupported = Target::op_bin(e, lex::LexTokenAmpersand, 4,
                                             false, nonzero, nointeger);
            }
            mant = Target::op_cmp(
                e,
                x->builtin_id() == cc::BuiltinId::Isnan
                    ? lex::LexTokenExclamationEqual
                    : lex::LexTokenEqualEqual,
                8, false, sig,
                codegen_value_constant(static_cast<I128>(1) << 63));
            exp = Target::op_cmp(e, lex::LexTokenEqualEqual, 4, false, exp,
                                 codegen_value_constant(0x7fff));
            CodegenValue result =
                Target::op_bin(e, lex::LexTokenAmpersand, 4, false, exp, mant);
            if (x->builtin_id() == cc::BuiltinId::Isnan) {
                return Target::op_bin(e, lex::LexTokenPipe, 4, false, result,
                                      unsupported);
            }
            return result;
        }
        v = Target::op_fbits(e, v, sz);
        I128 selected_5 = 0;
        if (sz == 2) {
            selected_5 = 0x7fffULL;
        } else if (sz == 4) {
            selected_5 = 0x7fffffffULL;
        } else {
            selected_5 = 0x7fffffffffffffffULL;
        }
        v = Target::op_bin(e, lex::LexTokenAmpersand, 8, false, v,
                           codegen_value_constant(selected_5));
        if (x->builtin_id() == cc::BuiltinId::Issignaling) {
            v = Target::op_bin(
                e, lex::LexTokenMinus, 8, false, v,
                codegen_value_constant(ast_type_kind(c, at) ==
                                               cc::AstTypeKind::Bfloat16
                                           ? 0x7f81ULL
                                       : sz == 2 ? 0x7c01ULL
                                       : sz == 4 ? 0x7f800001ULL
                                                 : 0x7ff0000000000001ULL));
            return Target::op_cmp(
                e, lex::LexTokenLess, 8, false, v,
                codegen_value_constant(
                    ast_type_kind(c, at) == cc::AstTypeKind::Bfloat16 ? 0x3fULL
                    : sz == 2                                         ? 0x1ffULL
                    : sz == 4 ? 0x3fffffULL
                              : 0x7ffffffffffffULL));
        }
        if (x->builtin_id() == cc::BuiltinId::Isnormal) {
            v = Target::op_bin(
                e, lex::LexTokenGreaterGreater, 8, false, v,
                codegen_value_constant(
                    ast_type_kind(c, at) == cc::AstTypeKind::Bfloat16 ? 7
                    : sz == 2                                         ? 10
                    : sz == 4                                         ? 23
                                                                      : 52));
            v = Target::op_bin(e, lex::LexTokenMinus, 8, false, v,
                               codegen_value_constant(1));
            return Target::op_cmp(
                e, lex::LexTokenLess, 8, false, v,
                codegen_value_constant(
                    ast_type_kind(c, at) == cc::AstTypeKind::Bfloat16 ? 0xfe
                    : sz == 2                                         ? 0x1e
                    : sz == 4                                         ? 0xfe
                                                                      : 0x7fe));
        }
        return Target::op_cmp(
            e,
            x->builtin_id() == cc::BuiltinId::Isnan   ? lex::LexTokenGreater
            : x->builtin_id() == cc::BuiltinId::Isinf ? lex::LexTokenEqualEqual
                                                      : lex::LexTokenLess,
            8, false, v,
            codegen_value_constant(
                ast_type_kind(c, at) == cc::AstTypeKind::Bfloat16 ? 0x7f80ULL
                : sz == 2                                         ? 0x7c00ULL
                : sz == 4 ? 0x7f800000ULL
                          : 0x7ff0000000000000ULL));
    }
    case cc::BuiltinId::Signbit: {
        cc::AstQualifiedType at = ast_node(c, arg[0])->ty;
        CodegenValue v = walk_value_emit_t<Target>(e, arg[0]);

        if (walk_type_is_in_memory_t<Target>(e, at)) {
            /* the sign is bit 15 of the top word (x87: of its 10 bytes) */
            CodegenLvalue l = walk_lvalue_from_value_t<Target>(e, v, at);
            int r = Target::op_treg(e);

            if (walk_type_is_quad_t<Target>(c, at)) {
                codegen_lvalue_advance(&l, 14);
            } else {
                codegen_lvalue_advance(&l, 8);
            }
            Target::op_load(e, r, &l, 2, false);
            walk_lvalue_free_t<Target>(e, &l);
            return Target::op_bin(e, lex::LexTokenGreaterGreater, 4, false,
                                  VCC_LITERAL(CodegenValue,
                                              .kind = CodegenValueRegister,
                                              .register_number = (uint8_t)r),
                                  codegen_value_constant(15));
        }
        v = Target::op_fbits(e, v, walk_type_size_t<Target>(c, at));
        return Target::op_bin(
            e, lex::LexTokenGreaterGreater, 8, false, v,
            codegen_value_constant(walk_type_size_t<Target>(c, at) * 8 - 1));
    }
    case cc::BuiltinId::Isgreater:
    case cc::BuiltinId::Isgreaterequal:
    case cc::BuiltinId::Isless:
    case cc::BuiltinId::Islessequal:
    case cc::BuiltinId::Islessgreater:
    case cc::BuiltinId::Isunordered: {
        static constexpr std::array ops = std::to_array<int>(
            {lex::LexTokenGreater, lex::LexTokenGreaterEqual, lex::LexTokenLess,
             lex::LexTokenLessEqual, WalkFloatCompareOrderedNotEqual,
             WalkFloatCompareUnordered});
        cc::AstQualifiedType at = ast_node(c, arg[0])->ty,
                             bt = ast_node(c, arg[1])->ty;
        cc::AstQualifiedType ct =
            walk_operation_type_t<Target>(c, lex::LexTokenPlus, at, bt);
        CodegenValue a = walk_value_emit_t<Target>(e, arg[0]),
                     b2 = walk_right_operand_emit_t<Target>(e, &a, arg[1], at);

        a = walk_value_convert_t<Target>(e, a, at, ct);
        b2 = walk_value_convert_t<Target>(e, b2, bt, ct);
        return Target::op_fcmp(e,
                               ops[x->builtin_id() - cc::BuiltinId::Isgreater] |
                                   WalkFloatCompareQuiet,
                               ct, a, b2);
    }
    case cc::BuiltinId::VaStart: {
        int r = walk_valist_emit_t<Target>(e, arg[0]);

        e->msabi = cc::valist_is_ms(c, ast_node(c, arg[0])->ty);
        Target::op_variadic_start(e, r);
        Target::op_tfree(e, r);
        return codegen_value_constant(0);
    }
    case cc::BuiltinId::VaEnd: {
        CodegenValue v = walk_value_emit_t<Target>(e, arg[0]);

        walk_value_free_t<Target>(e, &v);
        return codegen_value_constant(0);
    }
    case cc::BuiltinId::VaCopy: {
        int rd = walk_valist_emit_t<Target>(e, arg[0]),
            rs = walk_valist_emit_t<Target>(e, arg[1]);

        /* (the Microsoft va_list: a char *, whatever the target's own is) */
        Target::op_copy(
            e, rd, rs,
            cc::valist_is_ms(c, ast_node(c, arg[0])->ty)
                ? 8
                : codegen_type_size(c, ast_type(c, c->t_valist)->kind ==
                                               cc::AstTypeKind::Array
                                           ? ast_type(c, c->t_valist)->base
                                           : c->t_valist));
        Target::op_tfree(e, rd);
        Target::op_tfree(e, rs);
        return codegen_value_constant(0);
    }
    default: {
        cc::Value cv{};

        if (cc::eval(c, n, &cv)) {
            if (cv.kind == cc::ValueKind::Integer)
                return codegen_value_constant(
                    cv.i); /* __builtin_classify_type ... */
            if (cv.kind == cc::ValueKind::Float) {
                walk_scalar_check_t<Target>(e, n, x->ty);
                return walk_float_constant_t<Target>(
                    e, x->ty, cv.f,
                    cv.ld ? cv.q : common::softfloat_of_double(cv.f));
            }
        }
        break;
    }
    }

    snprintf(b.data(), b.size(), "builtin %d", ast_node(c, n)->aux);
    codegen_fatal_report(e, ast_node(c, n)->loc,
                         "%s is not supported by the shared code generator yet",
                         b.data());
}

/* ---------------- expressions ---------------- */

/* a const (not volatile) global with a constant initializer: its value (arm64's const_global) */
template <class Target>
static bool walk_global_constant_value_t(CodegenContext *e, uint32_t s,
                                         cc::Value *cv)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *y = nullptr;

    s = codegen_symbol_canonical(c, s);
    y = &c->syms[s];
    return y->kind == cc::AstSymbolKind::Variable &&
           !codegen_symbol_is_local_variable(c, s) &&
           (cc::ast_type_qualifiers(y->ty) &
            (cc::AstQualifierConst | cc::AstQualifierVolatile)) ==
               cc::AstQualifierConst &&
           (codegen_type_is_integer(c, y->ty) ||
            (codegen_type_is_float(c, y->ty) &&
             codegen_type_size(c, y->ty) != 2)) &&
           !walk_type_is_wide_t<Target>(c, y->ty) && y->body &&
           ast_node(c, y->body)->op != cc::AstNodeKind::Initializer &&
           cc::eval(c, y->body, cv) &&
           cv->kind == (codegen_type_is_integer(c, y->ty)
                            ? cc::ValueKind::Integer
                            : cc::ValueKind::Float);
}

/* Integer storage and operation widths need not equal _BitInt precision.
   Normalize every produced value, including loads and call results, before
   another expression observes it. Wide values use private temporary storage. */
template <class Target>
CodegenValue walk_value_emit_t(CodegenContext *e, uint32_t n)
{
    if (n && n == e->reuse_from)
        n = e->reuse_to;
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType t = ast_node(c, n)->ty;

    if (codegen_type_is_bitint_big(c, t))
        return Target::op_bigcvt(e, walk_value_emit_inner_t<Target>(e, n), t,
                                 t);
    if (!codegen_type_is_bitint(c, t)) [[likely]]
        return walk_value_emit_inner_t<Target>(e, n);
    CodegenValue v = walk_value_emit_inner_t<Target>(e, n);
    return walk_bitint_value_normalize_t<Target>(e, v, t);
}

template <class Target>
static CodegenValue walk_value_emit_inner_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);

    if (port::stack_guard_low()) [[unlikely]]
        codegen_fatal_report(e, x->loc, "expression nested too deeply");
    switch (x->op) {
    case cc::AstNodeKind::BitintNumber:
        return Target::op_bigconst(e, x->ty, &c->lists[x->a], 0);
    case cc::AstNodeKind::Number:
        if (codegen_type_is_bitint_big(c, x->ty))
            return Target::op_bigconst(e, x->ty, nullptr, c->ipool[x->a]);
        if (walk_type_is_in_memory_t<Target>(e, x->ty))
            return Target::op_wconst(e, c->ipool[x->a]); /* common::Int128 */
        return walk_value_constant_t<Target>(c, c->ipool[x->a], x->ty);
    case cc::AstNodeKind::Variable: {
        const cc::Sym *y = &c->syms[x->a];

        if (y->kind == cc::AstSymbolKind::Enumerator)
            return codegen_value_constant(y->val);
        if (y->kind == cc::AstSymbolKind::Function) {
            uint32_t s = codegen_symbol_canonical(c, x->a);

            codegen_reference_note(e,
                                   reference_make(CodegenReferenceSymbol, s));
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueAddress,
                               .reference =
                                   reference_make(CodegenReferenceSymbol, s));
        }
        {
            CodegenValue k{};

            if (walk_symbol_constant_get_t<Target>(e, x->a, &k))
                return k;
        }
        {
            cc::Value cv{};

            if (codegen_type_is_integer(c, x->ty) &&
                walk_global_constant_value_t<Target>(e, x->a, &cv))
                return codegen_value_constant(
                    codegen_integer_truncate(c, cv.i, x->ty));
            /* a const float or double with a constant initializer: its value,
               as clang at every level (long double keeps its load: cv.f is a
               double; a NaN too, whose payload cv.f may not keep) */
            if (codegen_type_is_float(c, x->ty) &&
                !codegen_type_is_long_double(c, x->ty) &&
                walk_global_constant_value_t<Target>(e, x->a, &cv) &&
                !isnan(cv.f))
                return walk_float_constant_t<Target>(e, x->ty, cv.f, 0);
        }
        if (y->sc == cc::AstStorageClass::Register &&
            codegen_symbol_attributes(c, x->a)->asmname &&
            !codegen_symbol_is_local_variable(c, x->a)) {
            /* a global register variable read (current_stack_pointer: register ... asm("rsp")) */
            const char *rn =
                c->strs[codegen_symbol_attributes(c, x->a)->asmname - 1].s;

            if (!strcmp(rn, "rsp") || !strcmp(rn, "esp") || !strcmp(rn, "sp"))
                return walk_value_from_register_t<Target>(Target::op_spget(e));
            walk_unsupported_fail(
                e, n,
                "a global register variable other than the stack pointer");
        }
        walk_scalar_check_t<Target>(e, n, x->ty);
        CodegenLvalue l = walk_lvalue_emit_t<Target>(e, n);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AstNodeKind::CompoundLiteral: {
        CodegenLvalue l = walk_lvalue_emit_t<Target>(e, n);

        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AstNodeKind::Index: {
        uint32_t as = 0;
        int64_t ak = 0;
        int i = 0;
        CodegenValue folded = {};

        if (walk_const_object_read_t<Target>(e, n, &folded, false))
            return folded;
        if (walk_array_element_of_t<Target>(e, n, &as, &ak) &&
            (i = walk_array_element_find_t<Target>(e, as, ak)) >= 0)
            return codegen_value_constant(
                e->walk_state->array_elements[i].value);
        if (!codegen_type_is_array(c, x->ty) &&
            !codegen_type_is_function(c, x->ty))
            walk_scalar_check_t<Target>(e, n, x->ty);
        CodegenLvalue l = walk_lvalue_emit_t<Target>(e, n);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AstNodeKind::CallInto: {
        CodegenLvalue to = walk_lvalue_emit_t<Target>(e, x->a);
        int r = Target::op_laddr(e, &to);
        CodegenLvalue at = {.kind = CodegenLvalueFrame,
                            .align = 8,
                            .offset = walk_slot_temporary_t<Target>(e, 8, 8)};
        cc::AstQualifiedType rt = ast_node(c, x->b)->ty;

        Target::op_store(e, r, &at, 8);
        Target::op_tfree(e, r);
        if (walk_type_is_in_memory_t<Target>(e, rt) &&
            (!target_is_windows(c) || c->o->microsoft_abi)) {
            e->call_destination = at.offset;
            CodegenValue done = walk_value_emit_t<Target>(e, x->b);

            walk_value_free_t<Target>(e, &done);
        } else {
            /* a result in registers (or Windows' convention): copied */
            CodegenValue from = walk_value_emit_t<Target>(e, x->b);
            int rs = walk_value_to_register_t<Target>(e, &from);
            int rd = Target::op_treg(e);

            Target::op_load(e, rd, &at, 8, false);
            Target::op_copy(e, rd, rs, codegen_type_size(c, rt));
            Target::op_tfree(e, rs);
            Target::op_tfree(e, rd);
        }
        return codegen_value_constant(0);
    }
    case cc::AstNodeKind::ResultObject:
    case cc::AstNodeKind::String:
    case cc::AstNodeKind::Member:
    case cc::AstNodeKind::Dereference: {
        CodegenValue folded = {};

        if (x->op == cc::AstNodeKind::Member &&
            walk_const_object_read_t<Target>(e, n, &folded, false))
            return folded;
        if (!codegen_type_is_array(c, x->ty) &&
            !codegen_type_is_function(c, x->ty))
            walk_scalar_check_t<Target>(e, n, x->ty);
        CodegenLvalue l = walk_lvalue_emit_t<Target>(e, n);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AstNodeKind::Address: {
        CodegenLvalue l{};

        if (ast_node(c, x->a)->op == cc::AstNodeKind::LabelAddress)
            return walk_value_emit_t<Target>(e, x->a);
        if (ast_node(c, x->a)->op == cc::AstNodeKind::Variable &&
            c->syms[ast_node(c, x->a)->a].kind == cc::AstSymbolKind::Function) {
            uint32_t s = codegen_symbol_canonical(c, ast_node(c, x->a)->a);

            codegen_reference_note(e,
                                   reference_make(CodegenReferenceSymbol, s));
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueAddress,
                               .reference =
                                   reference_make(CodegenReferenceSymbol, s));
        }
        l = walk_lvalue_emit_t<Target>(e, x->a);
        if (l.kind == CodegenLvalueSymbol)
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueAddress,
                               .reference = l.reference, .integer = l.offset);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &l));
    }
    case cc::AstNodeKind::Cast: {
        if (x->c)
            return walk_value_emit_t<Target>(e, x->c);
        if (ast_type_kind(c, x->ty) == cc::AstTypeKind::Void) {
            walk_discarded_emit_t<Target>(e, x->a);
            return codegen_value_constant(0);
        }
        cc::Value cv{};

        /* (int)k for a const double k = 1.0: folded, as clang -O2 */
        if (codegen_type_is_integer(c, x->ty) &&
            !walk_type_is_wide_t<Target>(c, x->ty) &&
            ast_type_kind(c, x->ty) != cc::AstTypeKind::Bool &&
            ast_node(c, x->a)->op == cc::AstNodeKind::Variable &&
            codegen_type_is_float(c, ast_node(c, x->a)->ty) &&
            !codegen_type_is_long_double(c, ast_node(c, x->a)->ty) &&
            walk_global_constant_value_t<Target>(e, ast_node(c, x->a)->a,
                                                 &cv) &&
            cv.f > -9.2e18 && cv.f < 9.2e18) {
            I128 v = static_cast<I128>(static_cast<int64_t>(cv.f));

            if (codegen_integer_truncate(c, v, x->ty) ==
                v) /* (in range: else UB, left to the code) */
                return codegen_value_constant(v);
        }
        return walk_cast_emit_t<Target>(e, n);
    }
    case cc::AstNodeKind::Unary:
        return walk_unary_emit_t<Target>(e, n);
    case cc::AstNodeKind::Binary:
        return walk_binary_emit_t<Target>(e, n);
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
        return walk_condition_value_t<Target>(e, n);
    case cc::AstNodeKind::Assign:
        return walk_assignment_emit_t<Target>(e, n);
    case cc::AstNodeKind::PreIncrement:
    case cc::AstNodeKind::PreDecrement:
    case cc::AstNodeKind::PostIncrement:
    case cc::AstNodeKind::PostDecrement:
        return walk_increment_emit_t<Target>(e, n);
    case cc::AstNodeKind::Conditional:
        return walk_ternary_emit_t<Target>(e, n);
    case cc::AstNodeKind::Comma: {
        walk_discarded_emit_t<Target>(e, x->a);
        return walk_value_emit_t<Target>(e, x->b);
    }
    case cc::AstNodeKind::Call:
        return walk_call_emit_t<Target>(e, n);
    case cc::AstNodeKind::StatementExpression:
        return walk_statement_expression_emit_t<Target>(e, n);
    case cc::AstNodeKind::LabelAddress:
        codegen_reference_note(e, reference_make(CodegenReferenceLabel, x->a));
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueAddress,
                           .reference =
                               reference_make(CodegenReferenceLabel, x->a));
    case cc::AstNodeKind::Builtin:
        return walk_builtin_emit_t<Target>(e, n);
    case cc::AstNodeKind::VaArg: {
        int ra = walk_valist_emit_t<Target>(e, x->a), rp = 0;
        CodegenLvalue l{};

        walk_scalar_check_t<Target>(e, n, x->ty);
        e->msabi = cc::valist_is_ms(c, ast_node(c, x->a)->ty);
        rp = Target::op_variadic_next(e, ra, x->ty);
        Target::op_tfree(e, ra);
        l = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueRegister,
                        .register_number = (uint8_t)rp, .align = 8);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AstNodeKind::FloatNumber: {
        U128 q = 0;

        walk_scalar_check_t<Target>(e, n, x->ty);
        if (walk_type_is_in_memory_t<Target>(e, x->ty))
            memcpy(&q, &c->fpool[x->a + 1], 16);
        return walk_float_constant_t<Target>(e, x->ty, c->fpool[x->a], q);
    }
    case cc::AstNodeKind::SizeofVla:
        if (x->aux == 1) {
            walk_vla_sizes_evaluate_t<Target>(e, x->b, false);
            return walk_vla_bytes_t<Target>(e, x->b);
        }
        if (x->a && ast_node(c, x->a)->op == cc::AstNodeKind::Variable &&
            codegen_symbol_is_local_variable(c, ast_node(c, x->a)->a) &&
            (ast_type(c, c->syms[ast_node(c, x->a)->a].ty)->flags &
             cc::AstTypeFlagVla)) {
            CodegenLvalue l = {
                .kind = CodegenLvalueFrame,
                .align = 8,
                .offset =
                    walk_local_slot_t<Target>(e, ast_node(c, x->a)->a) + 16};
            int r = Target::op_treg(e);

            Target::op_load(e, r, &l, 8, false);
            return walk_value_from_register_t<Target>(r);
        }
        if (x->a) {
            CodegenValue operand = walk_value_emit_t<Target>(e, x->a);

            walk_value_free_t<Target>(e, &operand);
        }
        return walk_vla_bytes_t<Target>(e, x->b);
    case cc::AstNodeKind::Complex: {
        /* a _Complex value from its parts: both into a temporary object, its address */
        cc::AstQualifiedType et =
            c->types.tags[ast_type(c, x->ty)->aux].f[0].ty;
        auto es = static_cast<int64_t>(codegen_type_size(c, et));
        CodegenLvalue d = {.kind = CodegenLvalueFrame,
                           .align = codegen_type_alignment(c, et),
                           .offset = walk_slot_temporary_t<Target>(
                               e, 2 * static_cast<uint64_t>(es),
                               codegen_type_alignment(c, x->ty))};

        for (int k = 0; k < 2;
             k++, codegen_lvalue_advance(&d, static_cast<uint64_t>(es))) {
            uint32_t selected = 0;
            if (k) {
                selected = x->b;
            } else {
                selected = x->a;
            }
            CodegenValue v = walk_value_emit_t<Target>(e, selected);

            if (walk_type_is_in_memory_t<Target>(e, et)) {
                v = walk_lvalue_store_memory_t<Target>(e, &d, et, v);
                walk_value_free_t<Target>(e, &v);
            } else {
                int r = walk_value_to_register_t<Target>(e, &v);

                Target::op_store(e, r, &d, static_cast<int>(es));
                Target::op_tfree(e, r);
            }
        }
        d.offset -= 2 * es;
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &d));
    }
    case cc::AstNodeKind::Zero:
        /* a zero value of its type: a scalar's constant, else a zeroed temporary object */
        if (codegen_type_is_float(c, x->ty))
            return walk_float_constant_t<Target>(e, x->ty, 0.0, 0);
        if (codegen_type_is_bitint_big(c, x->ty))
            walk_unsupported_fail(e, n, "a zero _BitInt wider than 64 bits");
        if (!walk_type_is_in_memory_t<Target>(e, x->ty) &&
            !codegen_type_is_record(c, x->ty) &&
            !codegen_type_is_array(c, x->ty))
            return walk_value_constant_t<Target>(c, 0, x->ty);
        [[fallthrough]];
    case cc::AstNodeKind::Initializer: {
        /* a braced initializer used as a value (a temporary, an argument, an
           assignment's source): built in a temporary object of its type,
           and the value is that object, as a compound literal's */
        uint64_t size = codegen_type_size(c, x->ty);
        uint32_t align = codegen_type_alignment(c, x->ty);
        CodegenLvalue l = {
            .kind = CodegenLvalueFrame,
            .align = align,
            .offset = walk_slot_temporary_t<Target>(e, size ? size : 1, align)};

        walk_initializer_emit_t<Target>(e, &l, x->ty, n);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    default:
        walk_unsupported_fail(e, n, walk_node_kind_name_t<Target>(x->op));
    }
}

/* ---------------- conditions: branches, not values ---------------- */

/* whether pointer expression n is null (1) or not (0) from what the walker knows: a null pointer constant, a string
   literal, a read of a const table's pointer element; -1 unknown */
template <class Target>
static int walk_pointer_nullness_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    cc::Value cv = {};
    CodegenValue v = {};

    n = codegen_expression_casts_strip(c, n);
    if (ast_node(c, n)->op == cc::AstNodeKind::String)
        return 0;
    if (ast_node(c, n)->op == cc::AstNodeKind::Number && cc::eval(c, n, &cv) &&
        cv.kind == cc::ValueKind::Integer)
        return cv.i == 0;
    if ((ast_node(c, n)->op == cc::AstNodeKind::Member ||
         ast_node(c, n)->op == cc::AstNodeKind::Index) &&
        codegen_type_is_pointer(c, ast_node(c, n)->ty) &&
        walk_const_object_read_t<Target>(e, n, &v, true)) {
        if (!codegen_type_is_pointer(c, ast_node(c, n)->ty))
            return -1;
        /* probe: the read folds; zero-initialized or a string's address */
        CodegenValue r = {};
        if (walk_const_object_read_t<Target>(e, n, &r, false)) {
            if (r.kind == CodegenValueConstant)
                return r.integer == 0;
            if (r.kind == CodegenValueAddress &&
                reference_kind(r.reference) == CodegenReferenceString)
                return 0;
        }
    }
    return -1;
}

/* Evaluate integer expressions after binding locals, without emitting code or
   changing the shared AST. The caller rejects side effects and volatile reads. */
template <class Target>
static bool walk_integer_value_evaluate_t(CodegenContext *e, uint32_t n,
                                          I128 *out)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    cc::Value cv{};
    I128 a = 0, b = 0, v = 0;
    CodegenValue k{};
    if (!codegen_type_is_integer(c, x->ty) ||
        codegen_type_is_bitint_big(c, x->ty))
        return false;
    if (x->op == cc::AstNodeKind::Builtin &&
        x->builtin_id() == cc::BuiltinId::ConstantP) {
        *out = walk_builtin_constant_p_t<Target>(e, c->lists[x->b]);
        return true;
    }
    if ((x->op == cc::AstNodeKind::Number ||
         x->op == cc::AstNodeKind::Variable ||
         x->op == cc::AstNodeKind::Builtin) &&
        cc::eval(c, n, &cv) && cv.kind == cc::ValueKind::Integer) {
        *out = codegen_integer_truncate(c, cv.i, x->ty);
        return true;
    }
    switch (x->op) {
    case cc::AstNodeKind::Variable:
        if (!walk_symbol_constant_get_t<Target>(e, x->a, &k))
            return false;
        *out = k.integer;
        return true;
    case cc::AstNodeKind::Cast:
        if (x->cast_kind() == cc::AstCastKind::FloatToInteger &&
            ast_node(c, x->a)->op == cc::AstNodeKind::Variable) {
            const cc::Sym *y = &c->syms[ast_node(c, x->a)->a];
            if ((cc::ast_type_qualifiers(y->ty) &
                 (cc::AstQualifierConst | cc::AstQualifierVolatile)) !=
                    cc::AstQualifierConst ||
                (y->flags & cc::AstSymbolFlagWeak) || !y->body ||
                !cc::eval(c, y->body, &cv) || cv.kind != cc::ValueKind::Float)
                return false;
            *out = codegen_integer_truncate(
                c,
                common::softfloat_to_integer_saturating(
                    cv.ld ? cv.q : common::softfloat_of_double(cv.f),
                    static_cast<int>(codegen_type_size(c, x->ty) * 8),
                    walk_type_is_signed_t<Target>(c, x->ty)),
                x->ty);
            return true;
        }
        if (!codegen_type_is_integer(c, ast_node(c, x->a)->ty) ||
            !walk_integer_value_evaluate_t<Target>(e, x->a, &a))
            return false;
        if (x->cast_kind() == cc::AstCastKind::Bool) {
            *out = static_cast<I128>(a != 0);
        } else {
            *out = codegen_integer_truncate(c, a, x->ty);
        }
        return true;
    case cc::AstNodeKind::Unary:
        if (!walk_integer_value_evaluate_t<Target>(e, x->a, &a))
            return false;
        switch (x->aux) {
        case lex::LexTokenPlus:
            v = a;
            break;
        case lex::LexTokenMinus:
        case lex::LexTokenTilde: {
            common::IntegerOperation operation =
                common::IntegerOperation::Complement;
            if (x->aux == lex::LexTokenMinus)
                operation = common::IntegerOperation::Negate;
            v = common::integer_operate(operation,
                                        codegen::integer_type(c, x->ty), a, 0)
                    .value;
            break;
        }
        case lex::LexTokenExclamation:
            v = !a;
            break;
        default:
            return false;
        }
        *out = codegen_integer_truncate(c, v, x->ty);
        return true;
    case cc::AstNodeKind::Binary:
        if ((x->aux == lex::LexTokenEqualEqual ||
             x->aux == lex::LexTokenExclamationEqual) &&
            codegen_type_is_pointer(c, ast_node(c, x->a)->ty) &&
            codegen_type_is_pointer(c, ast_node(c, x->b)->ty)) {
            int ln = walk_pointer_nullness_t<Target>(e, x->a),
                rn = walk_pointer_nullness_t<Target>(e, x->b);

            /* one side a null constant or a non-null address and the other known too (string literals alone are
               not compared: two distinct ones may be merged) */
            if (ln >= 0 && rn >= 0 && (ln == 1 || rn == 1)) {
                bool same = ln == rn; /* both null */
                *out = static_cast<I128>(same);
                if (x->aux != lex::LexTokenEqualEqual)
                    *out = static_cast<I128>(!same);
                return true;
            }
        }
        if (!walk_integer_value_evaluate_t<Target>(e, x->a, &a)) {
            int known = 0;
            if (codegen_type_is_integer(c, ast_node(c, x->a)->ty)) {
                known = codegen_condition_fold(e, n);
            } else {
                known = -1;
            }
            if (known < 0)
                return false;
            *out = known;
            return true;
        }
        if ((x->aux == lex::LexTokenLessLess ||
             x->aux == lex::LexTokenGreaterGreater) &&
            (a == 0 || (a == -1 && x->aux == lex::LexTokenGreaterGreater &&
                        walk_type_is_signed_t<Target>(c, x->ty)))) {
            *out = a;
            return true;
        }
        if (!walk_integer_value_evaluate_t<Target>(e, x->b, &b))
            return false;
        if (walk_operator_is_comparison(x->aux))
            v = walk_comparison_fold_t<Target>(
                x->aux, walk_type_is_signed_t<Target>(c, ast_node(c, x->a)->ty),
                a, b);
        else if (!walk_integer_fold_t<Target>(c, x->aux, x->ty, a, b, &v))
            return false;
        *out = codegen_integer_truncate(c, v, x->ty);
        return true;
    case cc::AstNodeKind::Member:
    case cc::AstNodeKind::Index:
        if (!walk_const_object_read_t<Target>(e, n, &k, false) ||
            k.kind != CodegenValueConstant)
            return false;
        *out = codegen_integer_truncate(c, k.integer, x->ty);
        return true;
    case cc::AstNodeKind::Comma:
        return walk_integer_value_evaluate_t<Target>(e, x->b, out);
    case cc::AstNodeKind::Conditional:
        if (!walk_integer_value_evaluate_t<Target>(e, x->a, &a))
            return false;
        if (a && !x->b) {
            *out = codegen_integer_truncate(c, a, x->ty);
            return true;
        }
        {
            uint32_t selected = 0;
            if (a) {
                selected = x->b;
            } else {
                selected = x->c;
            }
            return walk_integer_value_evaluate_t<Target>(e, selected, out);
        }
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr: {
        bool ka = walk_integer_value_evaluate_t<Target>(e, x->a, &a),
             kb = walk_integer_value_evaluate_t<Target>(e, x->b, &b);
        if (x->op == cc::AstNodeKind::LogicalAnd && ((ka && !a) || (kb && !b)))
            *out = 0;
        else if (x->op == cc::AstNodeKind::LogicalOr &&
                 ((ka && a) || (kb && b)))
            *out = 1;
        else if (ka && kb) {
            if (x->op == cc::AstNodeKind::LogicalAnd) {
                *out = static_cast<I128>(a && b);
            } else {
                *out = static_cast<I128>(a || b);
            }
        } else
            return false;
        return true;
    }
    default:
        return false;
    }
}

/* The existing range/comparison analysis is machine-independent. Its floating
   facts recognize library calls by name, so do not use it when builtins were
   disabled. Side effects and volatile reads must still execute. */
template <class Target> int walk_condition_fold_t(CodegenContext *e, uint32_t n)
{
    I128 v = 0;
    if (!e->unit->options->opt)
        return -1;
    int known = 0;
    if (!e->unit->cleanups_disabled) {
        known = em_const_truth(e, n, walk_builtin_constant_p_t<Target>);
    } else {
        known = -1;
    }
    if (known >= 0)
        return known;
    if (codegen_expression_has_side_effects(e->compile_context, n))
        return -1;
    if (walk_integer_value_evaluate_t<Target>(e, n, &v))
        return v != 0;
    if (e->unit->options->no_builtin)
        return -1;
    for (auto disabled_builtin : e->unit->options->disabled_builtins)
        if (disabled_builtin)
            return -1;
    return codegen_condition_fold(e, n);
}

/* what `__builtin_expect(condition, k)` says of the condition: k's truth, if that is a constant (nothing asks at -O0) */
template <class Target>
static std::optional<bool> walk_expected_truth_t(CodegenContext *e,
                                                 const cc::Node *x)
{
    I128 v = 0;

    if (!e->unit->options->opt || x->builtin_id() != cc::BuiltinId::Expect ||
        !walk_integer_value_evaluate_t<Target>(
            e, e->compile_context->lists[x->b + 1], &v))
        return std::nullopt;
    return v != 0;
}

/* walk_condition_emit_t of an operand of n, of which `expected` is known */
template <class Target>
static void walk_condition_operand_t(CodegenContext *e, uint32_t operand,
                                     bool jump_if, uint32_t lbl,
                                     std::optional<bool> expected)
{
    walk_state_get_t<Target>(e)->condition_expected = expected;
    walk_condition_emit_t<Target>(e, operand, jump_if, lbl);
}

/* walk_condition_emit_t, its operands' branches marked; the function's last branch to lbl is n's own */
template <class Target>
static void walk_condition_branch_t(CodegenContext *e, uint32_t n, bool jump_if,
                                    uint32_t lbl, std::optional<bool> expected)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    int known = walk_condition_fold_t<Target>(e, n);

    if (known >= 0) {
        if (known == static_cast<int>(jump_if))
            Target::op_jump(e, lbl),
                walk_state_get_t<Target>(e)->condition_jumped =
                    true; /* (always: what follows is dead) */
        return;
    }

    switch (x->op) {
    case cc::AstNodeKind::Builtin:
        if (x->builtin_id() == cc::BuiltinId::Expect ||
            x->builtin_id() == cc::BuiltinId::ExpectProb) {
            /* Branch on the original condition. Materializing !!expr here
			 * would turn a compare-and-branch into a chain of setccs. */
            for (uint32_t i = 1; i < x->c; i++) {
                CodegenValue v =
                    walk_value_emit_t<Target>(e, c->lists[x->b + i]);
                walk_value_free_t<Target>(e, &v);
            }
            if (std::optional<bool> said = walk_expected_truth_t<Target>(e, x))
                expected = said;
            walk_condition_operand_t<Target>(e, c->lists[x->b], jump_if, lbl,
                                             expected);
            return;
        }
        break;
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr: {
        bool is_and = x->op == cc::AstNodeKind::LogicalAnd;
        /* (a && b that holds has both; one that does not says nothing of a) */
        std::optional<bool> left;
        if (expected == is_and)
            left = expected;

        if (is_and != jump_if) {
            /* a && b falls through when false: both must hold (or one hold for ||) */
            walk_state_get_t<Target>(e)->condition_jumped = false;
            walk_condition_operand_t<Target>(e, x->a, jump_if, lbl, left);
            if (walk_state_get_t<Target>(e)->condition_jumped)
                return; /* (a decided it: b is dead, __builtin_constant_p(x) && ...) */
            walk_condition_operand_t<Target>(e, x->b, jump_if, lbl, expected);
        } else {
            uint32_t skip = walk_label_new_t<Target>(e);

            walk_state_get_t<Target>(e)->condition_jumped = false;
            walk_condition_operand_t<Target>(e, x->a, !jump_if, skip, left);
            if (!walk_state_get_t<Target>(e)
                     ->condition_jumped) /* (else b is dead: a always goes past it) */
                walk_condition_operand_t<Target>(e, x->b, jump_if, lbl,
                                                 expected);
            walk_label_place_t<Target>(e, skip);
            walk_state_get_t<Target>(e)->condition_jumped =
                false; /* (skip falls through) */
        }
        return;
    }
    case cc::AstNodeKind::Unary:
        if (x->aux == lex::LexTokenExclamation) {
            if (expected)
                expected = !*expected;
            walk_condition_operand_t<Target>(e, x->a, !jump_if, lbl, expected);
            return;
        }
        break;
    case cc::AstNodeKind::Binary: {
        uint32_t operand = 0;
        int bound = em_cmpbounds(e, n, &operand);
        int repeated = em_repeated_integer(e, n);
        if (repeated == EmIdZero || repeated == EmIdTrue) {
            if ((repeated == EmIdTrue) == jump_if)
                Target::op_jump(e, lbl),
                    walk_state_get_t<Target>(e)->condition_jumped = true;
            return;
        }
        if (bound >= 0) {
            CodegenValue v = walk_value_emit_t<Target>(e, operand);
            walk_value_free_t<Target>(e, &v);
            if (bound == static_cast<int>(jump_if))
                Target::op_jump(e, lbl),
                    walk_state_get_t<Target>(e)->condition_jumped = true;
            return;
        }
        if (walk_operator_is_comparison(x->aux) &&
            !codegen_type_is_float(c, ast_node(c, x->a)->ty) &&
            !walk_type_is_in_memory_t<Target>(e, ast_node(c, x->a)->ty)) {
            cc::AstQualifiedType lt = ast_node(c, x->a)->ty;
            int op = x->aux;
            CodegenValue a{}, b{};

            walk_scalar_check_t<Target>(e, x->a, lt);
            a = walk_value_emit_t<Target>(e, x->a);
            b = walk_right_operand_emit_t<Target>(e, &a, x->b, lt);
            if (a.kind == CodegenValueConstant &&
                b.kind == CodegenValueConstant) {
                if (walk_comparison_fold_t<Target>(
                        op, walk_type_is_signed_t<Target>(c, lt),
                        codegen_integer_truncate(c, a.integer, lt),
                        codegen_integer_truncate(c, b.integer, lt)) == jump_if)
                    Target::op_jump(e, lbl),
                        walk_state_get_t<Target>(e)->condition_jumped =
                            true; /* (always: what follows is dead) */
                return;
            }
            if (!jump_if) {
                if (op == lex::LexTokenLess) {
                    op = lex::LexTokenGreaterEqual;
                } else if (op == lex::LexTokenLessEqual) {
                    op = lex::LexTokenGreater;
                } else if (op == lex::LexTokenGreater) {
                    op = lex::LexTokenLessEqual;
                } else if (op == lex::LexTokenGreaterEqual) {
                    op = lex::LexTokenLess;
                } else if (op == lex::LexTokenEqualEqual) {
                    op = lex::LexTokenExclamationEqual;
                } else {
                    op = lex::LexTokenEqualEqual;
                }
            }
            Target::op_cmpbr(e, op,
                             codegen_type_is_pointer(c, lt)
                                 ? 8
                                 : walk_operation_width_t<Target>(c, lt),
                             walk_type_is_signed_t<Target>(c, lt), a, b, lbl);
            return;
        }
        break;
    }
    case cc::AstNodeKind::Cast:
        if ((x->cast_kind() == cc::AstCastKind::Bool ||
             x->cast_kind() == cc::AstCastKind::Nop ||
             x->cast_kind() == cc::AstCastKind::Integer) &&
            !codegen_type_is_float(c, ast_node(c, x->a)->ty) &&
            walk_type_size_t<Target>(c, x->ty) >=
                walk_type_size_t<Target>(c, ast_node(c, x->a)->ty)) {
            walk_condition_operand_t<Target>(e, x->a, jump_if, lbl, expected);
            return;
        }
        break;
    case cc::AstNodeKind::Comma: {
        CodegenValue v = walk_value_emit_t<Target>(e, x->a);

        walk_value_free_t<Target>(e, &v);
        walk_condition_operand_t<Target>(e, x->b, jump_if, lbl, expected);
        return;
    }
    default:
        break;
    }
    walk_scalar_check_t<Target>(e, n, x->ty);
    {
        CodegenValue v = walk_value_emit_t<Target>(e, n);

        if (codegen_type_is_float(c, x->ty) ||
            walk_type_is_wide_t<Target>(c, x->ty) ||
            codegen_type_is_bitint_big(c, x->ty)) {
            v = walk_value_convert_t<Target>(
                e, v, x->ty,
                codegen_type_primitive(
                    cc::AstTypeKind::Bool)); /* != 0.0 (NaN is true) */
            Target::op_brz(e, v, 4, jump_if, lbl);
            return;
        }
        if (v.kind == CodegenValueConstant) {
            if ((v.integer != 0) == jump_if)
                Target::op_jump(e, lbl),
                    walk_state_get_t<Target>(e)->condition_jumped =
                        true; /* (always: what follows is dead) */
            return;
        }
        if (v.kind == CodegenValueAddress &&
            !walk_symbol_address_may_be_zero_t<Target>(c, v)) {
            if (jump_if)
                Target::op_jump(e, lbl),
                    walk_state_get_t<Target>(e)->condition_jumped =
                        true; /* (always: what follows is dead) */
            return;
        }
        Target::op_brz(e, v,
                       codegen_type_is_pointer(c, x->ty)
                           ? 8
                           : walk_operation_width_t<Target>(c, x->ty),
                       jump_if, lbl);
    }
}

/* to lbl if (n != 0) == jump_if */
template <class Target>
void walk_condition_emit_t(CodegenContext *e, uint32_t n, bool jump_if,
                           uint32_t lbl)
{
    const std::optional<bool> expected =
        std::exchange(walk_state_get_t<Target>(e)->condition_expected, {});
    const uint32_t first = virbuild_insn_count(e);

    walk_condition_branch_t<Target>(e, n, jump_if, lbl, expected);
    if (expected)
        virbuild_branch_expect(e, first, lbl, *expected == jump_if);
}

/* for the walker files compiled on their own */
template void walk_array_elements_clear_t<VirbuildWalkTarget>(CodegenContext *e,
                                                              uint32_t s);
template void walk_bitfield_initialize_t<VirbuildWalkTarget>(
    CodegenContext *e, const CodegenLvalue *l, cc::AstQualifiedType t,
    uint32_t init, bool is_volatile);
template void walk_condition_emit_t<VirbuildWalkTarget>(CodegenContext *e,
                                                        uint32_t n,
                                                        bool jump_if,
                                                        uint32_t lbl);
template int walk_condition_fold_t<VirbuildWalkTarget>(CodegenContext *e,
                                                       uint32_t n);
template bool
walk_expression_is_constant_t<VirbuildWalkTarget>(CodegenContext *e,
                                                  uint32_t n);
template int64_t walk_local_slot_t<VirbuildWalkTarget>(CodegenContext *e,
                                                       uint32_t s);
template CodegenValue walk_lvalue_reload_t<VirbuildWalkTarget>(
    CodegenContext *e, const CodegenLvalue *l, cc::AstQualifiedType t);
template void walk_lvalue_store_t<VirbuildWalkTarget>(CodegenContext *e,
                                                      const CodegenLvalue *l,
                                                      cc::AstQualifiedType t,
                                                      CodegenValue *v);
template void walk_discarded_emit_t<VirbuildWalkTarget>(CodegenContext *e,
                                                        uint32_t n);
template CodegenValue walk_lvalue_store_memory_t<VirbuildWalkTarget>(
    CodegenContext *e, CodegenLvalue *l, cc::AstQualifiedType t,
    CodegenValue v);
template bool
walk_symbol_address_may_be_zero_t<VirbuildWalkTarget>(cc::Unit *c,
                                                      CodegenValue v);
template bool
walk_type_is_in_memory_t<VirbuildWalkTarget>(CodegenContext *e,
                                             cc::AstQualifiedType t);
template bool walk_type_is_signed_t<VirbuildWalkTarget>(cc::Unit *c,
                                                        cc::AstQualifiedType t);
template bool walk_type_is_wide_t<VirbuildWalkTarget>(cc::Unit *c,
                                                      cc::AstQualifiedType t);
template int walk_type_size_t<VirbuildWalkTarget>(cc::Unit *c,
                                                  cc::AstQualifiedType t);
template CodegenValue
walk_value_convert_t<VirbuildWalkTarget>(CodegenContext *e, CodegenValue v,
                                         cc::AstQualifiedType from,
                                         cc::AstQualifiedType to);
template CodegenValue walk_value_emit_t<VirbuildWalkTarget>(CodegenContext *e,
                                                            uint32_t n);
template void walk_value_free_t<VirbuildWalkTarget>(CodegenContext *e,
                                                    const CodegenValue *v);
template int walk_value_to_register_t<VirbuildWalkTarget>(CodegenContext *e,
                                                          CodegenValue *v);
template void walk_vla_declare_t<VirbuildWalkTarget>(CodegenContext *e,
                                                     uint32_t s, bool zero);
template void walk_vla_sizes_evaluate_t<VirbuildWalkTarget>(
    CodegenContext *e, cc::AstQualifiedType t, bool pure);

/* what code outside the walker calls: this instantiation's target */
template CodegenLvalue walk_lvalue_emit_t<VirbuildWalkTarget>(CodegenContext *e,
                                                              uint32_t n);

void virbuild_walk_array_elements_clear(CodegenContext *e, uint32_t s)
{
    walk_array_elements_clear_t<VirbuildWalkTarget>(e, s);
}

int64_t virbuild_walk_local_slot(CodegenContext *e, uint32_t s)
{
    return walk_local_slot_t<VirbuildWalkTarget>(e, s);
}

CodegenLvalue virbuild_walk_lvalue_emit(CodegenContext *e, uint32_t n)
{
    return walk_lvalue_emit_t<VirbuildWalkTarget>(e, n);
}

CodegenValue virbuild_walk_lvalue_reload(CodegenContext *e,
                                         const CodegenLvalue *l,
                                         cc::AstQualifiedType t)
{
    return walk_lvalue_reload_t<VirbuildWalkTarget>(e, l, t);
}

void virbuild_walk_lvalue_store_register(CodegenContext *e,
                                         const CodegenLvalue *l,
                                         cc::AstQualifiedType t, int r)
{
    walk_lvalue_store_register_t<VirbuildWalkTarget>(e, l, t, r);
}

bool virbuild_walk_type_is_in_memory(CodegenContext *e, cc::AstQualifiedType t)
{
    return walk_type_is_in_memory_t<VirbuildWalkTarget>(e, t);
}

bool virbuild_walk_parameter_constant_get(CodegenContext *e, uint32_t s,
                                          CodegenValue *v)
{
    return walk_parameter_constant_get_t<VirbuildWalkTarget>(e, s, v);
}

bool virbuild_walk_type_is_signed(cc::Unit *c, cc::AstQualifiedType t)
{
    return walk_type_is_signed_t<VirbuildWalkTarget>(c, t);
}

int virbuild_walk_type_size(cc::Unit *c, cc::AstQualifiedType t)
{
    return walk_type_size_t<VirbuildWalkTarget>(c, t);
}

CodegenValue virbuild_walk_value_emit(CodegenContext *e, uint32_t n)
{
    return walk_value_emit_t<VirbuildWalkTarget>(e, n);
}

int virbuild_walk_value_to_register(CodegenContext *e, CodegenValue *v)
{
    return walk_value_to_register_t<VirbuildWalkTarget>(e, v);
}

bool walk_type_is_signed(cc::Unit *c, cc::AstQualifiedType t)
{
    return walk_type_is_signed_t<VirbuildWalkTarget>(c, t);
}

bool walk_type_is_wide(cc::Unit *c, cc::AstQualifiedType t)
{
    return walk_type_is_wide_t<VirbuildWalkTarget>(c, t);
}

bool walk_type_is_in_memory(CodegenContext *e, cc::AstQualifiedType t)
{
    return walk_type_is_in_memory_t<VirbuildWalkTarget>(e, t);
}

void walk_array_elements_clear(CodegenContext *e, uint32_t s)
{
    walk_array_elements_clear_t<VirbuildWalkTarget>(e, s);
}

} // namespace codegen

} // extern "C++"
