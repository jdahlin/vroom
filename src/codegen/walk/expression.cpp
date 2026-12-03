/*
 * expression.c: the walker's expressions: types and values, constant folding, lvalues, bit-fields,
 * conversions, operators, VLAs, calls, builtins, and conditions that branch instead of producing a
 * value.  The one place that decides what a C expression means for every CPU (walk.h).
 *
 * Every function is a template, walk_f_t<Target>, instantiated for x86-64's direct lowering (walk_f) and
 * for the VIR builder (virbuild_walk_f).  So nothing in this file may call a CPU
 * directly: every operation goes through WALK_LOWER(), and what the CPU cannot do is for it to refuse (walk_unsupported_fail
 * or eerror, which under VIR makes the function fall back to the direct emitter instead of
 * failing the TU).  A value (val) is a constant, a symbol address with offset, or a physical register
 * the walker has allocated and must free (walk_value_free); getting this ownership wrong leaks a register.  Folding agrees with the hardware through codegen_integer_truncate and
 * the opt/ recipes, and is gated by -O1 (cc_options.opt) where clang does it only with optimisation.
 */
#include "common/literal.h"
#include "walk.h"
#include "templates.h"
#include "port/stack-guard.h"
#include "common/softfloat.h"
#include "common/span.h"

/* ---------------- types and values ---------------- */

template <class Target>
int walk_type_size_t(cc::Context *c, cc::ast_qualified_type t)
{
    uint64_t n = KIND(c, t) == cc::AST_TYPE_VOID ? 0 : codegen_type_size(c, t);

    if (n > 8) {
        return 16;
    } else {
        return static_cast<int>(n);
    }
}

template <class Target>
bool walk_type_is_signed_t(cc::Context *c, cc::ast_qualified_type t)
{
    return !codegen_type_is_pointer(c, t) && codegen_type_is_integer(c, t) &&
           codegen_type_is_signed(c, t);
}

/* the width an integer operation of type t runs at */
template <class Target>
static int walk_operation_width_t(cc::Context *c, cc::ast_qualified_type t)
{
    if (walk_type_size_t<Target>(c, t) > 4) {
        return 8;
    } else {
        return 4;
    }
}

static __attribute__((noinline, cold, noreturn)) void
walk_unsupported_fail(codegen_context *e, uint32_t n, const char *what)
{
    cc::Context *c = e->compile_context;

    codegen_fatal_report(e, N(n)->loc,
                         "%s is not supported by the shared code generator yet",
                         what);
}

/* what a node kind is called in a refusal (a statement kind reaching an
   expression is a bug in the producer of the AST, not a missing feature) */
template <class Target> static const char *walk_node_kind_name_t(unsigned op)
{
    static const char *const nm[cc::AST_NODE_KIND_COUNT] = {
        [cc::AST_NODE_NONE] = "an empty expression",
        [cc::AST_NODE_NUMBER] = "an integer constant",
        [cc::AST_NODE_FLOAT_NUMBER] = "a floating constant",
        [cc::AST_NODE_BITINT_NUMBER] = "a _BitInt constant",
        [cc::AST_NODE_STRING] = "a string literal",
        [cc::AST_NODE_VARIABLE] = "a variable",
        [cc::AST_NODE_MEMBER] = "a member",
        [cc::AST_NODE_INDEX] = "an index",
        [cc::AST_NODE_CALL] = "a call",
        [cc::AST_NODE_BUILTIN] = "a builtin",
        [cc::AST_NODE_CAST] = "a cast",
        [cc::AST_NODE_UNARY] = "a unary operation",
        [cc::AST_NODE_ADDRESS] = "an address-of",
        [cc::AST_NODE_DEREFERENCE] = "a dereference",
        [cc::AST_NODE_PRE_INCREMENT] = "a pre-increment",
        [cc::AST_NODE_PRE_DECREMENT] = "a pre-decrement",
        [cc::AST_NODE_POST_INCREMENT] = "a post-increment",
        [cc::AST_NODE_POST_DECREMENT] = "a post-decrement",
        [cc::AST_NODE_BINARY] = "a binary operation",
        [cc::AST_NODE_LOGICAL_AND] = "a logical and",
        [cc::AST_NODE_LOGICAL_OR] = "a logical or",
        [cc::AST_NODE_ASSIGN] = "an assignment",
        [cc::AST_NODE_CONDITIONAL] = "a conditional",
        [cc::AST_NODE_COMMA] = "a comma expression",
        [cc::AST_NODE_SIZEOF_VLA] = "sizeof of a VLA",
        [cc::AST_NODE_STATEMENT_EXPRESSION] = "a statement expression",
        [cc::AST_NODE_COMPOUND_LITERAL] = "a compound literal",
        [cc::AST_NODE_INITIALIZER] = "an initializer list",
        [cc::AST_NODE_DESIGNATOR] = "a designator outside an initializer",
        [cc::AST_NODE_LABEL_ADDRESS] = "a label address",
        [cc::AST_NODE_VA_ARG] = "va_arg",
        [cc::AST_NODE_ZERO] = "an implicit zero value",
        [cc::AST_NODE_COMPLEX] = "a complex value",
        [cc::AST_NODE_BLOCK] = "a block statement in an expression",
        [cc::AST_NODE_EXPRESSION] = "an expression statement in an expression",
        [cc::AST_NODE_DECLARATION] = "a declaration in an expression",
        [cc::AST_NODE_IF] = "an if statement in an expression",
        [cc::AST_NODE_WHILE] = "a while statement in an expression",
        [cc::AST_NODE_DO] = "a do statement in an expression",
        [cc::AST_NODE_FOR] = "a for statement in an expression",
        [cc::AST_NODE_SWITCH] = "a switch statement in an expression",
        [cc::AST_NODE_CASE] = "a case label in an expression",
        [cc::AST_NODE_DEFAULT] = "a default label in an expression",
        [cc::AST_NODE_LABEL] = "a label in an expression",
        [cc::AST_NODE_GOTO] = "a goto in an expression",
        [cc::AST_NODE_GOTO_INDIRECT] = "a computed goto in an expression",
        [cc::AST_NODE_BREAK] = "a break in an expression",
        [cc::AST_NODE_CONTINUE] = "a continue in an expression",
        [cc::AST_NODE_RETURN] = "a return in an expression",
        [cc::AST_NODE_ASM] = "an asm statement in an expression"};

    if (op < cc::AST_NODE_KIND_COUNT && nm[op])
        return nm[op];
    return "this expression";
}

template <class Target>
static void walk_scalar_check_t(codegen_context *e, uint32_t n,
                                cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    int k = KIND(c, t);

    if ((k == cc::AST_TYPE_INT128 || k == cc::AST_TYPE_UINT128) &&
        !Target::op_i128mem())
        walk_unsupported_fail(e, n, "__int128");
}

template <class Target>
bool walk_type_is_wide_t(cc::Context *c, cc::ast_qualified_type t)
{
    return KIND(c, t) == cc::AST_TYPE_INT128 ||
           KIND(c, t) == cc::AST_TYPE_UINT128;
}

template <class Target>
bool walk_type_is_in_memory_t(codegen_context *e, cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;

    switch (KIND(c, t)) {
    case cc::AST_TYPE_BITINT:
    case cc::AST_TYPE_UNSIGNED_BITINT:
    case cc::AST_TYPE_STRUCT:
    case cc::AST_TYPE_UNION:
    case cc::AST_TYPE_ARRAY:
    case cc::AST_TYPE_VECTOR:
    case cc::AST_TYPE_SVE_BUILTIN:
    case cc::AST_TYPE_FLOAT128:
        return true;
    case cc::AST_TYPE_LONG_DOUBLE:
        return Target::op_ldmem();
    case cc::AST_TYPE_INT128:
    case cc::AST_TYPE_UINT128:
        return Target::op_i128mem();
    default:
        return false;
    }
}

/* t is IEEE binary128: __float128, or long double off x86-64 (arm64 Linux; x86-64's is x87) */
template <class Target>
static bool walk_type_is_quad_t(cc::Context *c, cc::ast_qualified_type t)
{
    return KIND(c, t) == cc::AST_TYPE_FLOAT128 ||
           (KIND(c, t) == cc::AST_TYPE_LONG_DOUBLE && !CODEGEN_IS_X64(c) &&
            walk_type_size_t<Target>(c, t) == 16);
}

/* a float value's register (float/double: the CPU's float registers) */
template <class Target>
static bool walk_type_is_in_float_register_t(codegen_context *e,
                                             cc::ast_qualified_type t)
{
    return codegen_type_is_float(e->compile_context, t) &&
           !walk_type_is_in_memory_t<Target>(e, t);
}

/* a new temporary for a value of type t */
template <class Target>
static int walk_register_temporary_new_t(codegen_context *e,
                                         cc::ast_qualified_type t)
{
    if (walk_type_is_in_float_register_t<Target>(e, t)) {
        return Target::op_ftreg(e);
    } else {
        return Target::op_treg(e);
    }
}

template <class Target>
int walk_value_to_register_t(codegen_context *e, codegen_value *v)
{
    if (v->kind == CODEGEN_VALUE_REGISTER)
        return v->register_number;
    return Target::op_toreg(e, v);
}

template <class Target>
void walk_value_free_t(codegen_context *e, const codegen_value *v)
{
    if (v->kind == CODEGEN_VALUE_REGISTER)
        Target::op_tfree(e, v->register_number);
}

template <class Target> static codegen_value walk_value_from_register_t(int r)
{
    return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                       .register_number = (uint8_t)r);
}

/* an address that may be 0 at run time: an undefined weak symbol's */
template <class Target>
bool walk_symbol_address_may_be_zero_t(cc::Context *c, codegen_value v)
{
    const cc::sym *y;

    if (v.kind != CODEGEN_VALUE_ADDRESS ||
        CODEGEN_REFERENCE_KIND(v.reference) != CODEGEN_REFERENCE_SYMBOL)
        return false;
    y = &c->syms[CODEGEN_REFERENCE_INDEX(v.reference)];
    return (y->flags & cc::AST_SYMBOL_FLAG_WEAK) &&
           !(y->flags & cc::AST_SYMBOL_FLAG_DEFINED);
}

/* v as a value of type t (truncated as an integer of t) */
template <class Target>
static codegen_value walk_value_constant_t(cc::Context *c, i128 v,
                                           cc::ast_qualified_type t)
{
    return codegen_value_constant(codegen_integer_truncate(c, v, t));
}

/* ---------------- folding: both operands constant ---------------- */

template <class Target>
static bool walk_integer_fold_t(cc::Context *c, int op,
                                cc::ast_qualified_type t, i128 a, i128 b,
                                i128 *r)
{
    bool sg = walk_type_is_signed_t<Target>(c, t);
    int bits = walk_type_size_t<Target>(c, t) * 8;
    u128 ua = static_cast<u128>(codegen_integer_truncate(c, a, t)),
         ub = static_cast<u128>(codegen_integer_truncate(c, b, t));

    a = codegen_integer_truncate(c, a, t),
    b = codegen_integer_truncate(c, b, t);
    switch (op) {
    case lex::LEX_TOKEN_PLUS:
        *r = static_cast<i128>(ua + ub);
        break;
    case lex::LEX_TOKEN_MINUS:
        *r = static_cast<i128>(ua - ub);
        break;
    case lex::LEX_TOKEN_STAR:
        *r = static_cast<i128>(ua * ub);
        break;
    case lex::LEX_TOKEN_AMPERSAND:
        *r = a & b;
        break;
    case lex::LEX_TOKEN_PIPE:
        *r = a | b;
        break;
    case lex::LEX_TOKEN_CARET:
        *r = a ^ b;
        break;
    case lex::LEX_TOKEN_SLASH:
    case lex::LEX_TOKEN_PERCENT:
        if (!b || (sg && b == -1))
            return false; /* trap or overflow: at run time */
        if (sg) {
            if (op == lex::LEX_TOKEN_SLASH) {
                *r = a / b;
            } else {
                *r = a % b;
            }
        } else {
            *r = static_cast<i128>(op == lex::LEX_TOKEN_SLASH ? ua / ub
                                                              : ua % ub);
        }
        break;
    case lex::LEX_TOKEN_LESS_LESS:
        if (b < 0 || b >= bits)
            return false;
        *r = static_cast<i128>(ua << static_cast<int>(b));
        break;
    case lex::LEX_TOKEN_GREATER_GREATER:
        if (b < 0 || b >= bits)
            return false;
        if (sg) {
            *r = a >> static_cast<int>(b);
        } else {
            *r = static_cast<i128>(ua >> static_cast<int>(b));
        }
        break;
    default:
        return false;
    }
    *r = codegen_integer_truncate(c, *r, t);
    return true;
}

template <class Target> static bool walk_operator_is_comparison_t(int op)
{
    return op == lex::LEX_TOKEN_LESS || op == lex::LEX_TOKEN_LESS_EQUAL ||
           op == lex::LEX_TOKEN_GREATER || op == lex::LEX_TOKEN_GREATER_EQUAL ||
           op == lex::LEX_TOKEN_EQUAL_EQUAL ||
           op == lex::LEX_TOKEN_EXCLAMATION_EQUAL;
}

template <class Target>
static bool walk_comparison_fold_t(int op, bool sg, i128 a, i128 b)
{
    u128 ua = static_cast<u128>(a), ub = static_cast<u128>(b);

    switch (op) {
    case lex::LEX_TOKEN_LESS: {
        if (sg) {
            return a < b;
        } else {
            return ua < ub;
        }
    }
    case lex::LEX_TOKEN_LESS_EQUAL: {
        if (sg) {
            return a <= b;
        } else {
            return ua <= ub;
        }
    }
    case lex::LEX_TOKEN_GREATER: {
        if (sg) {
            return a > b;
        } else {
            return ua > ub;
        }
    }
    case lex::LEX_TOKEN_GREATER_EQUAL: {
        if (sg) {
            return a >= b;
        } else {
            return ua >= ub;
        }
    }
    case lex::LEX_TOKEN_EQUAL_EQUAL:
        return a == b;
    default:
        return a != b;
    }
}

/* ---------------- lvalues ---------------- */

template <class Target>
static codegen_lvalue walk_lvalue_from_value_t(codegen_context *e,
                                               codegen_value v,
                                               cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    codegen_lvalue l = {0};

    if (v.kind == CODEGEN_VALUE_ADDRESS) {
        l.kind = CODEGEN_LVALUE_SYMBOL;
        l.reference = v.reference;
        l.offset = static_cast<int64_t>(v.integer);
    } else {
        l.kind = CODEGEN_LVALUE_REGISTER;
        l.register_number =
            static_cast<uint8_t>(walk_value_to_register_t<Target>(e, &v));
    }
    l.align =
        KIND(c, t) == cc::AST_TYPE_VOID ? 1 : codegen_type_alignment(c, t);
    return l;
}

template <class Target>
static void walk_lvalue_free_t(codegen_context *e, const codegen_lvalue *l)
{
    if (l->kind == CODEGEN_LVALUE_REGISTER)
        Target::op_tfree(e, l->register_number);
}

/* a local's frame slot, made on first use */
namespace codegen
{
/* a local's storage: a free range it fits in, else new */
template <class Target>
static int64_t walk_local_storage_t(codegen_context *e, uint64_t size,
                                    uint32_t align)
{
    int64_t o;

    if (!codegen::walk_slot_free_take(e->walk_state, size, align, &o))
        return walk_slot_permanent_kind_t<Target>(e, size, align,
                                                  WALK_SLOT_LOCAL);
    Target::op_slot(e, o, size, align, WALK_SLOT_LOCAL);
    return o;
}
} // namespace codegen

template <class Target>
int64_t walk_local_slot_t(codegen_context *e, uint32_t s)
{
    walk_state *W = e->walk_state;
    cc::Context *c = e->compile_context;

    if (W->symbol_generations[s] != W->generation) {
        W->symbol_generations[s] = W->generation;
        if (W->canary && (codegen_type_is_array(c, c->syms[s].ty) ||
                          codegen_type_is_aggregate(c, c->syms[s].ty) ||
                          e->unit->local_needs_memory[s]))
            W->stack_pointer_needed =
                true; /* (clang's -fstack-protector-strong, a superset) */
        if (T(c, c->syms[s].ty)->flags & cc::AST_TYPE_FLAG_VLA)
            W->symbol_offsets[s] = walk_slot_permanent_kind_t<Target>(
                e, 24, 8,
                WALK_SLOT_LOCAL); /* { address, sp before it, bytes } */
        else {
            uint64_t size;
            if (codegen_type_size(c, c->syms[s].ty)) {
                size = codegen_type_size(c, c->syms[s].ty);
            } else {
                size = 1;
            }
            uint32_t align;
            if (codegen_symbol_alignment(c, s)) {
                align = codegen_symbol_alignment(c, s);
            } else {
                align = 1;
            }
            if (W->inline_local_depth &&
                W->local_slot_count < WALK_TEMPORARY_SLOT_MAX &&
                size <= UINT32_MAX) {
                /* a local of an inline copy: given back when the copy ends */
                W->symbol_offsets[s] =
                    codegen::walk_local_storage_t<Target>(e, size, align);
                W->local_slots[W->local_slot_count++] =
                    VCC_LITERAL(struct walk_local_slot_entry,
                                W->symbol_offsets[s], (uint32_t)size, align, s);
            } else if (W->statement_depth && size <= UINT32_MAX) {
                /* a block's local: given back at the block's end */
                W->symbol_offsets[s] =
                    codegen::walk_local_storage_t<Target>(e, size, align);
            } else {
                W->symbol_offsets[s] = walk_slot_permanent_kind_t<Target>(
                    e, size, align, WALK_SLOT_LOCAL);
            }
        }
        if (!W->inline_local_depth) {
            /* (-g: a VLA's slot starts with its address) */
            bool vla = T(c, c->syms[s].ty)->flags & cc::AST_TYPE_FLAG_VLA;
            codegen_debug_local_add(e, s, W->symbol_offsets[s], !Target::is_vir,
                                    vla);
            if constexpr (Target::is_vir) {
                if (e->debug_local_count &&
                    e->debug_locals[e->debug_local_count - 1].symbol == s)
                    e->debug_locals[e->debug_local_count - 1].slot_limit =
                        codegen::virbuild_slot_count(e);
            }
        }
    }
    return W->symbol_offsets[s];
}

/* n is a[K] of a local array that does not escape, an integer element: a and K */
template <class Target>
static bool walk_array_element_of_t(codegen_context *e, uint32_t n, uint32_t *s,
                                    int64_t *k)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    uint32_t a;
    const cc::ctype *at;

    if (!codegen_expression_is_constant_index(c, n) ||
        !codegen_type_is_integer(c, x->ty) ||
        walk_type_is_wide_t<Target>(c, x->ty) ||
        (AST_QUALIFIED_TYPE_QUALIFIERS(x->ty) & cc::AST_QUALIFIER_VOLATILE))
        return false;
    a = N(N(x->a)->a)->a, at = T(c, c->syms[a].ty);
    if (!codegen_symbol_is_local_variable(c, a) ||
        c->syms[a].sc == cc::AST_STORAGE_STATIC ||
        (e->unit->symbol_flags[a] & CODEGEN_SYMBOL_ARRAY_ESCAPES) ||
        (AST_QUALIFIED_TYPE_QUALIFIERS(c->syms[a].ty) &
         cc::AST_QUALIFIER_VOLATILE) ||
        codegen_symbol_attributes(c, a)->cleanup ||
        at->kind != cc::AST_TYPE_ARRAY ||
        (at->flags & (cc::AST_TYPE_FLAG_VLA | cc::AST_TYPE_FLAG_INCOMPLETE)) ||
        codegen_expression_constant_index(c, n) >= at->n)
        return false;
    *s = a, *k = codegen_expression_constant_index(c, n);
    return true;
}

template <class Target>
static int walk_array_element_find_t(codegen_context *e, uint32_t s, int64_t k)
{
    walk_state *W = e->walk_state;

    for (int i = 0; i < W->array_element_count; i++)
        if (W->array_elements[i].symbol == s &&
            W->array_elements[i].index == k &&
            W->array_elements[i].generation == W->generation &&
            W->array_elements[i].instance == W->instance)
            return i;
    return -1;
}

template <class Target>
static void walk_array_element_drop_t(codegen_context *e, uint32_t s, int64_t k,
                                      bool all)
{
    walk_state *W = e->walk_state;

    for (int i = 0; i < W->array_element_count; i++)
        if (W->array_elements[i].symbol == s &&
            (all || W->array_elements[i].index == k))
            W->array_elements[i] = W->array_elements[--W->array_element_count],
            i--;
}

/* a local array's element values are unknown again (a label, its declaration) */
template <class Target>
void walk_array_elements_clear_t(codegen_context *e, uint32_t s)
{
    if (s == UINT32_MAX)
        e->walk_state->array_element_count = 0,
        e->walk_state->parameter_constant_count = 0;
    else
        walk_array_element_drop_t<Target>(e, s, 0, true);
}

template <class Target>
static bool walk_parameter_constant_get_t(codegen_context *e, uint32_t s,
                                          codegen_value *v)
{
    walk_state *W = e->walk_state;

    for (const auto &parameter_constant :
         common::vspan(W->parameter_constants, W->parameter_constant_count))
        if (parameter_constant.symbol == s &&
            parameter_constant.generation ==
                W->generation) { /* (the parameters of one copy: its own syms) */
            *v = parameter_constant.value;
            return true;
        }
    return false;
}

template <class Target>
codegen_lvalue walk_lvalue_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    codegen_lvalue l = {0};
    {
        uint32_t as;
        int64_t ak;

        if (walk_array_element_of_t<Target>(e, n, &as, &ak))
            walk_array_element_drop_t<Target>(
                e, as, ak, false); /* (written, or its address used) */
        if (x->op == cc::AST_NODE_VARIABLE &&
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
    case cc::AST_NODE_VARIABLE: {
        uint32_t s = x->a, cs;

        if (codegen_symbol_is_local_variable(c, s) &&
            ((T(c, c->syms[s].ty)->flags & cc::AST_TYPE_FLAG_VLA) ||
             ((c->syms[s].flags & cc::AST_SYMBOL_FLAG_PARAMETER) &&
              Target::op_byref(e, s)))) {
            codegen_lvalue a = {.kind = CODEGEN_LVALUE_FRAME,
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
            l.kind = CODEGEN_LVALUE_FRAME;
            l.offset = walk_local_slot_t<Target>(e, s);
            l.align = codegen_symbol_alignment(c, s);
            return l;
        }
        cs = codegen_symbol_canonical(c, s);
        codegen_reference_note(
            e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, cs));
        if ((c->syms[cs].flags | c->syms[s].flags) &
            cc::AST_SYMBOL_FLAG_THREAD) {
            /* as clang: tls_model(), else -ftls-model=, if stronger than the default
			   (local-exec for a symbol defined here, else initial-exec) */
            const attrs *ta = codegen_symbol_attributes(c, cs);
            int want;
            if (ta && ta->tlsmodel) {
                want = static_cast<int>(ta->tlsmodel);
            } else {
                want = c->o->tlsmodel;
            }
            int def;
            if ((c->syms[cs].flags & (cc::AST_SYMBOL_FLAG_DEFINED |
                                      cc::AST_SYMBOL_FLAG_TENTATIVE))) {
                def = cc::CC_TLS_LOCAL_EXEC;
            } else {
                def = cc::CC_TLS_INITIAL_EXEC;
            }

            if (c->o->pic == 2)
                def = cc::CC_TLS_GLOBAL_DYNAMIC;
            if (want > def)
                def = want;
            if (def < cc::CC_TLS_INITIAL_EXEC)
                e->has_calls = true; /* (local-dynamic as general dynamic) */
            int selected;
            if (def == cc::CC_TLS_LOCAL_EXEC) {
                selected = 0;
            } else if (def == cc::CC_TLS_INITIAL_EXEC) {
                selected = 1;
            } else {
                selected = 2;
            }
            return walk_lvalue_from_value_t<Target>(
                e,
                walk_value_from_register_t<Target>(Target::op_tlsaddr(
                    e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, cs),
                    selected)),
                c->syms[s].ty);
        }
        l.kind = CODEGEN_LVALUE_SYMBOL;
        l.reference = CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, cs);
        l.align = codegen_symbol_alignment(c, cs);
        return l;
    }
    case cc::AST_NODE_STRING:
        codegen_reference_note(
            e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_STRING, x->a));
        l.kind = CODEGEN_LVALUE_SYMBOL;
        l.reference = CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_STRING, x->a);
        l.align = c->strs[x->a].esz;
        return l;
    case cc::AST_NODE_DEREFERENCE:
        return walk_lvalue_from_value_t<Target>(
            e, walk_value_emit_t<Target>(e, x->a), T(c, N(x->a)->ty)->base);
    case cc::AST_NODE_RESULT_OBJECT: {
        codegen_lvalue at = {.kind = CODEGEN_LVALUE_FRAME,
                             .align = 8,
                             .offset = e->walk_state->return_record.slot};
        int r = Target::op_treg(e);

        Target::op_load(e, r, &at, 8, false);
        return walk_lvalue_from_value_t<Target>(
            e, walk_value_from_register_t<Target>(r), x->ty);
    }
    case cc::AST_NODE_MEMBER: {
        const cc::field *f = &c->tags[x->b].f[x->c];
        const cc::node *b = N(x->a);

        if (b->flags & cc::AST_NODE_FLAG_LVALUE ||
            b->op == cc::AST_NODE_VARIABLE ||
            b->op == cc::AST_NODE_DEREFERENCE || b->op == cc::AST_NODE_MEMBER ||
            b->op == cc::AST_NODE_INDEX || b->op == cc::AST_NODE_STRING ||
            b->op == cc::AST_NODE_COMPOUND_LITERAL)
            l = walk_lvalue_emit_t<Target>(e, x->a);
        else
            l = walk_lvalue_from_value_t<Target>(
                e, walk_value_emit_t<Target>(e, x->a),
                b->ty); /* a record rvalue is its address */
        l.offset += static_cast<int64_t>(f->off / 8);
        if (f->bitfield) {
            l.is_bitfield = 1;
            l.bit_offset = static_cast<uint16_t>(f->off % 8);
            l.width = f->width;
            l.is_signed = codegen_type_is_signed(c, f->ty);
            l.record_offset = l.offset - static_cast<int64_t>(f->off / 8);
            l.record_size = c->tags[x->b].size;
        }
        return l;
    }
    case cc::AST_NODE_INDEX: {
        cc::ast_qualified_type pt = N(x->a)->ty, et = T(c, pt)->base;
        int64_t es = static_cast<int64_t>(codegen_type_size(c, et));
        codegen_value p = walk_value_emit_t<Target>(e, x->a),
                      i = walk_value_emit_t<Target>(e, x->b);

        if (x->aux == 1) {
            if (i.kind == CODEGEN_VALUE_CONSTANT) {
                l = walk_lvalue_from_value_t<Target>(e, p, et);
                l.offset += static_cast<int64_t>(i.integer / 8);
                l.is_bitfield = 1, l.width = 1,
                l.bit_offset = static_cast<uint16_t>(i.integer & 7);
                return l;
            }
            int ri = walk_value_to_register_t<Target>(e, &i),
                rb = Target::op_treg(e);
            Target::op_mov(e, rb, ri);
            codegen_value bit =
                Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false,
                               walk_value_from_register_t<Target>(rb),
                               codegen_value_constant(7));
            codegen_lvalue bs = {.kind = CODEGEN_LVALUE_FRAME,
                                 .align = 8,
                                 .offset =
                                     walk_slot_temporary_t<Target>(e, 8, 8)};
            Target::op_store(e, bit.register_number, &bs, 8);
            Target::op_tfree(e, bit.register_number);
            i = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false,
                               walk_value_from_register_t<Target>(ri),
                               codegen_value_constant(3));
            l = walk_lvalue_from_value_t<Target>(
                e, Target::op_bin(e, lex::LEX_TOKEN_PLUS, 8, false, p, i), et);
            l.is_bitfield = 1, l.width = 1, l.dynamic_bit_slot = bs.offset;
            return l;
        }

        if (codegen_type_is_pointer_to_vla(c, pt))
            return walk_lvalue_from_value_t<Target>(
                e,
                walk_pointer_add_vla_t<Target>(e, p, i, N(x->b)->ty, pt, false),
                et);
        if (i.kind == CODEGEN_VALUE_CONSTANT &&
            p.kind == CODEGEN_VALUE_ADDRESS) {
            l.kind = CODEGEN_LVALUE_SYMBOL;
            l.reference = p.reference;
            l.offset = static_cast<int64_t>(p.integer + i.integer * es);
            l.align = codegen_type_alignment(c, et);
            return l;
        }
        if (i.kind == CODEGEN_VALUE_CONSTANT && i.integer * es >= INT32_MIN &&
            i.integer * es <= INT32_MAX) {
            l = walk_lvalue_from_value_t<Target>(e, p, et);
            l.offset += static_cast<int64_t>(i.integer * es);
            return l;
        }
        /* p + i * es: i extended to 64 bits as its type, then scaled */
        {
            cc::ast_qualified_type it = N(x->b)->ty;
            int ri = walk_value_to_register_t<Target>(e, &i);

            if (walk_type_size_t<Target>(c, it) < 8)
                Target::op_ext(e, ri, walk_type_size_t<Target>(c, it),
                               walk_type_is_signed_t<Target>(c, it));
            p = Target::op_bin(
                e, lex::LEX_TOKEN_PLUS, 8, false, p,
                Target::op_bin(e, lex::LEX_TOKEN_STAR, 8, false,
                               walk_value_from_register_t<Target>(ri),
                               codegen_value_constant(es)));
            return walk_lvalue_from_value_t<Target>(e, p, et);
        }
    }
    case cc::AST_NODE_CAST:
        if (x->aux == cc::AST_CAST_NOP)
            return walk_lvalue_emit_t<Target>(e, x->a);
        if (x->aux == cc::AST_CAST_BIT_CAST &&
            walk_type_is_in_memory_t<Target>(e, x->ty))
            return walk_lvalue_from_value_t<Target>(
                e, walk_value_emit_t<Target>(e, n), x->ty);
        break;
    case cc::AST_NODE_COMMA: {
        codegen_value v = walk_value_emit_t<Target>(e, x->a);

        walk_value_free_t<Target>(e, &v);
        return walk_lvalue_emit_t<Target>(e, x->b);
    }
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
        /* ++x, --x as an lvalue (C++: f(--it) with a reference parameter): x, after the update */
        if (!walk_type_is_in_memory_t<Target>(e, N(x->a)->ty) &&
            !(T(c, N(x->a)->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC)) {
            codegen_lvalue kl;
            codegen_value v;

            memset(&kl, 0, sizeof kl);
            kl.offset = INT64_MIN; /* (not kept: left so) */
            v = walk_increment_emit_kept_t<Target>(e, n, &kl);
            if (kl.offset != INT64_MIN)
                return kl;
            walk_value_free_t<Target>(e, &v);
            walk_unsupported_fail(e, n, "this lvalue");
        }
        break;
    case cc::AST_NODE_COMPOUND_LITERAL: {
        /* (T){ ... }: an unnamed object (b), initialized where it is reached */
        uint32_t s = x->b;

        l.kind = CODEGEN_LVALUE_FRAME;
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
    } else {
        return -((-a + b - 1) / b);
    }
}

/* the unit a bit-field is accessed in: its type's size, aligned, or wider
   for one that crosses it (packed); its offset and the field's bit in it */
template <class Target>
static void walk_bitfield_unit_find_t(codegen_context *e,
                                      const codegen_lvalue *l,
                                      cc::ast_qualified_type t, int64_t *uoff,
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
    } else if (bytes >= 4) {
        return 4;
    } else if (bytes >= 2) {
        return 2;
    } else {
        return 1;
    }
}

template <class Target>
static codegen_value walk_bitfield_split_load_t(codegen_context *e,
                                                codegen_lvalue u, int pos,
                                                int width)
{
    codegen_value out = codegen_value_constant(0);
    int done = 0;

    while (width) {
        int size = walk_bitfield_piece_size_t<Target>(pos, width);
        int bits = size * 8 - pos;
        codegen_value v = {.kind = CODEGEN_VALUE_REGISTER,
                           .register_number =
                               static_cast<uint8_t>(Target::op_treg(e))};

        if (bits > width)
            bits = width;
        Target::op_load(e, v.register_number, &u, size, false);
        if (pos)
            v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, v,
                               codegen_value_constant(pos));
        if (bits < 64)
            v = Target::op_bin(
                e, lex::LEX_TOKEN_AMPERSAND, 8, false, v,
                codegen_value_constant((static_cast<uint64_t>(1) << bits) - 1));
        if (done)
            v = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, v,
                               codegen_value_constant(done));
        out =
            done ? Target::op_bin(e, lex::LEX_TOKEN_PIPE, 8, false, out, v) : v;
        done += bits, width -= bits, pos = 0, u.offset += size;
    }
    return out;
}

template <class Target>
static void walk_bitfield_split_store_t(codegen_context *e, codegen_lvalue u,
                                        int pos, int width, int rv)
{
    int done = 0;

    while (width) {
        int size = walk_bitfield_piece_size_t<Target>(pos, width);
        int bits = size * 8 - pos;
        codegen_value v = {.kind = CODEGEN_VALUE_REGISTER,
                           .register_number =
                               static_cast<uint8_t>(Target::op_treg(e))};

        if (bits > width)
            bits = width;
        uint64_t mask =
            (bits == 64 ? UINT64_MAX : (static_cast<uint64_t>(1) << bits) - 1)
            << pos;

        Target::op_mov(e, v.register_number, rv);
        if (done)
            v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, v,
                               codegen_value_constant(done));
        if (pos)
            v = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, v,
                               codegen_value_constant(pos));
        if (bits < size * 8) {
            codegen_value old = {.kind = CODEGEN_VALUE_REGISTER,
                                 .register_number =
                                     static_cast<uint8_t>(Target::op_treg(e))};

            Target::op_load(e, old.register_number, &u, size, false);
            old = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false, old,
                                 codegen_value_constant(static_cast<i128>(
                                     static_cast<int64_t>(~mask))));
            v = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false, v,
                               codegen_value_constant(static_cast<i128>(
                                   static_cast<int64_t>(mask))));
            v = Target::op_bin(e, lex::LEX_TOKEN_PIPE, 8, false, v, old);
        }
        Target::op_store(e, v.register_number, &u, size);
        Target::op_tfree(e, v.register_number);
        done += bits, width -= bits, pos = 0, u.offset += size;
    }
}

/* Wide integer values are held in 16-byte temporaries on x86. Extract
   each word independently so no host shift or machine shift reaches 64. */
template <class Target>
static codegen_value walk_bitfield_wide_load_t(codegen_context *e,
                                               const codegen_lvalue *l)
{
    codegen_lvalue src = *l;
    src.is_bitfield = 0; /* (the pieces are whole loads and stores) */
    codegen_lvalue dst = {.kind = CODEGEN_LVALUE_FRAME,
                          .align = 16,
                          .offset = walk_slot_temporary_t<Target>(e, 16, 16)};
    int low;
    if (l->width < 64) {
        low = static_cast<int>(l->width);
    } else {
        low = 64;
    }
    codegen_value lo = walk_bitfield_split_load_t<Target>(e, src, l->bit_offset,
                                                          low),
                  hi;
    if (l->is_signed && low < 64) {
        lo = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, lo,
                            codegen_value_constant(64 - low));
        lo = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, true, lo,
                            codegen_value_constant(64 - low));
    }
    Target::op_store(e, lo.register_number, &dst, 8);
    if (l->width > 64) {
        walk_value_free_t<Target>(e, &lo);
        src.offset += 8;
        hi = walk_bitfield_split_load_t<Target>(e, src, l->bit_offset,
                                                l->width - 64);
        if (l->is_signed && l->width < 128) {
            hi = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, hi,
                                codegen_value_constant(128 - l->width));
            hi = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, true, hi,
                                codegen_value_constant(128 - l->width));
        }
    } else if (l->is_signed) {
        hi = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, true, lo,
                            codegen_value_constant(63));
    } else {
        walk_value_free_t<Target>(e, &lo);
        hi = codegen_value_constant(0);
        Target::op_toreg(e, &hi);
    }
    dst.offset += 8;
    Target::op_store(e, hi.register_number, &dst, 8);
    walk_value_free_t<Target>(e, &hi);
    dst.offset -= 8;
    return walk_value_from_register_t<Target>(Target::op_laddr(e, &dst));
}

/* Extract only bytes belonging to the field, then extend its actual field
 * width to the declared BitInt storage. Packed neighbours remain untouched. */
template <class Target>
static codegen_value walk_bitfield_big_load_t(codegen_context *e,
                                              const codegen_lvalue *l,
                                              cc::ast_qualified_type t)
{
    codegen_lvalue src = *l;
    src.is_bitfield = 0; /* (the pieces are whole loads and stores) */
    codegen_lvalue dst = {.kind = CODEGEN_LVALUE_FRAME,
                          .align = 8,
                          .offset = walk_slot_temporary_t<Target>(
                              e, codegen_type_size(e->compile_context, t), 8)};
    codegen_lvalue out = dst;
    codegen_value v = codegen_value_constant(0);
    unsigned n =
        static_cast<unsigned>(codegen_type_size(e->compile_context, t)) / 8;
    for (unsigned i = 0; i < n; i++, out.offset += 8) {
        if (i * 64 < l->width) {
            unsigned bits = l->width - i * 64;
            if (bits > 64)
                bits = 64;
            walk_value_free_t<Target>(e, &v);
            v = walk_bitfield_split_load_t<Target>(e, src, l->bit_offset,
                                                   static_cast<int>(bits));
            if (l->is_signed && bits < 64) {
                v = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, v,
                                   codegen_value_constant(64 - bits));
                v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, true,
                                   v, codegen_value_constant(64 - bits));
            }
            src.offset += 8;
        } else if ((i - 1) * 64 < l->width) {
            if (l->is_signed)
                v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, true,
                                   v, codegen_value_constant(63));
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
static void walk_bitfield_wide_store_t(codegen_context *e,
                                       const codegen_lvalue *l, int address)
{
    codegen_lvalue src = {.kind = CODEGEN_LVALUE_REGISTER,
                          .register_number = static_cast<uint8_t>(address)},
                   dst = *l;
    dst.is_bitfield = 0; /* (the pieces are whole loads and stores) */
    int part = Target::op_treg(e);
    for (unsigned done = 0; done < l->width; done += 64) {
        unsigned bits = l->width - done;
        if (bits > 64)
            bits = 64;
        Target::op_load(e, part, &src, 8, false);
        walk_bitfield_split_store_t<Target>(e, dst, l->bit_offset,
                                            static_cast<int>(bits), part);
        src.offset += 8, dst.offset += 8;
    }
    Target::op_tfree(e, part);
}

/* a bit-field's value in a new register (l stays) */
template <class Target>
static codegen_value walk_bitfield_load_t(codegen_context *e,
                                          const codegen_lvalue *l,
                                          cc::ast_qualified_type t)
{
    if (codegen_type_is_bitint_big(e->compile_context, t))
        return walk_bitfield_big_load_t<Target>(e, l, t);
    if (walk_type_is_wide_t<Target>(e->compile_context, t))
        return walk_bitfield_wide_load_t<Target>(e, l);
    codegen_lvalue u = *l;
    int us, pos, w = l->width;
    int64_t uo;
    codegen_value v;

    if (l->dynamic_bit_slot) {
        codegen_lvalue bs = {.kind = CODEGEN_LVALUE_FRAME,
                             .align = 8,
                             .offset = l->dynamic_bit_slot};
        codegen_value bit =
            walk_value_from_register_t<Target>(Target::op_treg(e));
        codegen_lvalue byte = *l; /* (the byte holding the bit, whole) */
        byte.is_bitfield = 0;
        v = walk_value_from_register_t<Target>(Target::op_treg(e));
        Target::op_load(e, v.register_number, &byte, 1, false);
        Target::op_load(e, bit.register_number, &bs, 8, false);
        v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, v, bit);
        return Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false, v,
                              codegen_value_constant(1));
    }

    walk_bitfield_unit_find_t<Target>(e, l, t, &uo, &us, &pos);
    u.is_bitfield = 0, u.offset = uo;
    if (!us) {
        v = walk_bitfield_split_load_t<Target>(e, u, pos, w);
        pos = 0;
    } else {
        v = VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                        .register_number = (uint8_t)Target::op_treg(e));
        Target::op_load(e, v.register_number, &u, us, false);
    }
    if (l->is_signed) {
        if (64 - pos - w)
            v = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, v,
                               codegen_value_constant(64 - pos - w));
        if (64 - w)
            v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, true, v,
                               codegen_value_constant(64 - w));
        return v;
    }
    if (pos)
        v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, v,
                           codegen_value_constant(pos));
    if (w < 64)
        v = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false, v,
                           codegen_value_constant(static_cast<i128>(
                               (static_cast<uint64_t>(1) << w) - 1)));
    return v;
}

/* the low bits of rv into the bit-field (rv stays) */
template <class Target>
static void walk_bitfield_store_t(codegen_context *e, const codegen_lvalue *l,
                                  cc::ast_qualified_type t, int rv)
{
    if (walk_type_is_wide_t<Target>(e->compile_context, t) ||
        codegen_type_is_bitint_big(e->compile_context, t)) {
        walk_bitfield_wide_store_t<Target>(e, l, rv);
        return;
    }
    codegen_lvalue u = *l;
    int us, pos, w = l->width;
    int64_t uo;
    uint64_t m;
    codegen_value old, nv;

    if (l->dynamic_bit_slot) {
        codegen_lvalue bs = {.kind = CODEGEN_LVALUE_FRAME,
                             .align = 8,
                             .offset = l->dynamic_bit_slot};
        codegen_value bit =
            walk_value_from_register_t<Target>(Target::op_treg(e));
        Target::op_load(e, bit.register_number, &bs, 8, false);
        codegen_value mask =
            Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false,
                           codegen_value_constant(1), bit);
        int rm = Target::op_treg(e);
        Target::op_mov(e, rm, mask.register_number);
        codegen_lvalue byte = *l; /* (the byte holding the bit, whole) */
        byte.is_bitfield = 0;
        old = walk_value_from_register_t<Target>(Target::op_treg(e));
        Target::op_load(e, old.register_number, &byte, 1, false);
        old = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false, old,
                             Target::op_bin(e, lex::LEX_TOKEN_CARET, 8, false,
                                            mask, codegen_value_constant(-1)));
        nv = walk_value_from_register_t<Target>(Target::op_treg(e));
        Target::op_mov(e, nv.register_number, rv);
        nv = Target::op_bin(e, lex::LEX_TOKEN_MINUS, 8, false,
                            codegen_value_constant(0), nv);
        nv = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false, nv,
                            walk_value_from_register_t<Target>(rm));
        old = Target::op_bin(e, lex::LEX_TOKEN_PIPE, 8, false, old, nv);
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
    old = VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                      .register_number = (uint8_t)Target::op_treg(e));
    Target::op_load(e, old.register_number, &u, us, false);
    old = Target::op_bin(
        e, lex::LEX_TOKEN_AMPERSAND, 8, false, old,
        codegen_value_constant(static_cast<i128>(static_cast<int64_t>(~m))));
    nv = VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                     .register_number = (uint8_t)Target::op_treg(e));
    Target::op_mov(e, nv.register_number, rv);
    if (pos)
        nv = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, nv,
                            codegen_value_constant(pos));
    nv = Target::op_bin(
        e, lex::LEX_TOKEN_AMPERSAND, 8, false, nv,
        codegen_value_constant(static_cast<i128>(static_cast<int64_t>(m))));
    old = Target::op_bin(e, lex::LEX_TOKEN_PIPE, 8, false, old, nv);
    Target::op_store(e, old.register_number, &u, us);
    Target::op_tfree(e, old.register_number);
}

/* r stored to l as type t (a bit-field or not); r stays */
template <class Target>
static void walk_lvalue_store_register_t(codegen_context *e,
                                         const codegen_lvalue *l,
                                         cc::ast_qualified_type t, int r)
{
    int vol =
        (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE) != 0;

    e->volatile_untag_depth += vol;
    if (l->is_bitfield)
        walk_bitfield_store_t<Target>(e, l, t, r);
    else
        Target::op_store(e, r, l,
                         walk_type_size_t<Target>(e->compile_context, t));
    e->volatile_untag_depth -= vol;
}

template <class Target>
void walk_bitfield_initialize_t(codegen_context *e, const codegen_lvalue *l,
                                cc::ast_qualified_type t, uint32_t init)
{
    codegen_value v = walk_value_emit_t<Target>(e, init);
    int r = walk_value_to_register_t<Target>(e, &v);

    walk_bitfield_store_t<Target>(e, l, t, r);
    Target::op_tfree(e, r);
}

/* Atomic records travel as immutable snapshots, never as their shared address. */
template <class Target>
static int walk_atomic_record_size_t(codegen_context *e,
                                     cc::ast_qualified_type t)
{
    uint64_t size = codegen_type_size(e->compile_context, t);

    if (size != 1 && size != 2 && size != 4 && size != 8)
        codegen_fatal_report(
            e, e->current_location,
            "x86-64: atomic aggregate size %llu is not supported yet",
            static_cast<unsigned long long>(size));
    return static_cast<int>(size);
}

/* (a volatile access: e->novtag, so the lowering keeps it as it is) */
template <class Target>
static codegen_value walk_lvalue_load_t(codegen_context *e,
                                        const codegen_lvalue *l,
                                        cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    int r, vol = (AST_QUALIFIED_TYPE_QUALIFIERS(t) &
                  cc::AST_QUALIFIER_VOLATILE) != 0;

    /* GNU void lvalues evaluate their address, but have no value to load,
	   including when qualified volatile. */
    if (KIND(c, t) == cc::AST_TYPE_VOID) {
        walk_lvalue_free_t<Target>(e, l);
        return codegen_value_constant(0);
    }
    if (codegen_type_is_record(c, t) &&
        (T(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC)) {
        int size = walk_atomic_record_size_t<Target>(e, t);
        codegen_lvalue tmp = {
            .kind = CODEGEN_LVALUE_FRAME,
            .align = static_cast<uint32_t>(size),
            .offset = walk_slot_temporary_t<Target>(
                e, static_cast<uint64_t>(size), static_cast<uint32_t>(size))};
        int rp = Target::op_laddr(e, l);
        int value = Target::op_atomic(e, WALK_ATOMIC_LOAD, size, rp, -1, -1);

        Target::op_tfree(e, rp);
        Target::op_store(e, value, &tmp, size);
        Target::op_tfree(e, value);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &tmp));
    }
    if (l->is_bitfield) {
        e->volatile_untag_depth += vol;
        codegen_value v = walk_bitfield_load_t<Target>(e, l, t);

        e->volatile_untag_depth -= vol;
        walk_lvalue_free_t<Target>(e, l);
        return v;
    }
    if (codegen_type_is_function(c, t) ||
        walk_type_is_in_memory_t<Target>(e, t)) {
        /* the object itself: its address (arrays and functions decay; records, x87 long double) */
        if (l->kind == CODEGEN_LVALUE_SYMBOL)
            return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_ADDRESS,
                               .reference = l->reference, .integer = l->offset);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, l));
    }
    if (codegen_type_is_float(c, t)) {
        r = Target::op_ftreg(e);
        e->volatile_untag_depth += vol;
        Target::op_load(e, r, l, walk_type_size_t<Target>(c, t), false);
        e->volatile_untag_depth -= vol;
        walk_lvalue_free_t<Target>(e, l);
        return walk_value_from_register_t<Target>(r);
    }
    if (l->kind == CODEGEN_LVALUE_REGISTER) {
        r = static_cast<int>(l->register_number);
    } else {
        r = Target::op_treg(e);
    }
    e->volatile_untag_depth += vol;
    Target::op_load(e, r, l, walk_type_size_t<Target>(c, t),
                    walk_type_is_signed_t<Target>(c, t));
    e->volatile_untag_depth -= vol;
    return walk_value_from_register_t<Target>(r);
}

/* v stored to l as type t; v is consumed, l is not */
template <class Target>
void walk_lvalue_store_t(codegen_context *e, const codegen_lvalue *l,
                         cc::ast_qualified_type t, codegen_value *v)
{
    int r = walk_value_to_register_t<Target>(e, v),
        vol = (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE) !=
              0;

    e->volatile_untag_depth += vol;
    Target::op_store(e, r, l, walk_type_size_t<Target>(e->compile_context, t));
    e->volatile_untag_depth -= vol;
    Target::op_tfree(e, r);
}

/* ---------------- conversions ---------------- */

/* v (of type from) as type to */
template <class Target>
codegen_value walk_value_convert_t(codegen_context *e, codegen_value v,
                                   cc::ast_qualified_type from,
                                   cc::ast_qualified_type to)
{
    cc::Context *c = e->compile_context;
    int fs = walk_type_size_t<Target>(c, from),
        ts = walk_type_size_t<Target>(c, to);

    if (codegen_type_is_bitint_big(c, from) ||
        codegen_type_is_bitint_big(c, to))
        return Target::op_bigcvt(e, v, from, to);

    if (KIND(c, to) == cc::AST_TYPE_VOID) {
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
        if (KIND(c, from) == KIND(c, to))
            return v;
        return Target::op_cvt(e, v, from, to);
    }
    if (KIND(c, to) == cc::AST_TYPE_BOOL) {
        if (v.kind == CODEGEN_VALUE_CONSTANT)
            return codegen_value_constant(v.integer != 0);
        if (v.kind == CODEGEN_VALUE_ADDRESS &&
            !walk_symbol_address_may_be_zero_t<Target>(c, v))
            return codegen_value_constant(1);
        return Target::op_cmp(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL,
                              fs > 4 ? 8 : 4, false, v,
                              codegen_value_constant(0));
    }
    if (v.kind == CODEGEN_VALUE_CONSTANT)
        return walk_value_constant_t<Target>(c, v.integer, to);
    if (v.kind == CODEGEN_VALUE_ADDRESS)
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

template <class Target>
static codegen_value walk_cast_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    cc::ast_qualified_type from = N(x->a)->ty;

    switch (x->aux) {
    case cc::AST_CAST_ARRAY_DECAY: {
        codegen_lvalue l = walk_lvalue_emit_t<Target>(e, x->a);

        if (l.kind == CODEGEN_LVALUE_SYMBOL)
            return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_ADDRESS,
                               .reference = l.reference, .integer = l.offset);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &l));
    }
    case cc::AST_CAST_FUNCTION_DECAY:
        if (N(x->a)->op == cc::AST_NODE_VARIABLE) {
            uint32_t s = codegen_symbol_canonical(c, N(x->a)->a);

            codegen_reference_note(
                e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, s));
            return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_ADDRESS,
                               .reference = CODEGEN_REFERENCE_MAKE(
                                   CODEGEN_REFERENCE_SYMBOL, s));
        }
        return walk_value_emit_t<Target>(e, x->a);
    case cc::AST_CAST_VOID: {
        codegen_value v = walk_value_emit_t<Target>(e, x->a);

        walk_value_free_t<Target>(e, &v);
        return codegen_value_constant(0);
    }
    case cc::AST_CAST_NULL_POINTER:
        return codegen_value_constant(0);
    case cc::AST_CAST_VECTOR_ADDRESS:
        return walk_value_emit_t<Target>(
            e, x->a); /* a vector value is its address */
    case cc::AST_CAST_BIT_CAST: {
        codegen_lvalue d = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = codegen_type_alignment(c, x->ty),
                            .offset = walk_slot_temporary_t<Target>(
                                e, codegen_type_size(c, x->ty),
                                codegen_type_alignment(c, x->ty))};
        if (N(x->a)->flags & cc::AST_NODE_FLAG_LVALUE) {
            codegen_lvalue src = walk_lvalue_emit_t<Target>(e, x->a);
            if (src.dynamic_bit_slot) {
                codegen_value v = walk_lvalue_reload_t<Target>(e, &src, from);
                int r = walk_value_to_register_t<Target>(e, &v);
                Target::op_store(e, r, &d, walk_type_size_t<Target>(c, from));
                Target::op_tfree(e, r);
                walk_lvalue_free_t<Target>(e, &src);
            } else if (src.is_bitfield) {
                /* Extract only field bytes, including packed and wide fields.
				 * An ordinary aligned container load may exceed the object. */
                for (unsigned i = 0; i < codegen_type_size(c, from); i++) {
                    unsigned bit = i * 8;
                    codegen_value v = codegen_value_constant(0);
                    codegen_lvalue byte = d;
                    byte.offset += i;
                    if (bit < src.width || src.is_signed) {
                        codegen_lvalue part = src;
                        unsigned start;
                        if (bit < src.width) {
                            start = bit;
                        } else {
                            start = static_cast<unsigned int>(src.width - 1);
                        }
                        part.offset += (src.bit_offset + start) / 8;
                        part.bit_offset = (src.bit_offset + start) % 8;
                        uint16_t selected;
                        if (bit >= src.width) {
                            selected = 1;
                        } else if (src.width - bit < 8) {
                            selected = static_cast<uint16_t>(src.width - bit);
                        } else {
                            selected = 8;
                        }
                        part.width = static_cast<uint16_t>(selected);
                        part.is_signed = src.is_signed && bit + 8 >= src.width;
                        part.is_bitfield = 0;
                        v = walk_bitfield_split_load_t<Target>(
                            e, part, part.bit_offset, part.width);
                        if (part.is_signed) {
                            v = Target::op_bin(
                                e, lex::LEX_TOKEN_LESS_LESS, 8, false, v,
                                codegen_value_constant(64 - part.width));
                            v = Target::op_bin(
                                e, lex::LEX_TOKEN_GREATER_GREATER, 8, true, v,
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
                Target::op_copy(e, rd, rs, codegen_type_size(c, from));
                Target::op_tfree(e, rs);
                Target::op_tfree(e, rd);
            }
        } else {
            codegen_value v = walk_value_emit_t<Target>(e, x->a);
            if (walk_type_is_in_memory_t<Target>(e, from)) {
                codegen_value p =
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
    case cc::AST_CAST_VECTOR_BITS: {
        /* a vector's bits as a scalar of its size */
        codegen_value v = walk_value_emit_t<Target>(e, x->a);

        codegen_lvalue l = walk_lvalue_from_value_t<Target>(e, v, x->ty);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AST_CAST_SPLAT: {
        /* the scalar into every lane of a new vector */
        cc::ast_qualified_type et = T(c, x->ty)->base;
        uint64_t es = codegen_type_size(c, et), nl = T(c, x->ty)->n;
        codegen_lvalue d = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = codegen_type_alignment(c, et),
                            .offset = walk_slot_temporary_t<Target>(
                                e, codegen_type_size(c, x->ty), 16)};
        codegen_value v = walk_value_emit_t<Target>(e, x->a);
        int r = walk_value_to_register_t<Target>(e, &v);

        for (uint64_t i = 0; i < nl; i++) {
            codegen_lvalue dl = d;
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
    case cc::AST_CAST_UNION: {
        /* the operand's bytes at the start of a new object (zeroed when larger) */
        codegen_lvalue d = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = 8,
                            .offset = walk_slot_temporary_t<Target>(
                                e, codegen_type_size(c, x->ty),
                                codegen_type_alignment(c, x->ty) > 16
                                    ? 16
                                    : codegen_type_alignment(c, x->ty))};
        codegen_value v;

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
    case cc::AST_CAST_NOP:
    case cc::AST_CAST_INTEGER:
    case cc::AST_CAST_BOOL:
    case cc::AST_CAST_POINTER_TO_INTEGER:
    case cc::AST_CAST_INTEGER_TO_POINTER:
    case cc::AST_CAST_POINTER_TO_POINTER:
    case cc::AST_CAST_INTEGER_TO_FLOAT:
    case cc::AST_CAST_FLOAT_TO_INTEGER:
    case cc::AST_CAST_FLOAT_TO_FLOAT:
        if (x->aux == cc::AST_CAST_NOP &&
            walk_type_is_in_memory_t<Target>(e, x->ty) &&
            walk_type_is_in_memory_t<Target>(e, from))
            return walk_value_emit_t<Target>(
                e,
                x->a); /* one representation (vectors of one size, records) */
        walk_scalar_check_t<Target>(e, n, x->ty);
        walk_scalar_check_t<Target>(e, x->a, from);
        return walk_value_convert_t<Target>(
            e, walk_value_emit_t<Target>(e, x->a),
            codegen_type_is_pointer(c, from) ? e->compile_context->t_size
                                             : from,
            codegen_type_is_pointer(c, x->ty) ? e->compile_context->t_size
                                              : x->ty);
    default:
        walk_unsupported_fail(e, n, "this conversion");
    }
}

/* ---------------- operators ---------------- */

/* a op b for integers of type t (the usual conversions are already in the tree) */
template <class Target>
static codegen_value walk_arithmetic_emit_t(codegen_context *e, int op,
                                            cc::ast_qualified_type t,
                                            codegen_value a, codegen_value b)
{
    cc::Context *c = e->compile_context;
    i128 r;

    if (codegen_type_is_bitint_big(c, t))
        return Target::op_bigbin(e, op, t, a, b);
    if (codegen_type_is_float(c, t))
        return Target::op_fbin(e, op, t, a, b);
    if (walk_type_is_wide_t<Target>(c, t))
        return Target::op_wbin(e, op, walk_type_is_signed_t<Target>(c, t), a,
                               b);
    if (a.kind == CODEGEN_VALUE_CONSTANT && b.kind == CODEGEN_VALUE_CONSTANT &&
        walk_integer_fold_t<Target>(c, op, t, a.integer, b.integer, &r))
        return codegen_value_constant(r);
    if (e->unit->options->opt && !e->unit->cleanups_disabled &&
        (op == lex::LEX_TOKEN_STAR || op == lex::LEX_TOKEN_CARET)) {
        /* Constants commute here; both operands have already been evaluated. */
        if (a.kind == CODEGEN_VALUE_CONSTANT &&
            b.kind != CODEGEN_VALUE_CONSTANT) {
            codegen_value tmp = a;
            a = b, b = tmp;
        }
        if (b.kind == CODEGEN_VALUE_CONSTANT) {
            if (em_xor_not(c, t, op, b.integer))
                return Target::op_un(e, lex::LEX_TOKEN_TILDE,
                                     walk_operation_width_t<Target>(c, t), a);
            /* VIR retains signed multiplication's no-overflow fact when it
			 * selects the shift. The direct targets select it here. */
            if (!(e->vir_try && walk_type_is_signed_t<Target>(c, t) &&
                  !e->unit->options->wrapv))
                em_mulshift(c, t, &op, &b.integer);
        }
    }

    /* x & 0, x * 0, 0 & x, 0 * x: 0 (x evaluated already, its effects done: IS_DAX(i) = i->i_flags & 0) */
    if ((op == lex::LEX_TOKEN_AMPERSAND || op == lex::LEX_TOKEN_STAR) &&
        ((b.kind == CODEGEN_VALUE_CONSTANT && b.integer == 0) ||
         (a.kind == CODEGEN_VALUE_CONSTANT && a.integer == 0))) {
        e->discarded_scalar |= a.kind == CODEGEN_VALUE_REGISTER ||
                               b.kind == CODEGEN_VALUE_REGISTER;
        walk_value_free_t<Target>(e, &a);
        walk_value_free_t<Target>(e, &b);
        return codegen_value_constant(0);
    }
    /* 0 << x, 0 >> x, -1 >> x (signed): the constant, whatever x is (as arm64) */
    if ((op == lex::LEX_TOKEN_LESS_LESS ||
         op == lex::LEX_TOKEN_GREATER_GREATER) &&
        a.kind == CODEGEN_VALUE_CONSTANT && b.kind != CODEGEN_VALUE_CONSTANT &&
        (codegen_integer_truncate(c, a.integer, t) == 0 ||
         (op == lex::LEX_TOKEN_GREATER_GREATER &&
          walk_type_is_signed_t<Target>(c, t) &&
          codegen_integer_truncate(c, a.integer, t) == -1))) {
        e->discarded_scalar |= b.kind == CODEGEN_VALUE_REGISTER;
        walk_value_free_t<Target>(e, &b);
        return codegen_value_constant(
            codegen_integer_truncate(c, a.integer, t));
    }
    if (b.kind == CODEGEN_VALUE_CONSTANT) {
        int id = em_bin_identity(c, t, op, b.integer);

        if (id == EM_ID_LEFT) {
            int size = walk_type_size_t<Target>(c, t);

            if (a.kind == CODEGEN_VALUE_CONSTANT)
                return walk_value_constant_t<Target>(c, a.integer, t);
            if (size <= 4) {
                int ra = walk_value_to_register_t<Target>(e, &a);

                /* Keep narrow results extended; a 32-bit operation clears high bits. */
                Target::op_ext(e, ra, size,
                               size < 4 && walk_type_is_signed_t<Target>(c, t));
            }
            return a;
        }
        if (id == EM_ID_ZERO || id == EM_ID_ONES) {
            e->discarded_scalar |= a.kind == CODEGEN_VALUE_REGISTER;
            walk_value_free_t<Target>(e, &a);
            i128 selected;
            if (id == EM_ID_ZERO) {
                selected = 0;
            } else {
                selected = -1;
            }
            return walk_value_constant_t<Target>(c, selected, t);
        }
        {
            em_sdivpow2_recipe recipe;

            if (em_sdivpow2(c, t, op, b.integer, &recipe))
                return walker_divide_signed_power_of_two<Target>(e, t, a,
                                                                 &recipe);
        }
        if ((op == lex::LEX_TOKEN_SLASH || op == lex::LEX_TOKEN_PERCENT) &&
            e->unit->options->opt && !e->unit->cleanups_disabled) {
            em_udivconst_recipe recipe;
            em_sdivconst_recipe signed_recipe;
            /* Bound the extra live temporaries; pressure retains native divide. */
            if (em_udivconst(c, t, op, b.integer, &recipe) &&
                walker_divide_unsigned_constant_check<Target>(e, a, &recipe))
                return walker_divide_unsigned_constant<Target>(e, t, a,
                                                               &recipe);
            if (em_sdivconst(c, t, op, b.integer, &signed_recipe) &&
                walker_divide_signed_constant_check<Target>(e, a,
                                                            &signed_recipe))
                return walker_divide_signed_constant<Target>(e, t, a,
                                                             &signed_recipe);
        }
        em_divpow2(c, t, &op, &b.integer);
    }
    if (a.kind == CODEGEN_VALUE_ADDRESS && b.kind == CODEGEN_VALUE_CONSTANT &&
        (op == lex::LEX_TOKEN_PLUS || op == lex::LEX_TOKEN_MINUS))
        return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_ADDRESS,
                           .reference = a.reference,
                           .integer = op == lex::LEX_TOKEN_PLUS
                                          ? a.integer + b.integer
                                          : a.integer - b.integer);
    {
        codegen_value v =
            Target::op_bin(e, op, walk_operation_width_t<Target>(c, t),
                           walk_type_is_signed_t<Target>(c, t), a, b);

        if (walk_type_size_t<Target>(c, t) < 4)
            Target::op_ext(e, v.register_number, walk_type_size_t<Target>(c, t),
                           walk_type_is_signed_t<Target>(c, t));
        return v;
    }
}

/* p +- i for p a pointer to elements of es bytes, i of type it */
template <class Target>
static codegen_value
walk_pointer_add_t(codegen_context *e, codegen_value p, codegen_value i,
                   cc::ast_qualified_type it, int64_t es, bool sub)
{
    cc::Context *c = e->compile_context;

    if (codegen_type_is_bitint_big(c, it) ||
        walk_type_is_wide_t<Target>(c, it)) {
        i = walk_value_convert_t<Target>(e, i, it,
                                         e->compile_context->t_ptrdiff);
        it = e->compile_context->t_ptrdiff;
    }

    if (i.kind == CODEGEN_VALUE_CONSTANT)
        return walk_arithmetic_emit_t<Target>(
            e, sub ? lex::LEX_TOKEN_MINUS : lex::LEX_TOKEN_PLUS,
            e->compile_context->t_size, p,
            codegen_value_constant(i.integer * es));
    {
        int ri = walk_value_to_register_t<Target>(e, &i);

        if (walk_type_size_t<Target>(c, it) < 8)
            Target::op_ext(e, ri, walk_type_size_t<Target>(c, it),
                           walk_type_is_signed_t<Target>(c, it));
        i = walk_value_from_register_t<Target>(ri);
        if (es != 1)
            i = Target::op_bin(e, lex::LEX_TOKEN_STAR, 8, false, i,
                               codegen_value_constant(es));
        int selected;
        if (sub) {
            selected = lex::LEX_TOKEN_MINUS;
        } else {
            selected = lex::LEX_TOKEN_PLUS;
        }
        return Target::op_bin(e, selected, 8, false, p, i);
    }
}

/* ---------------- variable length arrays ----------------
 * A VLA's slot holds { address, sp before the allocation, bytes }; the
 * array is below sp as alloca's memory, and its block's end restores sp.
 * Each size expression is evaluated once, at its declaration, into a slot
 * (C11 6.7.6.2p5).
 */
template <class Target>
static codegen_value walk_vla_length_t(codegen_context *e, uint32_t sn)
{
    walk_state *W = e->walk_state;
    cc::Context *c = e->compile_context;

    if (W->vla_generations[sn] == W->generation &&
        W->vla_instances[sn] == W->instance) {
        codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = 8,
                            .offset = W->vla_offsets[sn]};
        int r = Target::op_treg(e);

        Target::op_load(e, r, &l, 8, false);
        return walk_value_from_register_t<Target>(r);
    }
    return walk_value_convert_t<Target>(e, walk_value_emit_t<Target>(e, sn),
                                        N(sn)->ty, c->t_size);
}

template <class Target>
void walk_vla_sizes_evaluate_t(codegen_context *e, cc::ast_qualified_type t,
                               bool pure)
{
    walk_state *W = e->walk_state;
    cc::Context *c = e->compile_context;

    for (;;) {
        const cc::ctype *a = T(c, t);

        if (a->kind == cc::AST_TYPE_POINTER) {
            t = a->base;
            continue;
        }
        if (a->kind != cc::AST_TYPE_ARRAY)
            return;
        if ((a->flags & cc::AST_TYPE_FLAG_VLA) && a->n &&
            N(a->n)->op != cc::AST_NODE_NUMBER &&
            !(pure && codegen_expression_has_side_effects(c, a->n))) {
            /* Already captured by this declaration/typedef in this instance.
			   The original store still executes on every loop iteration. */
            if (W->vla_generations[a->n] == W->generation &&
                W->vla_instances[a->n] == W->instance) {
                t = a->base;
                continue;
            }
            codegen_value v = walk_value_convert_t<Target>(
                e, walk_value_emit_t<Target>(e, a->n), N(a->n)->ty, c->t_size);
            int r = walk_value_to_register_t<Target>(e, &v);
            codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                                .align = 8,
                                .offset = walk_slot_permanent_t<Target>(
                                    e, 8, 8)}; /* (sizeof reads it later) */

            Target::op_store(e, r, &l, 8);
            Target::op_tfree(e, r);
            W->vla_generations[a->n] = W->generation;
            W->vla_instances[a->n] = W->instance;
            W->vla_offsets[a->n] = static_cast<int64_t>(l.offset);
        }
        t = a->base;
    }
}

template <class Target>
static codegen_value walk_vla_bytes_t(codegen_context *e,
                                      cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    const cc::ctype *a = T(c, t);
    codegen_value n, b;

    if (a->kind != cc::AST_TYPE_ARRAY || !(a->flags & cc::AST_TYPE_FLAG_VLA))
        return codegen_value_constant(codegen_type_size(c, t));
    n = walk_vla_length_t<Target>(e, a->n);
    b = walk_vla_bytes_t<Target>(e, a->base);
    return walk_arithmetic_emit_t<Target>(e, lex::LEX_TOKEN_STAR,
                                          e->compile_context->t_size, n, b);
}

/* p +- i elements of a pointer to a VLA */
template <class Target>
static codegen_value walk_pointer_add_vla_t(codegen_context *e, codegen_value p,
                                            codegen_value i,
                                            cc::ast_qualified_type it,
                                            cc::ast_qualified_type pt, bool sub)
{
    cc::Context *c = e->compile_context;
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
        e, lex::LEX_TOKEN_STAR, e->compile_context->t_size,
        walk_value_from_register_t<Target>(ri),
        walk_vla_bytes_t<Target>(e, T(c, pt)->base));
    int selected;
    if (sub) {
        selected = lex::LEX_TOKEN_MINUS;
    } else {
        selected = lex::LEX_TOKEN_PLUS;
    }
    return walk_arithmetic_emit_t<Target>(e, selected,
                                          e->compile_context->t_size, p, i);
}

template <class Target>
void walk_vla_declare_t(codegen_context *e, uint32_t s, bool zero)
{
    cc::Context *c = e->compile_context;
    int64_t off = walk_local_slot_t<Target>(e, s);
    codegen_lvalue la = {.kind = CODEGEN_LVALUE_FRAME,
                         .align = 8,
                         .offset = off},
                   lsp = la, ln = la;
    codegen_value n = walk_vla_bytes_t<Target>(e, c->syms[s].ty), p;
    int r;

    uint32_t align = codegen_symbol_alignment(c, s);
    lsp.offset += 8, ln.offset += 16;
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
            e, lex::LEX_TOKEN_PLUS, e->compile_context->t_size,
            walk_value_from_register_t<Target>(r),
            codegen_value_constant(align - 16));
        r = walk_value_to_register_t<Target>(e, &n);
    }
    e->walk_state->stack_pointer_needed |=
        e->walk_state->canary != 0; /* (alloca'd memory below the frame) */
    p = Target::op_alloca(e, walk_value_from_register_t<Target>(r));
    if (align > 16) {
        p = walk_arithmetic_emit_t<Target>(e, lex::LEX_TOKEN_PLUS,
                                           e->compile_context->t_size, p,
                                           codegen_value_constant(align - 1));
        p = walk_arithmetic_emit_t<Target>(
            e, lex::LEX_TOKEN_AMPERSAND, e->compile_context->t_size, p,
            codegen_value_constant(-static_cast<int64_t>(align)));
        walk_value_to_register_t<Target>(e, &p);
    }
    Target::op_store(e, p.register_number, &la, 8);
    if (zero) {
        /* = {}: the bytes rounded up to 8 (still inside the 16-aligned allocation) */
        uint32_t top = walk_label_new_t<Target>(e),
                 done = walk_label_new_t<Target>(e);
        int k = Target::op_treg(e), z;
        codegen_value zv = codegen_value_constant(0);

        Target::op_load(e, k, &ln, 8, false);
        k = Target::op_bin(e, lex::LEX_TOKEN_PLUS, 8, false,
                           walk_value_from_register_t<Target>(k),
                           codegen_value_constant(7))
                .register_number;
        k = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false,
                           walk_value_from_register_t<Target>(k),
                           codegen_value_constant(-8))
                .register_number;
        walk_label_place_t<Target>(e, top);
        Target::op_brz(e, walk_value_from_register_t<Target>(k), 8, false,
                       done);
        Target::op_tkeep(e, k);
        z = Target::op_toreg(e, &zv);
        {
            codegen_lvalue d = {.kind = CODEGEN_LVALUE_REGISTER,
                                .register_number =
                                    static_cast<uint8_t>(p.register_number),
                                .align = 8};

            Target::op_store(e, z, &d, 8);
        }
        Target::op_tfree(e, z);
        p = Target::op_bin(e, lex::LEX_TOKEN_PLUS, 8, false, p,
                           codegen_value_constant(8));
        k = Target::op_bin(e, lex::LEX_TOKEN_MINUS, 8, false,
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
static bool walk_temporaries_are_short_t(codegen_context *e,
                                         cc::ast_qualified_type t)
{
    if (walk_type_is_in_float_register_t<Target>(e, t)) {
        return Target::op_nffree(e) < 3;
    } else {
        return Target::op_nfree(e) < 3;
    }
}

/* the right operand next: if temporaries are short, the left waits in a slot */
template <class Target>
static codegen_value walk_right_operand_emit_t(codegen_context *e,
                                               codegen_value *a, uint32_t rn,
                                               cc::ast_qualified_type at)
{
    if (a->kind == CODEGEN_VALUE_REGISTER &&
        walk_temporaries_are_short_t<Target>(e, at)) {
        int64_t sl = walk_slot_temporary_t<Target>(e, 8, 8);
        codegen_lvalue l = {
            .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = sl};
        codegen_value b;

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
static codegen_value walk_comparison_value_t(codegen_context *e, int op,
                                             cc::ast_qualified_type t,
                                             codegen_value a, codegen_value b)
{
    cc::Context *c = e->compile_context;

    if (codegen_type_is_float(c, t))
        return Target::op_fcmp(e, op, t, a, b);
    if (walk_type_is_wide_t<Target>(c, t))
        return Target::op_wcmp(e, op, walk_type_is_signed_t<Target>(c, t), a,
                               b);
    if (a.kind == CODEGEN_VALUE_CONSTANT && b.kind == CODEGEN_VALUE_CONSTANT)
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
static codegen_value walk_vector_lane_t(codegen_context *e,
                                        cc::ast_qualified_type t, int r,
                                        unsigned i)
{
    cc::Context *c = e->compile_context;

    if (codegen_type_is_vector(c, t)) {
        cc::ast_qualified_type et = T(c, t)->base;
        codegen_lvalue l = {.kind = CODEGEN_LVALUE_REGISTER,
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

/*
 * A GNU vector operation, lane by lane through memory (vectors are values by
 * address): a op b, one side may be a scalar; unary (b unused) - ~ !;
 * comparisons give -1 / 0 lanes of rt's element type.  The result is a new
 * frame object of type rt.
 */
template <class Target>
static codegen_value
walk_vector_lanes_emit_t(codegen_context *e, int op, cc::ast_qualified_type at,
                         codegen_value a, cc::ast_qualified_type bt,
                         codegen_value b, cc::ast_qualified_type rt, bool unary)
{
    cc::Context *c = e->compile_context;
    cc::ast_qualified_type vt = codegen_type_is_vector(c, at) ? at : bt,
                           et = T(c, vt)->base, re = T(c, rt)->base;
    uint64_t es = codegen_type_size(c, re);
    unsigned nl = T(c, vt)->n;
    int ra, rb = -1;
    codegen_lvalue d = {.kind = CODEGEN_LVALUE_FRAME,
                        .align = codegen_type_alignment(c, re),
                        .offset = walk_slot_temporary_t<Target>(
                            e, codegen_type_size(c, rt), 16)};
    /* a constant of a lane type (__int128 and long double lanes are objects, by address) */
#define WALK_LOWER_KIND(t, k)                                                  \
    (walk_type_is_wide_t<Target>(c, t) ? Target::op_wconst(e, (k))             \
     : codegen_type_is_float(c, t)                                             \
         ? walk_value_convert_t<Target>(                                       \
               e, codegen_value_constant(k),                                   \
               codegen_type_primitive(cc::AST_TYPE_INT), t)                    \
         : codegen_value_constant(k))

    ra = walk_value_to_register_t<Target>(e, &a);
    if (!unary)
        rb = walk_value_to_register_t<Target>(e, &b);
    if (Target::op_vector_operation(e, op, vt, codegen_type_is_vector(c, at),
                                    codegen_type_is_vector(c, bt), ra, rb, &d,
                                    unary))
        nl = 0;
    for (unsigned i = 0; i < nl; i++) {
        codegen_value x = walk_vector_lane_t<Target>(e, at, ra, i), r;

        if (unary) {
            if (op == lex::LEX_TOKEN_EXCLAMATION)
                r = walk_arithmetic_emit_t<Target>(
                    e, lex::LEX_TOKEN_MINUS, re, WALK_LOWER_KIND(re, 0),
                    walk_value_convert_t<Target>(
                        e,
                        walk_comparison_value_t<Target>(
                            e, lex::LEX_TOKEN_EQUAL_EQUAL, et, x,
                            WALK_LOWER_KIND(et, 0)),
                        codegen_type_primitive(cc::AST_TYPE_INT), re));
            else if (op == lex::LEX_TOKEN_MINUS)
                r = codegen_type_is_float(c, et)
                        ? Target::op_fneg(e, et, x)
                        : walk_arithmetic_emit_t<Target>(
                              e, lex::LEX_TOKEN_MINUS, et,
                              WALK_LOWER_KIND(et, 0), x);
            else
                r = walk_arithmetic_emit_t<Target>(e, lex::LEX_TOKEN_CARET, et,
                                                   x, WALK_LOWER_KIND(et, -1));
        } else {
            codegen_value y = walk_vector_lane_t<Target>(e, bt, rb, i);

            if (walk_operator_is_comparison_t<Target>(op))
                r = walk_arithmetic_emit_t<Target>(
                    e, lex::LEX_TOKEN_MINUS, re, WALK_LOWER_KIND(re, 0),
                    walk_value_convert_t<Target>(
                        e, walk_comparison_value_t<Target>(e, op, et, x, y),
                        codegen_type_primitive(cc::AST_TYPE_INT), re));
            else if ((op == lex::LEX_TOKEN_LESS_LESS ||
                      op == lex::LEX_TOKEN_GREATER_GREATER) &&
                     walk_type_is_wide_t<Target>(
                         c, et)) /* (a 128-bit shift counts in an int) */
                r = walk_arithmetic_emit_t<Target>(
                    e, op, et, x,
                    walk_value_convert_t<Target>(
                        e, y,
                        codegen_type_is_vector(c, bt) ? T(c, bt)->base : bt,
                        codegen_type_primitive(cc::AST_TYPE_INT)));
            else
                r = walk_arithmetic_emit_t<Target>(e, op, et, x, y);
        }
        {
            codegen_lvalue l = d;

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
#undef WALK_LOWER_KIND
    Target::op_tfree(e, ra);
    if (rb >= 0)
        Target::op_tfree(e, rb);
    return walk_value_from_register_t<Target>(Target::op_laddr(e, &d));
}

template <class Target>
static codegen_value walk_binary_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    int op = x->aux;
    cc::ast_qualified_type lt = N(x->a)->ty, rt = N(x->b)->ty;
    codegen_value a, b;
    uint32_t operand;
    int bound = em_cmpbounds(e, n, &operand);
    int repeated = em_repeated_integer(e, n);

    if (repeated == EM_ID_ZERO)
        return codegen_value_constant(0);
    if (repeated == EM_ID_TRUE)
        return codegen_value_constant(1);
    if (repeated == EM_ID_LEFT)
        return walk_value_emit_t<Target>(e, x->a);

    if (bound >= 0) {
        codegen_value v = walk_value_emit_t<Target>(e, operand);
        walk_value_free_t<Target>(e, &v);
        return codegen_value_constant(bound);
    }
    if (em_sibling_values(e, n)) {
        int ra, rb;
        a = walk_value_emit_t<Target>(e, x->a);
        if (a.kind == CODEGEN_VALUE_CONSTANT)
            return walk_arithmetic_emit_t<Target>(e, op, x->ty, a, a);
        ra = walk_value_to_register_t<Target>(e, &a);
        rb = Target::op_treg(e);
        Target::op_mov(e, rb, ra);
        return walk_arithmetic_emit_t<Target>(
            e, op, x->ty, a, walk_value_from_register_t<Target>(rb));
    }
    if (unlikely(codegen_type_is_vector(c, x->ty) ||
                 codegen_type_is_vector(c, lt) ||
                 codegen_type_is_vector(c, rt))) {
        a = walk_value_emit_t<Target>(e, x->a);
        b = walk_right_operand_emit_t<Target>(
            e, &a, x->b,
            codegen_type_is_vector(c, lt) ? e->compile_context->t_size : lt);
        return walk_vector_lanes_emit_t<Target>(e, op, lt, a, rt, b, x->ty,
                                                false);
    }
    if (walk_operator_is_comparison_t<Target>(op)) {
        walk_scalar_check_t<Target>(e, x->a, lt);
        walk_scalar_check_t<Target>(e, x->b, rt);
        a = walk_value_emit_t<Target>(e, x->a);
        b = walk_right_operand_emit_t<Target>(e, &a, x->b, lt);
        if (codegen_type_is_float(c, lt))
            return Target::op_fcmp(e, op, lt, a, b);
        if (codegen_type_is_bitint_big(c, lt))
            return Target::op_bigcmp(e, op, lt, a, b);
        if (walk_type_is_wide_t<Target>(c, lt))
            return Target::op_wcmp(e, op, walk_type_is_signed_t<Target>(c, lt),
                                   a, b);
        if (a.kind == CODEGEN_VALUE_CONSTANT &&
            b.kind == CODEGEN_VALUE_CONSTANT)
            return codegen_value_constant(walk_comparison_fold_t<Target>(
                op, walk_type_is_signed_t<Target>(c, lt),
                codegen_integer_truncate(c, a.integer, lt),
                codegen_integer_truncate(c, b.integer, lt)));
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
        op == lex::LEX_TOKEN_MINUS && codegen_type_is_pointer_to_vla(c, lt)) {
        codegen_value d = walk_arithmetic_emit_t<Target>(
            e, lex::LEX_TOKEN_MINUS, e->compile_context->t_ptrdiff, a, b);

        return walk_arithmetic_emit_t<Target>(
            e, lex::LEX_TOKEN_SLASH, e->compile_context->t_ptrdiff, d,
            walk_vla_bytes_t<Target>(e, T(c, lt)->base));
    }
    if (codegen_type_is_pointer(c, lt) &&
        codegen_type_is_pointer_to_vla(c, lt) &&
        (op == lex::LEX_TOKEN_PLUS || op == lex::LEX_TOKEN_MINUS))
        return walk_pointer_add_vla_t<Target>(e, a, b, rt, lt,
                                              op == lex::LEX_TOKEN_MINUS);
    if (codegen_type_is_pointer(c, rt) &&
        codegen_type_is_pointer_to_vla(c, rt) && op == lex::LEX_TOKEN_PLUS)
        return walk_pointer_add_vla_t<Target>(e, b, a, lt, rt, false);
    if (codegen_type_is_pointer(c, lt) && codegen_type_is_pointer(c, rt) &&
        op == lex::LEX_TOKEN_MINUS) {
        int64_t es = static_cast<int64_t>(codegen_type_size(c, T(c, lt)->base));
        codegen_value d = walk_arithmetic_emit_t<Target>(
            e, lex::LEX_TOKEN_MINUS, e->compile_context->t_ptrdiff, a, b);

        if (es <= 1)
            return d;
        return walk_arithmetic_emit_t<Target>(e, lex::LEX_TOKEN_SLASH,
                                              e->compile_context->t_ptrdiff, d,
                                              codegen_value_constant(es));
    }
    if (codegen_type_is_pointer(c, lt) &&
        (op == lex::LEX_TOKEN_PLUS || op == lex::LEX_TOKEN_MINUS))
        return walk_pointer_add_t<Target>(
            e, a, b, rt,
            static_cast<int64_t>(codegen_type_size(c, T(c, lt)->base)) ?: 1,
            op == lex::LEX_TOKEN_MINUS);
    if (codegen_type_is_pointer(c, rt) && op == lex::LEX_TOKEN_PLUS)
        return walk_pointer_add_t<Target>(
            e, b, a, lt,
            static_cast<int64_t>(codegen_type_size(c, T(c, rt)->base)) ?: 1,
            false);
    /* Wide integer values are addresses; shift helpers need a scalar count. */
    if ((op == lex::LEX_TOKEN_LESS_LESS ||
         op == lex::LEX_TOKEN_GREATER_GREATER) &&
        (walk_type_is_wide_t<Target>(c, rt) ||
         codegen_type_is_bitint_big(c, rt)))
        b = walk_value_convert_t<Target>(
            e, b, rt, codegen_type_primitive(cc::AST_TYPE_INT));
    return walk_arithmetic_emit_t<Target>(e, op, x->ty, a, b);
}

/* a value 0 or 1 from a condition */
template <class Target>
static codegen_value walk_condition_value_t(codegen_context *e, uint32_t n)
{
    int64_t sl = walk_slot_temporary_t<Target>(e, 4, 4);
    codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME, .align = 4, .offset = sl};
    uint32_t lf = walk_label_new_t<Target>(e), lj = walk_label_new_t<Target>(e);
    codegen_value one = codegen_value_constant(1),
                  zero = codegen_value_constant(0);
    int r;

    e->walk_state->condition_jumped = false;
    walk_condition_emit_t<Target>(e, n, false, lf);
    if (e->walk_state->condition_jumped) {
        /* false whatever it evaluated (x && 0, the operands' effects done): the constant, so an
		   inlined function returning it (dax_mapping) folds its callers' tests */
        e->walk_state->condition_jumped = false;
        Target::op_label(e, lf);
        return codegen_value_constant(0);
    }
    walk_lvalue_store_t<Target>(e, &l, codegen_type_primitive(cc::AST_TYPE_INT),
                                &one);
    Target::op_jump(e, lj);
    walk_label_place_t<Target>(e, lf);
    walk_lvalue_store_t<Target>(e, &l, codegen_type_primitive(cc::AST_TYPE_INT),
                                &zero);
    walk_label_place_t<Target>(e, lj);
    r = Target::op_treg(e);
    Target::op_load(e, r, &l, 4, false);
    return walk_value_from_register_t<Target>(r);
}

/* a ? b : c (b == 0: a ?: c) */
template <class Target>
static codegen_value walk_ternary_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    cc::ast_qualified_type t = x->ty;
    bool vd = KIND(c, t) == cc::AST_TYPE_VOID;
    int64_t sl;
    if (vd) {
        sl = 0;
    } else {
        sl = walk_slot_temporary_t<Target>(e, 8, 8);
    }
    codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = sl};
    uint32_t lf = walk_label_new_t<Target>(e), lj = walk_label_new_t<Target>(e);
    codegen_value v;
    int r;

    if (x->b && walk_expression_is_constant_t<Target>(e, x->a) &&
        !walk_branch_entry_check_t<Target>(c, x->b) &&
        !walk_branch_entry_check_t<Target>(c, x->c)) {
        codegen_value k = walk_value_emit_t<Target>(e, x->a);
        if (k.kind == CODEGEN_VALUE_CONSTANT) {
            uint32_t selected;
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
        codegen_value a = walk_value_emit_t<Target>(e, x->a);
        int ra = walk_value_to_register_t<Target>(e, &a);

        Target::op_store(e, ra, &l, 8);
        a = walk_value_convert_t<Target>(
            e, a, N(x->a)->ty, codegen_type_primitive(cc::AST_TYPE_BOOL));
        Target::op_brz(e, a, 4, false, lf);
        Target::op_jump(e, lj);
    } else {
        int k = -1;

        /* a condition known here (after inlining, or from its form): one arm only, as
		   clang -O2 (an error() call or a link_error in the other is gone) */
        if (!(e->unit->node_flags[x->b] & CODEGEN_NODE_HAS_LABEL) &&
            !(e->unit->node_flags[x->c] & CODEGEN_NODE_HAS_LABEL)) {
            cc::Value kc;

            k = codegen_condition_fold(e, x->a);
            if (k < 0 && cc::eval(c, x->a, &kc) &&
                kc.kind == cc::CC_VALUE_INTEGER)
                k = kc.i !=
                    0; /* (sizeof(t) == sizeof(t[1]) && ...: the kernel's _IOC_TYPECHECK) */
            if (k < 0 && !codegen_expression_has_side_effects(c, x->a) &&
                walk_expression_is_constant_t<Target>(e, x->a)) {
                codegen_value kv = walk_value_convert_t<Target>(
                    e, walk_value_emit_t<Target>(e, x->a), N(x->a)->ty,
                    codegen_type_primitive(cc::AST_TYPE_BOOL));

                if (kv.kind == CODEGEN_VALUE_CONSTANT) {
                    k = static_cast<int>(kv.integer != 0);
                } else {
                    k = (walk_value_free_t<Target>(e, &kv), -1);
                }
            }
        }
        if (k >= 0) {
            uint32_t selected_2;
            if (k) {
                selected_2 = x->b;
            } else {
                selected_2 = x->c;
            }
            v = walk_value_emit_t<Target>(e, selected_2);
            if (vd)
                return walk_value_free_t<Target>(e, &v),
                       codegen_value_constant(0);
            if (v.kind == CODEGEN_VALUE_CONSTANT &&
                codegen_type_is_integer(
                    c, t)) /* (stays a constant: an asm "i" operand) */
                return codegen_value_constant(
                    codegen_integer_truncate(c, v.integer, t));
            r = walk_value_to_register_t<Target>(e, &v);
            Target::op_store(e, r, &l, 8);
            Target::op_tfree(e, r);
            r = walk_register_temporary_new_t<Target>(e, t);
            Target::op_load(e, r, &l, 8, false);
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
                Target::op_store(e, r, &l, 8);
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
        Target::op_store(e, r, &l, 8);
        Target::op_tfree(e, r);
    }
    walk_label_place_t<Target>(e, lj);
    if (vd)
        return codegen_value_constant(0);
    r = walk_register_temporary_new_t<Target>(e, t);
    Target::op_load(e, r, &l, 8, false);
    return walk_value_from_register_t<Target>(r);
}

/* l's value in a new register (l and its register stay) */
template <class Target>
codegen_value walk_lvalue_reload_t(codegen_context *e, const codegen_lvalue *l,
                                   cc::ast_qualified_type t)
{
    int r;

    if (l->is_bitfield) {
        e->volatile_untag_depth += (AST_QUALIFIED_TYPE_QUALIFIERS(t) &
                                    cc::AST_QUALIFIER_VOLATILE) != 0;
        codegen_value v = walk_bitfield_load_t<Target>(e, l, t);

        e->volatile_untag_depth -= (AST_QUALIFIED_TYPE_QUALIFIERS(t) &
                                    cc::AST_QUALIFIER_VOLATILE) != 0;
        return v;
    }
    if (walk_type_is_in_memory_t<Target>(e, t)) {
        /* the object's address in a new register (l keeps its own) */
        codegen_lvalue t2 = *l;

        if (t2.kind == CODEGEN_LVALUE_REGISTER) {
            t2.register_number = static_cast<uint8_t>(Target::op_treg(e));
            Target::op_mov(e, t2.register_number, l->register_number);
        }
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &t2));
    }
    r = walk_register_temporary_new_t<Target>(e, t);
    e->volatile_untag_depth +=
        (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE) != 0;
    Target::op_load(e, r, l, walk_type_size_t<Target>(e->compile_context, t),
                    walk_type_is_signed_t<Target>(e->compile_context, t));
    e->volatile_untag_depth -=
        (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE) != 0;
    return walk_value_from_register_t<Target>(r);
}

/* the bytes of the object at v (type t, held by address) into l; l's address is the value */
template <class Target>
codegen_value walk_lvalue_store_memory_t(codegen_context *e, codegen_lvalue *l,
                                         cc::ast_qualified_type t,
                                         codegen_value v)
{
    int rs = walk_value_to_register_t<Target>(e, &v);
    if (l->is_bitfield) {
        walk_bitfield_store_t<Target>(e, l, t, rs);
        Target::op_tfree(e, rs);
        codegen_value result = walk_bitfield_load_t<Target>(e, l, t);
        walk_lvalue_free_t<Target>(e, l);
        return result;
    }
    int rd = Target::op_laddr(e, l);

    if (codegen_type_is_record(e->compile_context, t) &&
        (T(e->compile_context, t)->flags & cc::AST_TYPE_FLAG_ATOMIC)) {
        int size = walk_atomic_record_size_t<Target>(e, t);
        uint64_t payload = codegen_type_size(
            e->compile_context,
            AST_QUALIFIED_TYPE(T(e->compile_context, t)->n, 0));
        codegen_lvalue tmp = {
            .kind = CODEGEN_LVALUE_FRAME,
            .align = static_cast<uint32_t>(size),
            .offset = walk_slot_temporary_t<Target>(
                e, static_cast<uint64_t>(size), static_cast<uint32_t>(size))};
        int snapshot = Target::op_laddr(e, &tmp);
        int value;

        /* Padding belongs to the atomic representation, not the RHS object. */
        Target::op_zero(e, snapshot, static_cast<uint64_t>(size));
        Target::op_copy(e, snapshot, rs, payload);
        Target::op_tfree(e, rs);
        value = Target::op_treg(e);
        Target::op_load(e, value, &tmp, size, false);
        Target::op_atomic(e, WALK_ATOMIC_STORE, size, rd, value, -1);
        Target::op_tfree(e, value);
        Target::op_tfree(e, rd);
        /* Assignment yields the stored value even if another writer changes l. */
        return walk_value_from_register_t<Target>(snapshot);
    }
    if (codegen_type_is_vector(e->compile_context, t))
        e->copied_vector = t;
    Target::op_copy(e, rd, rs, codegen_type_size(e->compile_context, t));
    e->copied_vector = 0;
    Target::op_tfree(e, rs);
    return walk_value_from_register_t<Target>(rd);
}

/* the type l op r is computed in, for l of type lt op= r of type rt */
template <class Target>
static cc::ast_qualified_type walk_operation_type_t(cc::Context *c, int op,
                                                    cc::ast_qualified_type lt,
                                                    cc::ast_qualified_type rt)
{
    cc::ast_qualified_type pl;
    if (walk_type_size_t<Target>(c, lt) >= 4) {
        pl = lt;
    } else {
        pl = codegen_type_primitive(cc::AST_TYPE_INT);
    }

    if (codegen_type_is_bitint_big(c, lt) ||
        codegen_type_is_bitint_big(c, rt)) {
        if (op == lex::LEX_TOKEN_LESS_LESS ||
            op == lex::LEX_TOKEN_GREATER_GREATER)
            return lt;
        unsigned lb;
        if (codegen_type_is_bitint_big(c, lt)) {
            lb = T(c, lt)->n;
        } else {
            lb = static_cast<unsigned>(codegen_type_size(c, lt)) * 8;
        }
        unsigned rb;
        if (codegen_type_is_bitint_big(c, rt)) {
            rb = T(c, rt)->n;
        } else {
            rb = static_cast<unsigned>(codegen_type_size(c, rt)) * 8;
        }
        if (rb > lb || (rb == lb && !walk_type_is_signed_t<Target>(c, rt))) {
            return rt;
        } else {
            return lt;
        }
    }

    if (codegen_type_is_float(c, lt) || codegen_type_is_float(c, rt)) {
        if (!codegen_type_is_float(c, lt) ||
            (codegen_type_is_float(c, rt) && KIND(c, rt) > KIND(c, lt))) {
            return rt;
        } else {
            return lt;
        }
    }
    if (op == lex::LEX_TOKEN_LESS_LESS || op == lex::LEX_TOKEN_GREATER_GREATER)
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
static codegen_value walk_bitint_value_normalize_t(codegen_context *e,
                                                   codegen_value v,
                                                   cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;
    {
        unsigned bits = T(c, t)->n;

        if (bits > 64)
            return Target::op_wbitint(e, v, bits, codegen_type_is_signed(c, t));
        if (v.kind == CODEGEN_VALUE_CONSTANT)
            return walk_value_constant_t<Target>(c, v.integer, t);
        if (bits < 64) {
            v = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, v,
                               codegen_value_constant(64 - bits));
            v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8,
                               codegen_type_is_signed(c, t), v,
                               codegen_value_constant(64 - bits));
        }
    }
    return v;
}

/* x = y, x op= y: the value stored */
template <class Target>
static codegen_value walk_assignment_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    uint32_t as = 0;
    int64_t ak = 0;
    bool ael = !x->aux && walk_array_element_of_t<Target>(e, x->a, &as, &ak);
    codegen_value v = walk_assignment_emit_inner_t<Target>(e, n);
    walk_state *W = e->walk_state;

    cc::Value cv;

    if (ael && W->array_element_count < 16 &&
        (v.kind == CODEGEN_VALUE_CONSTANT ||
         (cc::eval(c, x->b, &cv) && cv.kind == cc::CC_VALUE_INTEGER))) {
        int i = W->array_element_count++;

        W->array_elements[i].symbol = as,
        W->array_elements[i].generation = W->generation,
        W->array_elements[i].instance = W->instance;
        W->array_elements[i].index = ak,
        W->array_elements[i].value = codegen_integer_truncate(
            c, v.kind == CODEGEN_VALUE_CONSTANT ? v.integer : cv.i,
            N(x->a)->ty);
    }
    return v;
}

template <class Target>
static codegen_value walk_assignment_emit_inner_t(codegen_context *e,
                                                  uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    cc::ast_qualified_type lt = N(x->a)->ty;
    codegen_lvalue l;
    codegen_value v;

    walk_scalar_check_t<Target>(e, x->a, lt);
    if (walk_type_is_in_memory_t<Target>(e, lt) && !x->aux) {
        /* the bytes of the right side's object, then the left's address as the value */
        codegen_value s = walk_value_emit_t<Target>(e, x->b);

        l = walk_lvalue_emit_t<Target>(e, x->a);
        return walk_lvalue_store_memory_t<Target>(e, &l, lt, s);
    }
    if (x->aux && unlikely(T(c, lt)->flags & cc::AST_TYPE_FLAG_ATOMIC))
        return walk_atomic_read_modify_write_t<Target>(e, n);
    if (x->aux && unlikely(codegen_type_is_vector(c, lt))) {
        /* v op= w: the right side first, the lanes into a temporary, its bytes into v */
        cc::ast_qualified_type rt = N(x->b)->ty;
        codegen_value b = walk_value_emit_t<Target>(e, x->b), a;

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
        cc::ast_qualified_type rt = N(x->b)->ty;
        codegen_value a, b;

        /* as clang: the right side first, then the left's address and value */
        b = walk_value_emit_t<Target>(e, x->b);
        if ((x->aux == lex::LEX_TOKEN_LESS_LESS ||
             x->aux == lex::LEX_TOKEN_GREATER_GREATER) &&
            (walk_type_is_wide_t<Target>(c, rt) ||
             codegen_type_is_bitint_big(c, rt))) {
            b = walk_value_convert_t<Target>(
                e, b, rt, codegen_type_primitive(cc::AST_TYPE_INT));
            rt = codegen_type_primitive(cc::AST_TYPE_INT);
        }
        if (b.kind == CODEGEN_VALUE_REGISTER &&
            walk_temporaries_are_short_t<Target>(e, rt)) {
            int64_t sl = walk_slot_temporary_t<Target>(e, 8, 8);
            codegen_lvalue t = {
                .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = sl};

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
                                               x->aux == lex::LEX_TOKEN_MINUS);
        } else if (codegen_type_is_pointer(c, lt)) {
            v = walk_pointer_add_t<Target>(
                e, a, b, rt,
                static_cast<int64_t>(codegen_type_size(c, T(c, lt)->base)) ?: 1,
                x->aux == lex::LEX_TOKEN_MINUS);
        } else {
            cc::ast_qualified_type ct =
                walk_operation_type_t<Target>(c, x->aux, lt, rt);

            a = walk_value_convert_t<Target>(e, a, lt, ct);
            if (x->aux != lex::LEX_TOKEN_LESS_LESS &&
                x->aux != lex::LEX_TOKEN_GREATER_GREATER)
                b = walk_value_convert_t<Target>(
                    e, b, rt, ct); /* (a shift count stays as it is) */
            v = walk_value_convert_t<Target>(
                e, walk_arithmetic_emit_t<Target>(e, x->aux, ct, a, b), ct, lt);
        }
    }
    if (walk_type_is_in_memory_t<Target>(e, lt))
        return walk_lvalue_store_memory_t<Target>(e, &l, lt, v);
    if (e->unit->options->opt && codegen_type_size(c, lt) <= 8) {
        int k = codegen_array_element_slot(e, x->a, true);
        if (k >= 0) {
            e->known_values_valid &= static_cast<uint16_t>(~(1u << k));
            if (v.kind == CODEGEN_VALUE_CONSTANT) {
                e->known_values[k] = static_cast<int64_t>(
                    codegen_integer_truncate(c, v.integer, lt));
                e->known_values_valid |= static_cast<uint16_t>(1u << k);
            }
        }
    }
    {
        int r = walk_value_to_register_t<Target>(e, &v);

        walk_lvalue_store_register_t<Target>(e, &l, lt, r);
        if (unlikely(T(c, lt)->flags & cc::AST_TYPE_FLAG_ATOMIC))
            Target::op_atomic(e, WALK_ATOMIC_FENCE, 8, -1, -1,
                              -1); /* a sequentially consistent store */
        if (l.is_bitfield) {
            /* the value is the field's (truncated to its width) */
            Target::op_tfree(e, r);
            v = walk_bitfield_load_t<Target>(e, &l, lt);
            walk_lvalue_free_t<Target>(e, &l);
            return v;
        }
        walk_lvalue_free_t<Target>(e, &l);
        return walk_value_from_register_t<Target>(r);
    }
}

/* a ++ or -- of the value a of type t: the new value */
template <class Target>
static codegen_value walk_increment_value_t(codegen_context *e,
                                            cc::ast_qualified_type t, bool dec,
                                            codegen_value a)
{
    cc::Context *c = e->compile_context;
    int64_t d;
    if (codegen_type_is_pointer(c, t)) {
        d = static_cast<int64_t>(codegen_type_size(c, T(c, t)->base));
    } else {
        d = 1;
    }

    if (KIND(c, t) == cc::AST_TYPE_BOOL) {
        /* ++ gives 1; -- gives a - 1 != 0, which is !a */
        if (!dec) {
            walk_value_free_t<Target>(e, &a);
            return codegen_value_constant(1);
        }
        return Target::op_cmp(e, lex::LEX_TOKEN_EQUAL_EQUAL, 4, false, a,
                              codegen_value_constant(0));
    }
    if (codegen_type_is_pointer(c, t) && codegen_type_is_pointer_to_vla(c, t))
        return walk_pointer_add_vla_t<Target>(e, a, codegen_value_constant(1),
                                              e->compile_context->t_ptrdiff, t,
                                              dec);
    return walk_arithmetic_emit_t<Target>(
        e, dec ? lex::LEX_TOKEN_MINUS : lex::LEX_TOKEN_PLUS,
        codegen_type_is_pointer(c, t) ? e->compile_context->t_size : t, a,
        codegen_type_is_float(c, t)
            ? walk_value_convert_t<Target>(
                  e, codegen_value_constant(1),
                  codegen_type_primitive(cc::AST_TYPE_INT), t)
            : codegen_value_constant(d ? d : 1));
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
static codegen_value walk_atomic_read_modify_write_t(codegen_context *e,
                                                     uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    bool asg = x->op == cc::AST_NODE_ASSIGN,
         post = x->op == cc::AST_NODE_POST_INCREMENT ||
                x->op == cc::AST_NODE_POST_DECREMENT;
    bool dec = x->op == cc::AST_NODE_PRE_DECREMENT ||
               x->op == cc::AST_NODE_POST_DECREMENT;
    cc::ast_qualified_type lt = N(x->a)->ty, rt = asg ? N(x->b)->ty : lt;
    int sz = walk_type_size_t<Target>(c, lt), ra, o, res = -1, oldr = -1;
    codegen_lvalue l, bs = {.kind = CODEGEN_LVALUE_FRAME, .align = 8},
                      s = {.kind = CODEGEN_LVALUE_FRAME, .align = 8};
    uint32_t top = walk_label_new_t<Target>(e),
             done = walk_label_new_t<Target>(e);

    if (walk_type_is_in_memory_t<Target>(e, lt) ||
        (asg && walk_type_is_in_memory_t<Target>(e, rt)) ||
        (sz != 1 && sz != 2 && sz != 4 && sz != 8))
        walk_unsupported_fail(e, n, "this operation on an _Atomic object");
    if (asg) {
        codegen_value b = walk_value_emit_t<Target>(e, x->b);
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
    o = Target::op_atomic(e, WALK_ATOMIC_LOAD, sz, ra, -1, -1);
    walk_label_place_t<Target>(e, top);
    Target::op_store(e, o, &s, sz);
    {
        codegen_value a = walk_lvalue_reload_t<Target>(e, &s, lt), v;
        int r, nw, got;

        if (post) {
            codegen_value ov = walk_lvalue_reload_t<Target>(e, &s, lt);

            oldr = walk_value_to_register_t<Target>(e, &ov);
        }
        if (asg) {
            codegen_value b = walk_value_from_register_t<Target>(
                walk_register_temporary_new_t<Target>(e, rt));

            Target::op_load(e, b.register_number, &bs, 8, false);
            if (codegen_type_is_pointer(c, lt) &&
                codegen_type_is_pointer_to_vla(c, lt)) {
                v = walk_pointer_add_vla_t<Target>(
                    e, a, b, rt, lt, x->aux == lex::LEX_TOKEN_MINUS);
            } else if (codegen_type_is_pointer(c, lt)) {
                v = walk_pointer_add_t<Target>(
                    e, a, b, rt,
                    static_cast<int64_t>(codegen_type_size(c, T(c, lt)->base))
                        ?: 1,
                    x->aux == lex::LEX_TOKEN_MINUS);
            } else {
                cc::ast_qualified_type ct =
                    walk_operation_type_t<Target>(c, x->aux, lt, rt);

                a = walk_value_convert_t<Target>(e, a, lt, ct);
                if (x->aux != lex::LEX_TOKEN_LESS_LESS &&
                    x->aux != lex::LEX_TOKEN_GREATER_GREATER)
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
        got = Target::op_atomic(e, WALK_ATOMIC_COMPARE_EXCHANGE, sz, ra, nw, o);
        Target::op_tfree(e, nw);
        Target::op_cmpbr(e, lex::LEX_TOKEN_EQUAL_EQUAL, 8, false,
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
static codegen_value walk_increment_emit_t(codegen_context *e, uint32_t n)
{
    return walk_increment_emit_kept_t<Target>(e, n, nullptr);
}

/* ++x, --x (and x++, x--); kept: for ++x and --x of a scalar in a register, x's lvalue, kept for the caller
   (C++: ++x is x, an lvalue; 0 kind when it is not kept), the value none */
template <class Target>
static codegen_value walk_increment_emit_kept_t(codegen_context *e, uint32_t n,
                                                codegen_lvalue *kept)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    cc::ast_qualified_type t = N(x->a)->ty;
    bool post = x->op == cc::AST_NODE_POST_INCREMENT ||
                x->op == cc::AST_NODE_POST_DECREMENT,
         dec = x->op == cc::AST_NODE_PRE_DECREMENT ||
               x->op == cc::AST_NODE_POST_DECREMENT;
    int64_t d;
    if (codegen_type_is_pointer(c, t)) {
        d = static_cast<int64_t>(codegen_type_size(c, T(c, t)->base));
    } else {
        d = 1;
    }
    cc::ast_qualified_type ot;
    if (codegen_type_is_pointer(c, t)) {
        ot = e->compile_context->t_size;
    } else {
        ot = t;
    }
    codegen_lvalue l;
    codegen_value old = {0}, nv;
    int r;

    (void)d, (void)ot;
    walk_scalar_check_t<Target>(e, x->a, t);
    if (unlikely(T(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC))
        return walk_atomic_read_modify_write_t<Target>(e, n);
    l = walk_lvalue_emit_t<Target>(e, x->a);
    if (post && walk_type_is_in_memory_t<Target>(e, t)) {
        /* the old value of an object held by address: a copy */
        codegen_lvalue cp = {
            .kind = CODEGEN_LVALUE_FRAME,
            .align = codegen_type_alignment(c, t),
            .offset = walk_slot_temporary_t<Target>(
                e, codegen_type_size(c, t), codegen_type_alignment(c, t))};

        old = walk_lvalue_store_memory_t<Target>(
            e, &cp, t, walk_lvalue_reload_t<Target>(e, &l, t));
        nv = walk_increment_value_t<Target>(
            e, t, dec, walk_lvalue_reload_t<Target>(e, &l, t));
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
        Target::op_tfree(e, r);
        nv = walk_bitfield_load_t<Target>(e, &l, t);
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
static codegen_value walk_unary_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    uint32_t operand = em_double_unary(e, n);
    codegen_value a;

    if (operand)
        return walk_value_emit_t<Target>(e, operand);
    if (unlikely(codegen_type_is_vector(c, x->ty))) {
        a = walk_value_emit_t<Target>(e, x->a);
        if (x->aux == lex::LEX_TOKEN_PLUS)
            return a;
        return walk_vector_lanes_emit_t<Target>(
            e, x->aux, N(x->a)->ty, a, N(x->a)->ty, codegen_value_constant(0),
            x->ty, true);
    }
    if (x->aux == lex::LEX_TOKEN_EXCLAMATION) {
        /* !call() with the call folded or inlined to a constant (!__builtin_strcmp(op, "<")):
		   the constant; else as a condition */
        uint32_t tc = x->a;

        while (N(tc)->op == cc::AST_NODE_CAST && N(tc)->a)
            tc = N(tc)->a;
        if ((N(tc)->op == cc::AST_NODE_CALL ||
             (!codegen_expression_has_side_effects(c, x->a) &&
              walk_expression_is_constant_t<Target>(e, x->a)) ||
             N(tc)->op == cc::AST_NODE_UNARY) &&
            !codegen_type_is_float(c, N(x->a)->ty) &&
            !walk_type_is_in_memory_t<Target>(e, N(x->a)->ty)) {
            codegen_value v = walk_value_emit_t<Target>(e, x->a);

            if (v.kind == CODEGEN_VALUE_CONSTANT)
                return codegen_value_constant(v.integer == 0);
            if (v.kind == CODEGEN_VALUE_ADDRESS)
                return walk_value_free_t<Target>(e, &v),
                       codegen_value_constant(0);
            v = walk_value_convert_t<Target>(
                e, v, N(x->a)->ty, codegen_type_primitive(cc::AST_TYPE_BOOL));
            return walk_arithmetic_emit_t<Target>(
                e, lex::LEX_TOKEN_CARET,
                codegen_type_primitive(cc::AST_TYPE_INT),
                walk_value_convert_t<Target>(
                    e, v, codegen_type_primitive(cc::AST_TYPE_BOOL),
                    codegen_type_primitive(cc::AST_TYPE_INT)),
                codegen_value_constant(1));
        }
        return walk_condition_value_t<Target>(e, n);
    }
    walk_scalar_check_t<Target>(e, n, x->ty);
    a = walk_value_emit_t<Target>(e, x->a);
    if (x->aux == lex::LEX_TOKEN_PLUS)
        return a;
    if (codegen_type_is_float(c, x->ty))
        return Target::op_fneg(e, x->ty, a);
    if (codegen_type_is_bitint_big(c, x->ty)) {
        i128 selected;
        if (x->aux == lex::LEX_TOKEN_MINUS) {
            selected = 0;
        } else {
            selected = -1;
        }
        return Target::op_bigbin(
            e,
            x->aux == lex::LEX_TOKEN_MINUS ? lex::LEX_TOKEN_MINUS
                                           : lex::LEX_TOKEN_CARET,
            x->ty, Target::op_bigconst(e, x->ty, nullptr, selected), a);
    }
    if (walk_type_is_wide_t<Target>(c, x->ty))
        return Target::op_wun(e, x->aux, a);
    if (a.kind == CODEGEN_VALUE_CONSTANT) {
        i128 selected_2;
        if (x->aux == lex::LEX_TOKEN_MINUS) {
            selected_2 = -a.integer;
        } else {
            selected_2 = ~a.integer;
        }
        return walk_value_constant_t<Target>(c, selected_2, x->ty);
    }
    {
        codegen_value v = Target::op_un(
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
static void walk_argument_slot_store_t(codegen_context *e, walk_argument *a,
                                       cc::ast_qualified_type t,
                                       codegen_value v)
{
    cc::Context *c = e->compile_context;
    codegen_lvalue l;

    uint64_t size_2;
    if (a->size > 8) {
        size_2 = (a->size + 7) & ~static_cast<uint64_t>(7);
    } else {
        size_2 = 8;
    }
    a->slot = walk_slot_temporary_t<Target>(e, size_2, a->align);
    l = VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_FRAME, .align = 8,
                    .offset = a->slot);
    if (walk_type_is_in_memory_t<Target>(e, t)) {
        int rs = walk_value_to_register_t<Target>(e, &v),
            rd = Target::op_laddr(e, &l);

        /* (a vector argument is one value: promotable) */
        if (codegen_type_is_vector(c, t))
            e->copied_vector = t;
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
static bool walk_fabs_call_t(codegen_context *e, uint32_t n, uint32_t s,
                             codegen_value *out)
{
    if constexpr (!Target::is_vir) {
        return false;
    } else {
        cc::Context *c = e->compile_context;
        const cc::node *x = N(n);
        uint32_t id = c->syms[s].name;

        if (x->c != 1 || c->syms[s].body ||
            c->syms[s].sc == cc::AST_STORAGE_STATIC || !e->unit->options->opt ||
            e->unit->options->no_builtin ||
            codegen_symbol_attributes(c, s)->asmname)
            return false;
        cc::ast_qualified_type at = N(c->lists[x->b])->ty;
        bool single = CODEGEN_IDENTIFIER_IS(id, "fabsf");

        if (!single && !CODEGEN_IDENTIFIER_IS(id, "fabs"))
            return false;
        int wanted = cc::AST_TYPE_DOUBLE;

        if (single)
            wanted = cc::AST_TYPE_FLOAT;
        if (KIND(c, at) != wanted || KIND(c, x->ty) != wanted)
            return false;
        *out = Target::op_fabs(e, x->ty,
                               walk_value_emit_t<Target>(e, c->lists[x->b]));
        return true;
    }
}

/* f((double)x) for x a float and f floor, ceil, ... (exact in float): fN in float
   (clang -O2's shrinking of library calls): FN_* + 1, 0 when not */
template <class Target>
static int walk_library_call_shrink_t(codegen_context *e, uint32_t n,
                                      uint32_t s)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n), *a;
    uint32_t id = c->syms[s].name;

    if (x->c != 1 || c->syms[s].sc == cc::AST_STORAGE_STATIC ||
        KIND(c, N(n)->ty) != cc::AST_TYPE_DOUBLE || !e->unit->options->opt ||
        codegen_symbol_attributes(c, s)->asmname ||
        e->unit->options->no_builtin)
        return 0; /* (an asm-renamed floor is not the library's) */
    a = N(c->lists[x->b]);
    if (a->op != cc::AST_NODE_CAST || KIND(c, a->ty) != cc::AST_TYPE_DOUBLE ||
        KIND(c, N(a->a)->ty) != cc::AST_TYPE_FLOAT)
        return 0;
    return CODEGEN_IDENTIFIER_IS(id, "floor")       ? CODEGEN_LIBRARY_FLOORF + 1
           : CODEGEN_IDENTIFIER_IS(id, "ceil")      ? CODEGEN_LIBRARY_FLOORF + 2
           : CODEGEN_IDENTIFIER_IS(id, "trunc")     ? CODEGEN_LIBRARY_FLOORF + 3
           : CODEGEN_IDENTIFIER_IS(id, "round")     ? CODEGEN_LIBRARY_FLOORF + 4
           : CODEGEN_IDENTIFIER_IS(id, "rint")      ? CODEGEN_LIBRARY_FLOORF + 5
           : CODEGEN_IDENTIFIER_IS(id, "nearbyint") ? CODEGEN_LIBRARY_FLOORF + 6
           : CODEGEN_IDENTIFIER_IS(id, "fabs")      ? CODEGEN_LIBRARY_FLOORF + 7
                                                    : 0;
}

/* memcpy/memmove/memset (kind) of a constant size up to 64 bytes: inline, as clang (a freestanding vDSO
   has no memcpy); memset only of a constant byte.  The value is the destination, as the call returns. */
template <class Target>
static bool walk_memory_call_inline_t(codegen_context *e, uint32_t n, int kind,
                                      codegen_value *out)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    cc::Value cv;
    int64_t limit = 64;

    /* (a vector of several registers copied whole: its bytes) */
    if (kind == cc::CC_LIBRARY_KIND_MEMCPY && x->c == 3 &&
        cc::eval(c, c->lists[x->b + 2], &cv) &&
        cv.kind == cc::CC_VALUE_INTEGER && cv.i > 64 && cv.i <= 512)
        for (uint32_t side = 0; side < 2; side++) {
            uint32_t arg_node = c->lists[x->b + side];

            while (N(arg_node)->op == cc::AST_NODE_CAST &&
                   codegen_type_is_pointer(c, N(N(arg_node)->a)->ty))
                arg_node = N(arg_node)->a;
            if (!codegen_type_is_pointer(c, N(arg_node)->ty))
                continue;
            cc::ast_qualified_type pointee = T(c, N(arg_node)->ty)->base;

            if (codegen_type_is_vector(c, pointee) &&
                static_cast<int64_t>(codegen_type_size(c, pointee)) == cv.i)
                limit = static_cast<int64_t>(cv.i);
        }
    if (!(kind >= cc::CC_LIBRARY_KIND_MEMCPY &&
          kind <= cc::CC_LIBRARY_KIND_MEMSET) ||
        !(cc::eval(c, c->lists[x->b + 2], &cv) &&
          cv.kind == cc::CC_VALUE_INTEGER && cv.i >= 0 && cv.i <= limit) ||
        (kind == cc::CC_LIBRARY_KIND_MEMSET &&
         !(cc::eval(c, c->lists[x->b + 1], &cv) &&
           cv.kind == cc::CC_VALUE_INTEGER)))
        return false;
    {
        uint64_t len;
        codegen_value d = walk_value_emit_t<Target>(e, c->lists[x->b]), v2;
        int rd = walk_value_to_register_t<Target>(e, &d);

        cc::eval(c, c->lists[x->b + 2], &cv);
        len = static_cast<uint64_t>(cv.i);
        if (kind == cc::CC_LIBRARY_KIND_MEMSET) {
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
                codegen_value pattern =
                    codegen_value_constant(static_cast<int64_t>(
                        (byte * 0x0101010101010101ull) >> (64 - 8 * width)));
                int r = walk_value_to_register_t<Target>(e, &pattern);
                codegen_lvalue at = {.kind = CODEGEN_LVALUE_REGISTER,
                                     .register_number =
                                         static_cast<uint8_t>(rd),
                                     .offset = static_cast<int64_t>(off)};

                Target::op_store(e, r, &at, width);
                Target::op_tfree(e, r);
                off += static_cast<uint64_t>(width);
            }
        } else {
            codegen_value sv = walk_value_emit_t<Target>(e, c->lists[x->b + 1]);
            int rs = walk_value_to_register_t<Target>(e, &sv);

            if (len &&
                kind ==
                    cc::CC_LIBRARY_KIND_MEMMOVE) { /* memmove: through a slot (the two may overlap) */
                codegen_lvalue t = {
                    .kind = CODEGEN_LVALUE_FRAME,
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
                    while (N(arg_node)->op == cc::AST_NODE_CAST &&
                           codegen_type_is_pointer(c, N(N(arg_node)->a)->ty))
                        arg_node = N(arg_node)->a;
                    cc::ast_qualified_type pt = N(arg_node)->ty;

                    if (!codegen_type_is_pointer(c, pt))
                        continue;
                    cc::ast_qualified_type pointee = T(c, pt)->base;

                    if (codegen_type_is_vector(c, pointee) &&
                        codegen_type_size(c, pointee) == len)
                        e->copied_vector = pointee;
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
static codegen_value walk_alloca_t(codegen_context *e, uint32_t an)
{
    cc::Context *c = e->compile_context;
    codegen_value v = walk_value_emit_t<Target>(e, an);

    e->dynamic_frame = true;
    codegen_value p =
        Target::op_alloca(e, walk_value_convert_t<Target>(
                                 e, v, N(an)->ty, e->compile_context->t_size));
    /* Preserve this allocation across every currently active VLA scope. */
    if (e->walk_state->vla_count) {
        int sp = Target::op_spget(e);

        for (int i = e->walk_state->inline_call
                         ? e->walk_state->inline_call->vla_base
                         : 0;
             i < e->walk_state->vla_count; ++i) {
            codegen_lvalue saved = {
                .kind = CODEGEN_LVALUE_FRAME,
                .align = 8,
                .offset =
                    walk_local_slot_t<Target>(e, e->walk_state->vla[i]) + 8};
            Target::op_store(e, sp, &saved, 8);
        }
        Target::op_tfree(e, sp);
    }
    return p;
}

template <class Target>
static codegen_value walk_call_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    const cc::node *fx = N(x->a);
    cc::ast_qualified_type pt = fx->ty, ft = codegen_type_is_pointer(c, pt)
                                                 ? T(c, pt)->base
                                                 : pt;
    const cc::ctype *f = T(c, ft);
    uint32_t ref = 0;
    codegen_value fn = {0};
    walk_argument argbuf[64], *args = argbuf, r = {0};
    bool musttail = x->aux == cc::AST_CALL_MUSTTAIL;
    bool var = (f->flags & (cc::AST_TYPE_FLAG_VARIADIC |
                            cc::AST_TYPE_FLAG_NO_PROTOTYPE)) != 0,
         rec_ = walk_type_is_in_memory_t<Target>(e, f->base);
    codegen_value mv;
    uint32_t na =
        x->c; /* the arguments passed (a fortified call drops the object size) */
    /* (this call's, not one of its arguments') */
    int64_t into = e->call_destination;
    e->call_destination = 0;

    /* Keep common calls on the stack; large calls scale with their arity. */
    if (x->c > sizeof argbuf / sizeof *argbuf &&
        !(args = static_cast<walk_argument *>(
              malloc(static_cast<size_t>(x->c) * sizeof *args))))
        codegen_fatal_report(e, x->loc, "out of memory");
    if (musttail) {
        codegen_musttail_check(e, n, e->walk_state->function_symbol);
        if (e->walk_state->inline_call || e->walk_state->instance)
            codegen_musttail_refuse(e, "the function is inlined");
        if (e->walk_state->cleanup_count)
            codegen_musttail_refuse(e, "an object to destroy after the call");
    }
    if (KIND(c, f->base) != cc::AST_TYPE_VOID)
        walk_scalar_check_t<Target>(e, n, f->base);
    uint32_t direct_sym = 0;
    if ((fx->op == cc::AST_NODE_CAST &&
         fx->aux == cc::AST_CAST_FUNCTION_DECAY &&
         N(fx->a)->op == cc::AST_NODE_VARIABLE) ||
        (fx->op == cc::AST_NODE_ADDRESS &&
         N(fx->a)->op == cc::AST_NODE_VARIABLE &&
         c->syms[codegen_symbol_canonical(c, N(fx->a)->a)].kind ==
             cc::AST_SYMBOL_FUNCTION)) {
        direct_sym = codegen_symbol_canonical(c, N(fx->a)->a);
    } else if (!musttail && fx->op == cc::AST_NODE_VARIABLE &&
               e->walk_state->constant_generations[fx->a] ==
                   e->walk_state->generation &&
               e->walk_state->constant_values[fx->a].kind ==
                   CODEGEN_VALUE_ADDRESS &&
               !e->walk_state->constant_values[fx->a].integer &&
               CODEGEN_REFERENCE_KIND(
                   e->walk_state->constant_values[fx->a].reference) ==
                   CODEGEN_REFERENCE_SYMBOL) {
        uint32_t cand = codegen_symbol_canonical(
            c, CODEGEN_REFERENCE_INDEX(
                   e->walk_state->constant_values[fx->a].reference));
        if (c->syms[cand].kind == cc::AST_SYMBOL_FUNCTION)
            direct_sym = cand;
    }
    if (direct_sym) {
        uint32_t s = direct_sym;

        if (musttail) {
            /* the call itself: nothing folded, inlined or replaced */
            codegen_reference_note(
                e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, s));
            ref = CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, s);
        } else if (c->syms[s].kind == cc::AST_SYMBOL_BUILTIN) {
            int kind = cc::builtin_library_kind(c->syms[s].val);
            int64_t bi = c->syms[s].val;

            if (kind == cc::CC_LIBRARY_KIND_CHECKED && x->c >= 3) {
                cc::Value ov, lv;
                bool oc = cc::eval(c, c->lists[x->b + x->c - 1], &ov) &&
                          ov.kind == cc::CC_VALUE_INTEGER;
                bool lc = x->c >= 4 &&
                          cc::eval(c, c->lists[x->b + x->c - 2], &lv) &&
                          lv.kind == cc::CC_VALUE_INTEGER;
                uint64_t selected;
                if (oc) {
                    selected = static_cast<uint64_t>(ov.i);
                } else {
                    selected = 0;
                }
                uint64_t selected_2;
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

            if (x->c == 2 && kind == cc::CC_LIBRARY_KIND_STRCMP) {
                /* two string literals: folded (the kernel's vruntime_cmp(a, "<", b)) */
                uint32_t sa = c->lists[x->b], sb = c->lists[x->b + 1];

                while (N(sa)->op == cc::AST_NODE_CAST)
                    sa = N(sa)->a;
                while (N(sb)->op == cc::AST_NODE_CAST)
                    sb = N(sb)->a;
                if (N(sa)->op == cc::AST_NODE_STRING &&
                    N(sb)->op == cc::AST_NODE_STRING &&
                    c->strs[N(sa)->a].esz == 1 && c->strs[N(sb)->a].esz == 1) {
                    int r3 = strcmp(c->strs[N(sa)->a].s, c->strs[N(sb)->a].s);

                    i128 selected_3;
                    if (r3 < 0) {
                        selected_3 = -1;
                    } else {
                        selected_3 = static_cast<i128>(r3 > 0);
                    }
                    return codegen_value_constant(selected_3);
                }
            }
            if (na == 3 && walk_memory_call_inline_t<Target>(e, n, kind, &mv))
                return mv;
            ref = CODEGEN_REFERENCE_MAKE(
                CODEGEN_REFERENCE_NAME,
                (uint32_t)bi); /* a library function by name */
        } else if (codegen_memory_function_kind(e, s, static_cast<int>(x->c)) &&
                   walk_memory_call_inline_t<Target>(
                       e, n,
                       codegen_memory_function_kind(e, s,
                                                    static_cast<int>(x->c)),
                       &mv)) {
            if (args != argbuf)
                free(args);
            return mv;
        } else if (!into && walk_call_can_inline_t<Target>(e, s, n)) {
            if (args != argbuf)
                free(args);
            return walk_call_inline_t<Target>(e, n, s);
        } else if (unlikely(codegen_symbol_attributes(c, s)->error_fn) &&
                   e->is_reachable) {
            /* a call to an error() function folding did not remove (__compiletime_assert_N,
			   __bad_copy_to): clang -O2 removed it with value ranges vcc lacks.  The kernel's
			   own -O0 fallback drops it (arm64's call.c does the same); elsewhere an error */
            if (!e->unit->options->vcc_kernel) {
                const common::vident *nm =
                    &common::intern_ents[c->syms[s].name];
                const attrs *at = codegen_symbol_attributes(c, s);

                const char *selected_4;
                if (at->errmsg) {
                    selected_4 = c->strs[at->errmsg - 1].s;
                } else {
                    selected_4 = "";
                }
                codegen_fatal_report(
                    e, N(x->a)->loc,
                    "call to '%.*s' declared with 'error' attribute: %s",
                    static_cast<int>(nm->len), nm->s, selected_4);
            }
            for (uint32_t i = 0; i < x->c;
                 i++) { /* (the arguments' side effects) */
                codegen_value v =
                    walk_value_emit_t<Target>(e, c->lists[x->b + i]);

                walk_value_free_t<Target>(e, &v);
            }
            return KIND(c, f->base) == cc::AST_TYPE_VOID
                       ? codegen_value_constant(0)
                       : codegen_value_constant(0);
        } else if (walk_fabs_call_t<Target>(e, n, s, &mv)) {
            if (args != argbuf)
                free(args);
            return mv;
        } else if (walk_library_call_shrink_t<Target>(e, n, s)) {
            int k = walk_library_call_shrink_t<Target>(e, n, s) - 1;
            uint32_t an = N(c->lists[x->b])->a; /* the float */
            walk_argument fa;
            codegen_value v;

            em_abi(e, 0);
            Target::op_classify(e, N(an)->ty, &fa, false);
            walk_argument_slot_store_t<Target>(
                e, &fa, N(an)->ty, walk_value_emit_t<Target>(e, an));
            e->has_calls = true;
            em_abi(e, 0);
            v = Target::op_call(e, CODEGEN_FIXED_REFERENCE(k), nullptr, &fa, 1,
                                false, nullptr,
                                codegen_type_primitive(cc::AST_TYPE_FLOAT));
            return walk_value_convert_t<Target>(
                e, v, codegen_type_primitive(cc::AST_TYPE_FLOAT),
                codegen_type_primitive(cc::AST_TYPE_DOUBLE));
        } else if (CODEGEN_IS_WIN64(c) && x->c == 1 && !c->syms[s].body &&
                   c->syms[s].sc != cc::AST_STORAGE_STATIC &&
                   CODEGEN_IDENTIFIER_IS(c->syms[s].name, "alloca")) {
            /* a declared alloca is clang's library builtin; MinGW has no such function */
            if (args != argbuf)
                free(args);
            return walk_alloca_t<Target>(e, c->lists[x->b]);
        } else {
            codegen_reference_note(
                e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, s));
            ref = CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, s);
        }
    }
    for (uint32_t i = 0; i < na; i++) {
        uint32_t an = c->lists[x->b + i];
        cc::ast_qualified_type at = N(an)->ty;

        walk_scalar_check_t<Target>(e, an, at);
        em_abi(e, ft);
        Target::op_classify(e, at, &args[i],
                            (f->flags & cc::AST_TYPE_FLAG_VARIADIC) &&
                                i >= f->n);
        walk_argument_slot_store_t<Target>(e, &args[i], at,
                                           walk_value_emit_t<Target>(e, an));
    }
    if (rec_) {
        em_abi(e, ft);
        Target::op_classify(e, f->base, &r, false);
        r.slot = walk_slot_temporary_t<Target>(
            e, (r.size + 7) & ~static_cast<uint64_t>(7) ?: 8, r.align);
        r.destination = into;
    }
    if (!ref) {
        fn = walk_value_emit_t<Target>(e, x->a);
        walk_value_to_register_t<Target>(e, &fn);
    }
    e->has_calls = true;
    em_abi(e, ft);
    {
        if (musttail)
            e->current_location = x->loc;
        e->musttail = musttail;
        e->sibling = false;
        if (!musttail && em_tail_site(e, n) && !e->walk_state->inline_call &&
            !e->walk_state->instance && !e->walk_state->cleanup_count &&
            !e->walk_state->eh_fn)
            e->sibling =
                !ref ||
                (CODEGEN_REFERENCE_KIND(ref) == CODEGEN_REFERENCE_SYMBOL &&
                 em_tail_target_ok(e, CODEGEN_REFERENCE_INDEX(ref)));
        codegen_value *selected_5;
        if (ref) {
            selected_5 = nullptr;
        } else {
            selected_5 = &fn;
        }
        walk_argument *selected_6;
        if (rec_) {
            selected_6 = &r;
        } else {
            selected_6 = nullptr;
        }
        codegen_value v =
            Target::op_call(e, ref, selected_5, args, static_cast<int>(na), var,
                            selected_6, f->base);
        /* a noreturn callee: what follows is dead until a label, not
           generated (as the direct emitter and clang, which then neither
           reference nor emit what only that code calls) */
        if (Target::is_vir && direct_sym &&
            (c->syms[direct_sym].flags & cc::AST_SYMBOL_FLAG_NORETURN))
            e->is_reachable = false;
        codegen_lvalue l = {
            .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = r.slot};

        if (args != argbuf)
            free(args);
        if (!rec_)
            return v;
        return walk_value_from_register_t<Target>(Target::op_laddr(
            e, &l)); /* a record result: its object's address */
    }
}

/* ({ ...; expr; }): the statements, then the last one's value */
template <class Target>
static codegen_value walk_statement_expression_emit_t(codegen_context *e,
                                                      uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *b = N(N(n)->a);

    int cmark = e->walk_state->cleanup_count;
    codegen_value v = codegen_value_constant(0);
    /* (as an inlined call's body: walk_call_inline) */
    bool condition_jumped = e->walk_state->condition_jumped;

    for (uint32_t i = 0; i + 1 < b->c; i++)
        walk_statement_emit_t<Target>(e, c->lists[b->b + i]);
    e->walk_state->condition_jumped = condition_jumped;
    if (b->c) {
        uint32_t last = c->lists[b->b + b->c - 1];

        if (N(last)->op == cc::AST_NODE_EXPRESSION && N(last)->a)
            v = walk_value_emit_t<Target>(e, N(last)->a);
        else {
            walk_statement_emit_t<Target>(e, last);
            e->walk_state->condition_jumped = condition_jumped;
        }
    }
    if (e->walk_state->cleanup_count > cmark) {
        /* (a register value survives the calls: they save the live temporaries) */
        if (v.kind == CODEGEN_VALUE_REGISTER ||
            v.kind == CODEGEN_VALUE_CONSTANT)
            walk_cleanups_run_t<Target>(e, cmark);
        else
            walk_unsupported_fail(
                e, n, "a statement expression's value with cleanups");
        e->walk_state->cleanup_count = cmark;
    }
    return v;
}

/* ---------------- builtins ---------------- */

/* n is a constant once the bound constants are known (no loads, calls or side effects) */
template <class Target>
bool walk_expression_is_constant_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    codegen_value k;

    if (!codegen_type_is_integer(c, x->ty))
        return false;

    switch (x->op) {
    case cc::AST_NODE_NUMBER:
    case cc::AST_NODE_BITINT_NUMBER:
        return true;
    case cc::AST_NODE_BUILTIN:
        return x->aux == cc::CC_BUILTIN_CONSTANT_P;
    case cc::AST_NODE_VARIABLE:
        return c->syms[x->a].kind == cc::AST_SYMBOL_ENUMERATOR ||
               walk_symbol_constant_get_t<Target>(e, x->a, &k);
    case cc::AST_NODE_CAST:
        return x->aux != cc::AST_CAST_ARRAY_DECAY &&
               x->aux != cc::AST_CAST_FUNCTION_DECAY &&
               x->aux != cc::AST_CAST_VECTOR_ADDRESS &&
               walk_expression_is_constant_t<Target>(e, x->a);
    case cc::AST_NODE_UNARY:
        return walk_expression_is_constant_t<Target>(e, x->a);
    case cc::AST_NODE_BINARY:
        return walk_expression_is_constant_t<Target>(e, x->a) &&
               walk_expression_is_constant_t<Target>(e, x->b);
    case cc::AST_NODE_CONDITIONAL:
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
static int walk_valist_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;

    /* System V's va_list is an array (a parameter's decays to a pointer to it); the Microsoft one
	   is a char * variable, so its address */
    if (CODEGEN_IS_X64(c) && codegen_type_is_pointer(c, N(n)->ty) &&
        !cc::valist_is_ms(c, N(n)->ty)) {
        codegen_value v = walk_value_emit_t<Target>(e, n);

        return walk_value_to_register_t<Target>(e, &v);
    }
    {
        codegen_lvalue l = walk_lvalue_emit_t<Target>(e, n);

        return Target::op_laddr(e, &l);
    }
}

/* a new temporary holding r's value */
template <class Target>
static int walk_register_duplicate_t(codegen_context *e, int r)
{
    int k = Target::op_treg(e);

    Target::op_mov(e, k, r);
    return k;
}

/*
 * __atomic_* and __sync_* (frontend/c/builtin.c normalized them: the memory orders
 * are the last arguments, evaluated and then ignored, every access is
 * sequentially consistent).  Values travel as integers of the object's size
 * (the generic forms through their pointers); and/or/xor and the op_fetch
 * forms other than add/sub are a compare-and-swap loop.
 */
template <class Target>
static codegen_value walk_atomic_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    const uint32_t *arg = &c->lists[x->b];
    int id = x->aux,
        nmo = id == cc::CC_BUILTIN_ATOMIC_CMPXCHG_N ||
                      id == cc::CC_BUILTIN_ATOMIC_CMPXCHG
                  ? 2
                  : 1,
        nargs = static_cast<int>(x->c);
    cc::ast_qualified_type t =
        AST_QUALIFIED_TYPE_UNQUALIFIED(T(c, N(arg[0])->ty)->base);
    int sz = static_cast<int>(codegen_type_size(c, t)), rp, r1 = -1, r2 = -1,
        r = -1;
    bool sg = codegen_type_is_integer(c, t) && !codegen_type_is_pointer(c, t) &&
              codegen_type_is_signed(c, t),
         byptr = id >= cc::CC_BUILTIN_ATOMIC_LOAD &&
                 id <= cc::CC_BUILTIN_ATOMIC_CMPXCHG;
    codegen_value p, v;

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
        codegen_lvalue l = {.kind = CODEGEN_LVALUE_REGISTER, .align = 1};
        int k;

        if (id == cc::CC_BUILTIN_ATOMIC_STORE ||
            id == cc::CC_BUILTIN_ATOMIC_EXCHANGE) {
            l.register_number = static_cast<uint8_t>(r1);
            k = Target::op_treg(e);
            Target::op_load(e, k, &l, sz, false);
            Target::op_tfree(e, r1);
            r1 = k;
        }
        if (id == cc::CC_BUILTIN_ATOMIC_CMPXCHG) {
            l.register_number = static_cast<uint8_t>(r2);
            k = Target::op_treg(e);
            Target::op_load(e, k, &l, sz, false);
            Target::op_tfree(e, r2);
            r2 = k;
        }
    }
    switch (id) {
    case cc::CC_BUILTIN_ATOMIC_LOAD_N:
    case cc::CC_BUILTIN_ATOMIC_LOAD:
        r = Target::op_atomic(e, WALK_ATOMIC_LOAD, sz, rp, -1, -1);
        if (id == cc::CC_BUILTIN_ATOMIC_LOAD) {
            codegen_lvalue d = {.kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = static_cast<uint8_t>(r1),
                                .align = 1};

            Target::op_store(e, r, &d, sz);
            Target::op_tfree(e, r);
            Target::op_tfree(e, r1);
            r = -1;
        }
        break;
    case cc::CC_BUILTIN_ATOMIC_STORE_N:
    case cc::CC_BUILTIN_ATOMIC_STORE:
        Target::op_atomic(e, WALK_ATOMIC_STORE, sz, rp, r1, -1);
        Target::op_tfree(e, r1);
        break;
    case cc::CC_BUILTIN_ATOMIC_EXCHANGE_N:
    case cc::CC_BUILTIN_ATOMIC_EXCHANGE:
        r = Target::op_atomic(e, WALK_ATOMIC_EXCHANGE, sz, rp, r1, -1);
        Target::op_tfree(e, r1);
        if (id == cc::CC_BUILTIN_ATOMIC_EXCHANGE) {
            codegen_lvalue d = {.kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = static_cast<uint8_t>(r2),
                                .align = 1};

            Target::op_store(e, r, &d, sz);
            Target::op_tfree(e, r);
            Target::op_tfree(e, r2);
            r = -1;
        }
        break;
    case cc::CC_BUILTIN_ATOMIC_CMPXCHG_N:
    case cc::CC_BUILTIN_ATOMIC_CMPXCHG: {
        /* ok = CAS(p, *expected, desired) == *expected; if !ok, *expected = what p held */
        codegen_lvalue le = {.kind = CODEGEN_LVALUE_REGISTER,
                             .register_number = static_cast<uint8_t>(r1),
                             .align = 1};
        int ex = Target::op_treg(e), old;
        uint32_t done = walk_label_new_t<Target>(e);
        codegen_value ok;

        Target::op_load(e, ex, &le, sz, false);
        old =
            Target::op_atomic(e, WALK_ATOMIC_COMPARE_EXCHANGE, sz, rp, r2, ex);
        ok = Target::op_cmp(e, lex::LEX_TOKEN_EQUAL_EQUAL, 8, false,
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
    case cc::CC_BUILTIN_SYNC_VAL_CAS:
    case cc::CC_BUILTIN_SYNC_BOOL_CAS: {
        int ex = walk_register_duplicate_t<Target>(e, r1);

        Target::op_ext(e, ex, sz, false);
        r = Target::op_atomic(e, WALK_ATOMIC_COMPARE_EXCHANGE, sz, rp, r2, ex);
        Target::op_tfree(e, r1);
        Target::op_tfree(e, r2);
        if (id == cc::CC_BUILTIN_SYNC_BOOL_CAS) {
            r = Target::op_cmp(e, lex::LEX_TOKEN_EQUAL_EQUAL, 8, false,
                               walk_value_from_register_t<Target>(r),
                               walk_value_from_register_t<Target>(ex))
                    .register_number;
            sg = false;
        } else {
            Target::op_tfree(e, ex);
        }
        break;
    }
    case cc::CC_BUILTIN_ATOMIC_FETCH_ADD:
    case cc::CC_BUILTIN_ATOMIC_FETCH_SUB:
    case cc::CC_BUILTIN_ATOMIC_ADD_FETCH:
    case cc::CC_BUILTIN_ATOMIC_SUB_FETCH: {
        bool sub = id == cc::CC_BUILTIN_ATOMIC_FETCH_SUB ||
                   id == cc::CC_BUILTIN_ATOMIC_SUB_FETCH;
        int a;
        if (sub) {
            a = static_cast<int>(
                Target::op_un(e, lex::LEX_TOKEN_MINUS, 8,
                              walk_value_from_register_t<Target>(
                                  walk_register_duplicate_t<Target>(e, r1)))
                    .register_number);
        } else {
            a = r1;
        }

        r = Target::op_atomic(e, WALK_ATOMIC_ADD, sz, rp, a, -1);
        if (sub)
            Target::op_tfree(e, a);
        if (id == cc::CC_BUILTIN_ATOMIC_ADD_FETCH ||
            id == cc::CC_BUILTIN_ATOMIC_SUB_FETCH)
            r = Target::op_bin(e,
                               sub ? lex::LEX_TOKEN_MINUS : lex::LEX_TOKEN_PLUS,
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
        int base;
        if (id >= cc::CC_BUILTIN_ATOMIC_ADD_FETCH) {
            base = id - cc::CC_BUILTIN_ATOMIC_ADD_FETCH;
        } else {
            base = id - cc::CC_BUILTIN_ATOMIC_FETCH_ADD;
        }
        static const int bop[] = {lex::LEX_TOKEN_PLUS, lex::LEX_TOKEN_MINUS,
                                  lex::LEX_TOKEN_AMPERSAND, lex::LEX_TOKEN_PIPE,
                                  lex::LEX_TOKEN_CARET};
        uint32_t top = walk_label_new_t<Target>(e),
                 done = walk_label_new_t<Target>(e);
        int old = Target::op_atomic(e, WALK_ATOMIC_LOAD, sz, rp, -1, -1), nw,
            got;

        walk_label_place_t<Target>(e, top);
        if (base < 5) {
            nw = Target::op_bin(e, bop[base], 8, false,
                                walk_value_from_register_t<Target>(
                                    walk_register_duplicate_t<Target>(e, old)),
                                walk_value_from_register_t<Target>(
                                    walk_register_duplicate_t<Target>(e, r1)))
                     .register_number;
        } else if (base == 5) { /* nand: ~(old & v) */
            nw = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false,
                                walk_value_from_register_t<Target>(
                                    walk_register_duplicate_t<Target>(e, old)),
                                walk_value_from_register_t<Target>(
                                    walk_register_duplicate_t<Target>(e, r1)))
                     .register_number;
            nw = Target::op_un(e, lex::LEX_TOKEN_TILDE, 8,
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
            Target::op_cmpbr(e,
                             base == 6 ? lex::LEX_TOKEN_GREATER_EQUAL
                                       : lex::LEX_TOKEN_LESS_EQUAL,
                             sz > 4 ? 8 : 4, sg,
                             walk_value_from_register_t<Target>(a),
                             walk_value_from_register_t<Target>(b), keep);
            Target::op_mov(e, nw, r1);
            walk_label_place_t<Target>(e, keep);
        }
        got =
            Target::op_atomic(e, WALK_ATOMIC_COMPARE_EXCHANGE, sz, rp, nw, old);
        Target::op_cmpbr(e, lex::LEX_TOKEN_EQUAL_EQUAL, 8, false,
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
        if (id >= cc::CC_BUILTIN_ATOMIC_ADD_FETCH) {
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
static codegen_value walk_float_park_t(codegen_context *e, codegen_value v,
                                       cc::ast_qualified_type t, int64_t sl)
{
    codegen_lvalue l = {
        .kind = CODEGEN_LVALUE_FRAME, .align = 16, .offset = sl};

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
static codegen_value walk_float_pattern_t(codegen_context *e,
                                          cc::ast_qualified_type t, int64_t sl,
                                          int *eb)
{
    cc::Context *c = e->compile_context;
    codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                        .align = 16,
                        .offset = sl},
                   h = l;
    int k = KIND(c, t), r = Target::op_treg(e);
    cc::ast_qualified_type u = e->compile_context->t_size;

    h.offset += 8;
    if (k == cc::AST_TYPE_FLOAT16 || k == cc::AST_TYPE_BFLOAT16) {
        Target::op_load(e, r, &l, 2, false);
        if (k == cc::AST_TYPE_BFLOAT16) {
            *eb = 8;
        } else {
            *eb = 5;
        }
        return walk_arithmetic_emit_t<Target>(
            e, lex::LEX_TOKEN_LESS_LESS, u,
            walk_value_from_register_t<Target>(r), codegen_value_constant(49));
    }
    if (k == cc::AST_TYPE_FLOAT || k == cc::AST_TYPE_DOUBLE) {
        int selected;
        if (k == cc::AST_TYPE_FLOAT) {
            selected = 4;
        } else {
            selected = 8;
        }
        Target::op_load(e, r, &l, selected, false);
        if (k == cc::AST_TYPE_FLOAT) {
            *eb = 8;
        } else {
            *eb = 11;
        }
        return walk_arithmetic_emit_t<Target>(
            e, lex::LEX_TOKEN_LESS_LESS, u,
            walk_value_from_register_t<Target>(r),
            codegen_value_constant(k == cc::AST_TYPE_FLOAT ? 33 : 1));
    }
    {
        int m = Target::op_treg(e);
        codegen_value s;

        *eb = 15;
        Target::op_load(e, m, &l, 8, false);
        if (k == cc::AST_TYPE_LONG_DOUBLE &&
            !walk_type_is_quad_t<Target>(c, t)) { /* x87 */
            Target::op_load(e, r, &h, 2, false);
            s = walk_arithmetic_emit_t<Target>(
                e, lex::LEX_TOKEN_LESS_LESS, u,
                walk_value_from_register_t<Target>(m),
                codegen_value_constant(1));
            s = Target::op_cmp(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, 8, false, s,
                               codegen_value_constant(0));
            return walk_arithmetic_emit_t<Target>(
                e, lex::LEX_TOKEN_PIPE, u,
                walk_arithmetic_emit_t<Target>(
                    e, lex::LEX_TOKEN_LESS_LESS, u,
                    walk_value_from_register_t<Target>(r),
                    codegen_value_constant(49)),
                s);
        }
        Target::op_load(e, r, &h, 8, false);
        s = Target::op_cmp(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, 8, false,
                           walk_value_from_register_t<Target>(m),
                           codegen_value_constant(0));
        return walk_arithmetic_emit_t<Target>(
            e, lex::LEX_TOKEN_PIPE, u,
            walk_arithmetic_emit_t<Target>(
                e, lex::LEX_TOKEN_LESS_LESS, u,
                walk_value_from_register_t<Target>(r),
                codegen_value_constant(1)),
            s);
    }
}

/* one class test of the parked float: 0 or 1 */
template <class Target>
static codegen_value walk_float_class_test_t(codegen_context *e, int bi,
                                             cc::ast_qualified_type t,
                                             int64_t sl)
{
    int eb;
    codegen_value p = walk_float_pattern_t<Target>(e, t, sl, &eb);
    uint64_t top =
        ~0ull << (64 - eb); /* the exponent all ones, a zero mantissa */

    if (bi == cc::CC_BUILTIN_ISNORMAL) {
        /* exponent - 1 below all ones - 1: neither zero/subnormal nor inf/NaN */
        p = walk_arithmetic_emit_t<Target>(e, lex::LEX_TOKEN_GREATER_GREATER,
                                           e->compile_context->t_size, p,
                                           codegen_value_constant(64 - eb));
        p = walk_arithmetic_emit_t<Target>(e, lex::LEX_TOKEN_MINUS,
                                           e->compile_context->t_size, p,
                                           codegen_value_constant(1));
        return Target::op_cmp(
            e, lex::LEX_TOKEN_LESS, 8, false, p,
            codegen_value_constant(static_cast<i128>((1ull << eb) - 2)));
    }
    if (bi == 0) /* zero */
        return Target::op_cmp(e, lex::LEX_TOKEN_EQUAL_EQUAL, 8, false, p,
                              codegen_value_constant(0));
    return Target::op_cmp(
        e,
        bi == cc::CC_BUILTIN_ISNAN   ? lex::LEX_TOKEN_GREATER
        : bi == cc::CC_BUILTIN_ISINF ? lex::LEX_TOKEN_EQUAL_EQUAL
                                     : lex::LEX_TOKEN_LESS,
        8, false, p, codegen_value_constant(static_cast<i128>(top)));
}

/* isnan, isinf, isfinite, isnormal, isinf_sign, fpclassify on a value */
template <class Target>
static codegen_value walk_float_class_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    const uint32_t *arg = &c->lists[x->b];
    uint32_t vn;
    if (x->aux == cc::CC_BUILTIN_FPCLASSIFY) {
        vn = arg[5];
    } else {
        vn = arg[0];
    }
    cc::ast_qualified_type t = N(vn)->ty;
    int64_t sl = walk_slot_temporary_t<Target>(e, 16, 16);
    codegen_value v;

    if (!codegen_type_is_float(c, t))
        walk_unsupported_fail(e, n,
                              "a floating-point class builtin on an integer");
    if (x->aux == cc::CC_BUILTIN_FPCLASSIFY) {
        /* fpclassify(nan, inf, normal, subnormal, zero, x): the five values evaluated first */
        int64_t rs = walk_slot_temporary_t<Target>(e, 4 * 5, 4);
        static const int test[4] = {cc::CC_BUILTIN_ISNAN, cc::CC_BUILTIN_ISINF,
                                    cc::CC_BUILTIN_ISNORMAL, 0};
        static const int which[4] = {0, 1, 2, 4};
        uint32_t done = walk_label_new_t<Target>(e);
        codegen_lvalue out = {
            .kind = CODEGEN_LVALUE_FRAME, .align = 4, .offset = rs};

        for (int k = 0; k < 5; k++) {
            codegen_lvalue d = {
                .kind = CODEGEN_LVALUE_FRAME, .align = 4, .offset = rs + 4 * k};
            codegen_value a = walk_value_convert_t<Target>(
                e, walk_value_emit_t<Target>(e, arg[k]), N(arg[k])->ty,
                codegen_type_primitive(cc::AST_TYPE_INT));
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
            codegen_lvalue s = {.kind = CODEGEN_LVALUE_FRAME,
                                .align = 4,
                                .offset = rs + 4 * which[k]},
                           d = out;
            int r;

            d.offset = rs + 12;
            Target::op_brz(e,
                           walk_float_class_test_t<Target>(e, test[k], t, sl),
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
    if (x->aux == cc::CC_BUILTIN_ISINF_SIGN) {
        /* isinf(x) ? (signbit(x) ? -1 : 1) : 0 */
        codegen_lvalue l = {
            .kind = CODEGEN_LVALUE_FRAME, .align = 16, .offset = sl};
        int k = KIND(c, t), r;
        codegen_value inf = walk_float_class_test_t<Target>(
                          e, cc::CC_BUILTIN_ISINF, t, sl),
                      sg;

        if (k == cc::AST_TYPE_FLOAT16 || k == cc::AST_TYPE_BFLOAT16) {
            l.offset += 1;
        } else if (k == cc::AST_TYPE_FLOAT) {
            l.offset += 3;
        } else if (k == cc::AST_TYPE_DOUBLE) {
            l.offset += 7;
        } else if (walk_type_is_quad_t<Target>(c, t)) {
            l.offset += 15;
        } else {
            l.offset += 9;
        }
        r = Target::op_treg(e);
        Target::op_load(e, r, &l, 1, false);
        sg = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 4, false,
                            walk_value_from_register_t<Target>(r),
                            codegen_value_constant(7));
        sg = Target::op_bin(e, lex::LEX_TOKEN_STAR, 4, false, sg,
                            codegen_value_constant(-2));
        sg = Target::op_bin(e, lex::LEX_TOKEN_PLUS, 4, false, sg,
                            codegen_value_constant(1)); /* 1 or -1 */
        return Target::op_bin(e, lex::LEX_TOKEN_STAR, 4, false, sg, inf);
    }
    return walk_float_class_test_t<Target>(e, x->aux, t, sl);
}

template <class Target>
static codegen_value walk_float_constant_t(codegen_context *e,
                                           cc::ast_qualified_type t, double d,
                                           u128 q)
{
    cc::Context *c = e->compile_context;

    if (walk_type_is_in_memory_t<Target>(e, t)) {
        /* a long double constant: its bytes stored to a new object */
        uint8_t b[10];
        uint64_t lo, hi;
        codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = 16,
                            .offset = walk_slot_temporary_t<Target>(e, 16, 16)},
                       h;
        codegen_value v;
        int r;

        if (walk_type_is_quad_t<Target>(c, t)) {
            lo = static_cast<uint64_t>(q), hi = static_cast<uint64_t>(q >> 64);
        } else {
            common::softfloat_to_x87(q, b);
            memcpy(&lo, b, 8);
            hi = static_cast<uint64_t>(b[8]) | static_cast<uint64_t>(b[9]) << 8;
        }
        v = codegen_value_constant(static_cast<i128>(static_cast<int64_t>(lo)));
        r = Target::op_toreg(e, &v);
        Target::op_store(e, r, &l, 8);
        Target::op_tfree(e, r);
        v = codegen_value_constant(static_cast<i128>(hi));
        r = Target::op_toreg(e, &v);
        h = l;
        h.offset += 8;
        Target::op_store(e, r, &h, 8);
        Target::op_tfree(e, r);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &l));
    }
    {
        float f = static_cast<float>(d);
        uint64_t bits = 0;
        if (common::softfloat_is_nan(q)) {
            int sz = walk_type_size_t<Target>(c, t);
            return Target::op_fconst(e,
                                     common::softfloat_nan_storage(
                                         q,
                                         KIND(c, t) == cc::AST_TYPE_BFLOAT16 ? 7
                                         : sz == 2 ? 10
                                         : sz == 4 ? 23
                                                   : 52,
                                         KIND(c, t) == cc::AST_TYPE_BFLOAT16 ? 8
                                         : sz == 2                           ? 5
                                         : sz == 4 ? 8
                                                   : 11),
                                     sz);
        }

        if (KIND(c, t) == cc::AST_TYPE_BFLOAT16)
            return Target::op_fconst(
                e,
                common::softfloat_to_bfloat16(common::softfloat_of_double(d)),
                2);
        if (KIND(c, t) == cc::AST_TYPE_FLOAT16)
            return Target::op_fconst(
                e, common::softfloat_to_half(common::softfloat_of_double(d)),
                2);
        if (KIND(c, t) == cc::AST_TYPE_FLOAT)
            memcpy(&bits, &f, 4);
        else
            memcpy(&bits, &d, 8);
        return Target::op_fconst(e, bits,
                                 KIND(c, t) == cc::AST_TYPE_FLOAT ? 4 : 8);
    }
}

/* Wide overflow arithmetic uses an exact 256-bit two's-complement value.
 * Base-2^32 limbs keep every multiply/add/carry inside an unsigned 64-bit
 * operation, including unsigned 128-bit multiplication and mixed signs. */
template <class Target>
static codegen_value walk_overflow_limb_load_t(codegen_context *e, int64_t slot,
                                               int limb)
{
    codegen_lvalue l = {
        .kind = CODEGEN_LVALUE_FRAME, .align = 4, .offset = slot + limb * 4};
    int r = Target::op_treg(e);
    Target::op_load(e, r, &l, 4, false);
    return walk_value_from_register_t<Target>(r);
}

template <class Target>
static void walk_overflow_limb_store_t(codegen_context *e, int64_t slot,
                                       int limb, codegen_value v)
{
    codegen_lvalue l = {
        .kind = CODEGEN_LVALUE_FRAME, .align = 4, .offset = slot + limb * 4};
    int r = walk_value_to_register_t<Target>(e, &v);
    Target::op_store(e, r, &l, 4);
    Target::op_tfree(e, r);
}

template <class Target>
static int64_t walk_overflow_extend_t(codegen_context *e, codegen_value v,
                                      cc::ast_qualified_type t)
{
    int64_t slot = walk_slot_temporary_t<Target>(e, 32, 16);
    codegen_lvalue lo = {
        .kind = CODEGEN_LVALUE_FRAME, .align = 16, .offset = slot};
    codegen_value wide = walk_value_convert_t<Target>(
        e, v, t, codegen_type_primitive(cc::AST_TYPE_INT128));
    wide = walk_lvalue_store_memory_t<Target>(
        e, &lo, codegen_type_primitive(cc::AST_TYPE_INT128), wide);
    walk_value_free_t<Target>(e, &wide);
    for (int i = 4; i < 8; i++) {
        codegen_value sign =
            walk_type_is_signed_t<Target>(e->compile_context, t)
                ? Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 4, true,
                                 walk_overflow_limb_load_t<Target>(e, slot, 3),
                                 codegen_value_constant(31))
                : codegen_value_constant(0);
        walk_overflow_limb_store_t<Target>(e, slot, i, sign);
    }
    return slot;
}

template <class Target>
static codegen_value walk_overflow_wide_emit_t(codegen_context *e,
                                               const uint32_t *arg, int op)
{
    cc::Context *c = e->compile_context;
    cc::ast_qualified_type ta = N(arg[0])->ty, tb = N(arg[1])->ty,
                           tr = T(c, N(arg[2])->ty)->base;
    int64_t as = walk_overflow_extend_t<Target>(
        e, walk_value_emit_t<Target>(e, arg[0]), ta);
    int64_t bs = walk_overflow_extend_t<Target>(
        e, walk_value_emit_t<Target>(e, arg[1]), tb);
    int64_t rs = walk_slot_temporary_t<Target>(e, 32, 16),
            carry = walk_slot_temporary_t<Target>(e, 4, 4);
    codegen_lvalue dst = walk_lvalue_from_value_t<Target>(
        e, walk_value_emit_t<Target>(e, arg[2]), tr);
    for (int i = 0; i < 8; i++)
        walk_overflow_limb_store_t<Target>(e, rs, i, codegen_value_constant(0));
    if (op == lex::LEX_TOKEN_STAR) {
        for (int i = 0; i < 8; i++) {
            walk_overflow_limb_store_t<Target>(e, carry, 0,
                                               codegen_value_constant(0));
            for (int j = 0; j < 8 - i; j++) {
                codegen_value v =
                    Target::op_bin(e, lex::LEX_TOKEN_STAR, 8, false,
                                   walk_overflow_limb_load_t<Target>(e, as, i),
                                   walk_overflow_limb_load_t<Target>(e, bs, j));
                v = Target::op_bin(
                    e, lex::LEX_TOKEN_PLUS, 8, false, v,
                    walk_overflow_limb_load_t<Target>(e, rs, i + j));
                v = Target::op_bin(
                    e, lex::LEX_TOKEN_PLUS, 8, false, v,
                    walk_overflow_limb_load_t<Target>(e, carry, 0));
                int r = walk_value_to_register_t<Target>(e, &v);
                walk_overflow_limb_store_t<Target>(
                    e, rs, i + j,
                    walk_value_from_register_t<Target>(
                        walk_register_duplicate_t<Target>(e, r)));
                walk_overflow_limb_store_t<Target>(
                    e, carry, 0,
                    Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false,
                                   v, codegen_value_constant(32)));
            }
        }
    } else {
        walk_overflow_limb_store_t<Target>(
            e, carry, 0, codegen_value_constant(op == lex::LEX_TOKEN_MINUS));
        for (int i = 0; i < 8; i++) {
            codegen_value b = walk_overflow_limb_load_t<Target>(e, bs, i);
            if (op == lex::LEX_TOKEN_MINUS)
                b = Target::op_bin(e, lex::LEX_TOKEN_CARET, 8, false, b,
                                   codegen_value_constant(0xffffffffu));
            codegen_value v =
                Target::op_bin(e, lex::LEX_TOKEN_PLUS, 8, false,
                               walk_overflow_limb_load_t<Target>(e, as, i), b);
            v = Target::op_bin(e, lex::LEX_TOKEN_PLUS, 8, false, v,
                               walk_overflow_limb_load_t<Target>(e, carry, 0));
            int r = walk_value_to_register_t<Target>(e, &v);
            walk_overflow_limb_store_t<Target>(
                e, rs, i,
                walk_value_from_register_t<Target>(
                    walk_register_duplicate_t<Target>(e, r)));
            walk_overflow_limb_store_t<Target>(
                e, carry, 0,
                Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, v,
                               codegen_value_constant(32)));
        }
    }
    codegen_lvalue result = {
        .kind = CODEGEN_LVALUE_FRAME, .align = 16, .offset = rs};
    codegen_value v = walk_value_convert_t<Target>(
        e, walk_value_from_register_t<Target>(Target::op_laddr(e, &result)),
        codegen_type_primitive(cc::AST_TYPE_INT128), tr);
    if (codegen_type_is_bitint(c, tr)) {
        unsigned bits = T(c, tr)->n;
        if (bits > 64 && bits < 128)
            v = Target::op_wbitint(e, v, bits,
                                   walk_type_is_signed_t<Target>(c, tr));
        else if (bits < 64) {
            v = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, v,
                               codegen_value_constant(64 - bits));
            v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8,
                               walk_type_is_signed_t<Target>(c, tr), v,
                               codegen_value_constant(64 - bits));
        }
    }
    /* Compare the exact value with the destination conversion, sign-extended
	 * according to its own type.  Snapshot it before writing an aliased output. */
    int64_t back = walk_overflow_extend_t<Target>(e, v, tr);
    codegen_lvalue converted = {
        .kind = CODEGEN_LVALUE_FRAME, .align = 16, .offset = back};
    v = walk_value_convert_t<Target>(
        e, walk_value_from_register_t<Target>(Target::op_laddr(e, &converted)),
        codegen_type_primitive(cc::AST_TYPE_INT128), tr);
    if (walk_type_size_t<Target>(c, tr) > 8) {
        v = walk_lvalue_store_memory_t<Target>(e, &dst, tr, v);
        walk_value_free_t<Target>(e, &v);
    } else {
        int r = walk_value_to_register_t<Target>(e, &v);
        Target::op_store(e, r, &dst, walk_type_size_t<Target>(c, tr));
        Target::op_tfree(e, r);
        walk_lvalue_free_t<Target>(e, &dst);
    }
    codegen_value different = codegen_value_constant(0);
    for (int i = 0; i < 8; i++) {
        codegen_value d =
            Target::op_bin(e, lex::LEX_TOKEN_CARET, 4, false,
                           walk_overflow_limb_load_t<Target>(e, rs, i),
                           walk_overflow_limb_load_t<Target>(e, back, i));
        different =
            Target::op_bin(e, lex::LEX_TOKEN_PIPE, 4, false, different, d);
    }
    return Target::op_cmp(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, 4, false,
                          different, codegen_value_constant(0));
}

/* The same non-emitting constant_p policy serves values and control proofs. */
template <class Target>
static int walk_builtin_constant_p_t(codegen_context *e, uint32_t arg)
{
    cc::Context *c = e->compile_context;
    cc::Value cv;

    if (cc::eval(c, arg, &cv) &&
        (cv.kind == cc::CC_VALUE_INTEGER || cv.kind == cc::CC_VALUE_FLOAT ||
         (cv.kind == cc::CC_VALUE_ADDRESS && cv.str && cv.i == 0 && !cv.sym &&
          !cv.label)))
        return 1;
    if (codegen_expression_has_side_effects(c, arg))
        return 0;
    {
        /* a local whose initializer generated to a constant (float a = move(1)), through conversions */
        uint32_t r = arg;

        while (N(r)->op == cc::AST_NODE_CAST &&
               N(r)->aux != cc::AST_CAST_ARRAY_DECAY &&
               N(r)->aux != cc::AST_CAST_FUNCTION_DECAY &&
               N(r)->aux != cc::AST_CAST_VECTOR_ADDRESS)
            r = N(r)->a;
        if (N(r)->op == cc::AST_NODE_VARIABLE &&
            e->walk_state->constant_p_generations[N(r)->a] ==
                e->walk_state->generation &&
            e->walk_state->generation)
            return 1;
    }
    return walk_expression_is_constant_t<Target>(e, arg);
}

template <class Target>
static codegen_value walk_builtin_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    const uint32_t *arg = &c->lists[x->b];
    char b[64];

    switch (x->aux) {
    case cc::CC_BUILTIN_X86_INSTRUCTION:
    case cc::CC_BUILTIN_X86_STENCIL:
        return Target::op_x86_instruction(e, n);
    case cc::CC_BUILTIN_X86_PCMPSTR:
    case cc::CC_BUILTIN_X86_BLENDVB:
    case cc::CC_BUILTIN_X86_CRC32:
        return Target::op_pcmpstr(e, n);
    case cc::CC_BUILTIN_FAST_SQRT:
        return Target::op_fsqrt(e, x->ty, walk_value_emit_t<Target>(e, arg[0]));
    case cc::CC_BUILTIN_FAST_ROOT4:
        return Target::op_root4(e, walk_value_emit_t<Target>(e, arg[0]));
    case cc::CC_BUILTIN_CONSTANT_P:
        return codegen_value_constant(
            walk_builtin_constant_p_t<Target>(e, arg[0]));
    case cc::CC_BUILTIN_EH_RETURN_DATA_REGNO:
    case cc::CC_BUILTIN_EXPECT:
    case cc::CC_BUILTIN_EXPECT_PROB:
    case cc::CC_BUILTIN_ASSUME_ALIGNED:
    case cc::CC_BUILTIN_EXTRACT_RETURN_ADDRESS: {
        /* the value of the first argument; the others are evaluated first */
        codegen_value v;

        for (uint32_t i = 1; i < x->c; i++) {
            v = walk_value_emit_t<Target>(e, arg[i]);
            walk_value_free_t<Target>(e, &v);
        }
        return walk_value_emit_t<Target>(e, arg[0]);
    }
    case cc::CC_BUILTIN_ASSUME_SEPARATE_STORAGE:
        /* an optimization hint: the pointers are evaluated, nothing is
         * emitted for the claim */
        for (auto entry : common::vspan(arg, 2)) {
            codegen_value v = walk_value_emit_t<Target>(e, entry);

            walk_value_free_t<Target>(e, &v);
        }
        return codegen_value_constant(0);
    case cc::CC_BUILTIN_ASSUME:
    case cc::CC_BUILTIN_IS_CONSTANT_EVALUATED:
        return codegen_value_constant(0);
    case cc::CC_BUILTIN_PREFETCH: {
        codegen_value v = walk_value_emit_t<Target>(e, arg[0]);

        if (!CODEGEN_IS_X64(c)) {
            walk_value_free_t<Target>(e, &v);
            return codegen_value_constant(0);
        }
        /* the address, whether for a write (0) and the locality (3): as clang
         * picks the instruction */
        int64_t hint[2] = {0, 3};

        for (uint32_t i = 1; i < x->c && i < 3; i++) {
            cc::Value constant;

            if (cc::eval(c, arg[i], &constant) &&
                constant.kind == cc::CC_VALUE_INTEGER)
                hint[i - 1] = static_cast<int64_t>(constant.i);
        }
        uint32_t function = e->walk_state->function_symbol;

        if (e->walk_state->inline_call)
            function = e->walk_state->inline_call->function;
        int kind = static_cast<int>(hint[1] & 3);

        if ((hint[0] & 1) && x86_feature_has(cc::x86_features_get(c, function),
                                             X86_FEATURE_PRFCHW))
            kind = WALK_PREFETCH_WRITE;
        int r = walk_value_to_register_t<Target>(e, &v);

        Target::op_prefetch(e, r, kind);
        Target::op_tfree(e, r);
        return codegen_value_constant(0);
    }
    case cc::CC_BUILTIN_UNREACHABLE:
    case cc::CC_BUILTIN_TRAP:
        Target::op_trap(e);
        return codegen_value_constant(0);
    case cc::CC_BUILTIN_ARM_NOP:
    case cc::CC_BUILTIN_ARM_YIELD:
    case cc::CC_BUILTIN_ARM_WFE:
    case cc::CC_BUILTIN_ARM_WFI:
    case cc::CC_BUILTIN_ARM_SEV:
    case cc::CC_BUILTIN_ARM_SEVL:
    case cc::CC_BUILTIN_ARM_CLREX:
    case cc::CC_BUILTIN_ARM_ISB:
    case cc::CC_BUILTIN_ARM_DMB:
    case cc::CC_BUILTIN_ARM_DSB:
        /* (VIR's: the words of arm64's builtin.cpp; barriers take CRm, their operand) */
        if constexpr (Target::is_vir) {
            static const uint32_t words[] = {
                0xd503201f, 0xd503203f, 0xd503205f, 0xd503207f, 0xd503209f,
                0xd50320bf, 0xd5033f5f, 0xd50330df, 0xd50330bf, 0xd503309f};
            static_assert(cc::CC_BUILTIN_ARM_DSB - cc::CC_BUILTIN_ARM_NOP == 9);
            uint32_t word = words[x->aux - cc::CC_BUILTIN_ARM_NOP];
            if (x->aux >= cc::CC_BUILTIN_ARM_ISB) {
                cc::Value cv = {0};
                if (!cc::eval(c, arg[0], &cv) ||
                    cv.kind != cc::CC_VALUE_INTEGER)
                    break;
                word |= static_cast<uint32_t>(cv.i & 15) << 8;
            }
            if (e->is_reachable)
                Target::op_hint(e, word);
            return codegen_value_none();
        }
        break;
    case cc::CC_BUILTIN_FLT_ROUNDS:
        if constexpr (Target::is_vir) {
            return Target::op_flt_rounds(e);
        }
        break;
    case cc::CC_BUILTIN_DEBUGTRAP:
    case cc::CC_BUILTIN_ARM_TRAP:
        /* (VIR's: the direct emitters lower these themselves) */
        if constexpr (Target::is_vir) {
            uint32_t immediate = 0xf000;
            if (x->aux == cc::CC_BUILTIN_ARM_TRAP) {
                cc::Value cv = {0};
                if (!cc::eval(c, arg[0], &cv) ||
                    cv.kind != cc::CC_VALUE_INTEGER)
                    break;
                immediate = static_cast<uint32_t>(cv.i & 0xffff);
            }
            if (e->is_reachable)
                Target::op_debugtrap(e, immediate);
            return codegen_value_none();
        }
        break;
    case cc::CC_BUILTIN_SETJMP:
    case cc::CC_BUILTIN_LONGJMP: {
        codegen_value p = walk_value_emit_t<Target>(e, arg[0]);
        int r = walk_value_to_register_t<Target>(e, &p);

        if (x->aux == cc::CC_BUILTIN_SETJMP) {
            return Target::op_setjmp(e, r);
        }
        {
            codegen_value k =
                walk_value_emit_t<Target>(e, arg[1]); /* (GCC requires 1) */

            walk_value_free_t<Target>(e, &k);
        }
        Target::op_longjmp(e, r);
        return codegen_value_constant(0);
    }
    case cc::CC_BUILTIN_RESULT_ADDRESS: {
        codegen_lvalue at = {.kind = CODEGEN_LVALUE_FRAME,
                             .align = 8,
                             .offset = e->walk_state->return_record.slot};
        int r = Target::op_treg(e);

        Target::op_load(e, r, &at, 8, false);
        return codegen_value_register(r);
    }
    case cc::CC_BUILTIN_STACK_ADDRESS:
        /* the stack pointer, after the prologue (as clang) */
        return codegen_value_register(Target::op_spget(e));
    case cc::CC_BUILTIN_RETURN_ADDRESS:
    case cc::CC_BUILTIN_FRAME_ADDRESS: {
        codegen_value v = walk_value_emit_t<Target>(e, arg[0]);

        if (v.kind != CODEGEN_VALUE_CONSTANT)
            walk_unsupported_fail(
                e, n, "a return or frame address of a level not a constant");
        return Target::op_frame(e, x->aux == cc::CC_BUILTIN_RETURN_ADDRESS,
                                static_cast<uint32_t>(v.integer));
    }
    case cc::CC_BUILTIN_OBJECT_SIZE:
    case cc::CC_BUILTIN_DYNAMIC_OBJECT_SIZE: {
        cc::Value cv;
        i128 size;
        walk_inline_call *inl = e->walk_state->inline_call;
        if (inl && codegen_inline_object_size(e, inl->function, inl->call,
                                              arg[0], arg[1], &size))
            return codegen_value_constant(size);
        if (cc::eval(c, n, &cv) && cv.kind == cc::CC_VALUE_INTEGER)
            return codegen_value_constant(cv.i);
        return codegen_value_constant(
            static_cast<i128>(static_cast<uint64_t>(-1)));
    }
    case cc::CC_BUILTIN_SHUFFLEVECTOR:
    case cc::CC_BUILTIN_CONVERTVECTOR: {
        /* lane by lane through a frame object (vectors are addresses) */
        cc::ast_qualified_type at = N(arg[0])->ty, ae = T(c, at)->base,
                               re = T(c, x->ty)->base;
        int64_t na = T(c, at)->ext ?: T(c, at)->n,
                nr = T(c, x->ty)->ext ?: T(c, x->ty)->n;
        bool sh = x->aux == cc::CC_BUILTIN_SHUFFLEVECTOR;
        codegen_value a = walk_value_emit_t<Target>(e, arg[0]),
                      bv = sh ? walk_right_operand_emit_t<Target>(
                                    e, &a, arg[1], e->compile_context->t_size)
                              : codegen_value_constant(0);
        int ra = walk_value_to_register_t<Target>(e, &a),
            rb = sh ? walk_value_to_register_t<Target>(e, &bv) : -1;
        codegen_lvalue d = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = codegen_type_alignment(c, re),
                            .offset = walk_slot_temporary_t<Target>(
                                e, codegen_type_size(c, x->ty), 16)};

        if (sh && codegen_type_size(c, at) == 16 &&
            codegen_type_size(c, x->ty) == 16 &&
            !codegen_type_is_bool_vector(c, at) &&
            codegen_type_size(c, ae) == codegen_type_size(c, re)) {
            int bytes[16], size = static_cast<int>(codegen_type_size(c, ae));

            for (int i = 0; i < 16; i++) {
                int64_t k =
                    static_cast<int64_t>(c->ipool[N(arg[2 + i / size])->a]);

                bytes[i] = -1;
                if (k >= 0)
                    bytes[i] = static_cast<int>(k) * size + i % size;
            }
            if (Target::op_vector_shuffle(e, bytes, ra, rb, &d))
                nr = 0;
        }
        if (!sh && na == nr && Target::op_vector_convert(e, ra, at, x->ty, &d))
            nr = 0;
        for (int64_t i = 0; i < nr; i++) {
            codegen_lvalue dl = d,
                           sl = {.kind = CODEGEN_LVALUE_REGISTER,
                                 .align = codegen_type_alignment(c, ae)};
            codegen_value v;
            int r;

            if (codegen_type_is_bool_vector(c, x->ty))
                dl.offset += i / 8,
                    dl.is_bitfield = 1, dl.width = 1,
                    dl.bit_offset = static_cast<uint16_t>(i % 8);
            else
                dl.offset += i * static_cast<int64_t>(codegen_type_size(c, re));
            if (sh) {
                int64_t k = static_cast<int64_t>(c->ipool[N(arg[2 + i])->a]);

                if (k < 0)
                    continue; /* an undefined lane */
                uint8_t selected;
                if (k < na) {
                    selected = static_cast<uint8_t>(ra);
                } else {
                    selected = static_cast<uint8_t>(rb);
                }
                sl.register_number = static_cast<uint8_t>(selected);
                sl.offset = (k < na ? k : k - na) *
                            static_cast<int64_t>(codegen_type_size(c, ae));
                if (codegen_type_is_bool_vector(c, at)) {
                    int64_t j;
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
    case cc::CC_BUILTIN_ATOMIC_LOAD_N:
    case cc::CC_BUILTIN_ATOMIC_STORE_N:
    case cc::CC_BUILTIN_ATOMIC_EXCHANGE_N:
    case cc::CC_BUILTIN_ATOMIC_CMPXCHG_N:
    case cc::CC_BUILTIN_ATOMIC_LOAD:
    case cc::CC_BUILTIN_ATOMIC_STORE:
    case cc::CC_BUILTIN_ATOMIC_EXCHANGE:
    case cc::CC_BUILTIN_ATOMIC_CMPXCHG:
    case cc::CC_BUILTIN_ATOMIC_FETCH_ADD:
    case cc::CC_BUILTIN_ATOMIC_FETCH_SUB:
    case cc::CC_BUILTIN_ATOMIC_FETCH_AND:
    case cc::CC_BUILTIN_ATOMIC_FETCH_OR:
    case cc::CC_BUILTIN_ATOMIC_FETCH_XOR:
    case cc::CC_BUILTIN_ATOMIC_ADD_FETCH:
    case cc::CC_BUILTIN_ATOMIC_SUB_FETCH:
    case cc::CC_BUILTIN_ATOMIC_AND_FETCH:
    case cc::CC_BUILTIN_ATOMIC_OR_FETCH:
    case cc::CC_BUILTIN_ATOMIC_XOR_FETCH:
    case cc::CC_BUILTIN_SYNC_VAL_CAS:
    case cc::CC_BUILTIN_SYNC_BOOL_CAS:
    case cc::CC_BUILTIN_ATOMIC_FETCH_NAND:
    case cc::CC_BUILTIN_ATOMIC_FETCH_MAX:
    case cc::CC_BUILTIN_ATOMIC_FETCH_MIN:
    case cc::CC_BUILTIN_ATOMIC_NAND_FETCH:
    case cc::CC_BUILTIN_ATOMIC_MAX_FETCH:
    case cc::CC_BUILTIN_ATOMIC_MIN_FETCH:
        return walk_atomic_emit_t<Target>(e, n);
    case cc::CC_BUILTIN_ATOMIC_THREAD_FENCE:
    case cc::CC_BUILTIN_ATOMIC_SIGNAL_FENCE: {
        codegen_value m = walk_value_emit_t<Target>(e, arg[0]);

        walk_value_free_t<Target>(e, &m);
        if (x->aux == cc::CC_BUILTIN_ATOMIC_THREAD_FENCE)
            Target::op_atomic(e, WALK_ATOMIC_FENCE, 8, -1, -1, -1);
        return codegen_value_constant(0);
    }
    case cc::CC_BUILTIN_ATOMIC_LOCK_FREE: {
        for (auto entry : common::vspan(arg, x->c)) {
            codegen_value a = walk_value_emit_t<Target>(e, entry);
            walk_value_free_t<Target>(e, &a);
        }
        return codegen_value_constant(1);
    }
    case cc::CC_BUILTIN_ALLOCA:
    case cc::CC_BUILTIN_ALLOCA_UNINITIALIZED:
        return walk_alloca_t<Target>(e, arg[0]);
    case cc::CC_BUILTIN_CLZ:
    case cc::CC_BUILTIN_CLZL:
    case cc::CC_BUILTIN_CLZLL:
    case cc::CC_BUILTIN_CTZ:
    case cc::CC_BUILTIN_CTZL:
    case cc::CC_BUILTIN_CTZLL:
    case cc::CC_BUILTIN_FFS:
    case cc::CC_BUILTIN_FFSL:
    case cc::CC_BUILTIN_FFSLL:
    case cc::CC_BUILTIN_POPCOUNT:
    case cc::CC_BUILTIN_POPCOUNTL:
    case cc::CC_BUILTIN_POPCOUNTLL:
    case cc::CC_BUILTIN_PARITY:
    case cc::CC_BUILTIN_PARITYL:
    case cc::CC_BUILTIN_PARITYLL:
    case cc::CC_BUILTIN_BSWAP16:
    case cc::CC_BUILTIN_BSWAP32:
    case cc::CC_BUILTIN_BSWAP64: {
        cc::ast_qualified_type at = N(arg[0])->ty;
        codegen_value v = walk_value_emit_t<Target>(e, arg[0]);
        int sz;
        if (walk_type_size_t<Target>(c, at) > 4) {
            sz = 8;
        } else {
            sz = 4;
        }

        if (walk_type_size_t<Target>(c, at) < 4)
            v = walk_value_convert_t<Target>(
                e, v, at, codegen_type_primitive(cc::AST_TYPE_UNSIGNED_INT));
        return Target::op_bitop(e, x->aux, sz, v);
    }
    case cc::CC_BUILTIN_CLRSB:
    case cc::CC_BUILTIN_CLRSBL:
    case cc::CC_BUILTIN_CLRSBLL: {
        /* clz(((x ^ (x >> (bits - 1))) << 1) | 1): the redundant sign bits, never clz of 0 */
        cc::ast_qualified_type at = N(arg[0])->ty;
        int sz;
        if (walk_type_size_t<Target>(c, at) > 4) {
            sz = 8;
        } else {
            sz = 4;
        }
        codegen_value v = walk_value_convert_t<Target>(
                          e, walk_value_emit_t<Target>(e, arg[0]), at,
                          sz == 8 ? e->compile_context->t_ptrdiff
                                  : codegen_type_primitive(cc::AST_TYPE_INT)),
                      t;
        int r = walk_value_to_register_t<Target>(e, &v);

        t = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, sz, true,
                           walk_value_from_register_t<Target>(
                               walk_register_duplicate_t<Target>(e, r)),
                           codegen_value_constant(sz * 8 - 1));
        v = Target::op_bin(e, lex::LEX_TOKEN_CARET, sz, false,
                           walk_value_from_register_t<Target>(r), t);
        v = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, sz, false, v,
                           codegen_value_constant(1));
        v = Target::op_bin(e, lex::LEX_TOKEN_PIPE, sz, false, v,
                           codegen_value_constant(1));
        int selected_2;
        if (sz == 8) {
            selected_2 = cc::CC_BUILTIN_CLZLL;
        } else {
            selected_2 = cc::CC_BUILTIN_CLZ;
        }
        return Target::op_bitop(e, selected_2, sz, v);
    }
    case cc::CC_BUILTIN_ROTL8:
    case cc::CC_BUILTIN_ROTL16:
    case cc::CC_BUILTIN_ROTL32:
    case cc::CC_BUILTIN_ROTL64:
    case cc::CC_BUILTIN_ROTR8:
    case cc::CC_BUILTIN_ROTR16:
    case cc::CC_BUILTIN_ROTR32:
    case cc::CC_BUILTIN_ROTR64: {
        int bits = 8 << ((x->aux - cc::CC_BUILTIN_ROTL8) & 3);
        int size;
        if (bits == 64) {
            size = 8;
        } else {
            size = 4;
        }
        bool left = x->aux < cc::CC_BUILTIN_ROTR8;
        codegen_value mask = codegen_value_constant(bits - 1);
        codegen_value value = walk_value_emit_t<Target>(e, arg[0]);
        codegen_value count = walk_value_emit_t<Target>(e, arg[1]);
        int r = walk_value_to_register_t<Target>(e, &value);
        if (bits < 32)
            Target::op_ext(e, r, bits / 8, false);
        count = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, size, false, count,
                               mask);
        int s = walk_value_to_register_t<Target>(e, &count);
        codegen_value reverse = Target::op_bin(
            e, lex::LEX_TOKEN_MINUS, size, false, codegen_value_constant(0),
            walk_value_from_register_t<Target>(
                walk_register_duplicate_t<Target>(e, s)));
        reverse = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, size, false,
                                 reverse, mask);
        codegen_value part1 = Target::op_bin(
            e, left ? lex::LEX_TOKEN_LESS_LESS : lex::LEX_TOKEN_GREATER_GREATER,
            size, false,
            walk_value_from_register_t<Target>(
                walk_register_duplicate_t<Target>(e, r)),
            walk_value_from_register_t<Target>(s));
        codegen_value part2 = Target::op_bin(
            e, left ? lex::LEX_TOKEN_GREATER_GREATER : lex::LEX_TOKEN_LESS_LESS,
            size, false, walk_value_from_register_t<Target>(r), reverse);
        codegen_value result =
            Target::op_bin(e, lex::LEX_TOKEN_PIPE, size, false, part1, part2);
        if (bits < 32)
            Target::op_ext(e, walk_value_to_register_t<Target>(e, &result),
                           bits / 8, false);
        return result;
    }
    case cc::CC_BUILTIN_BITREVERSE8:
    case cc::CC_BUILTIN_BITREVERSE16:
    case cc::CC_BUILTIN_BITREVERSE32:
    case cc::CC_BUILTIN_BITREVERSE64: {
        /* bits swapped in pairs, pairs in nibbles, nibbles in bytes; then the bytes; then shifted down */
        static const uint64_t m[3] = {0x5555555555555555ull,
                                      0x3333333333333333ull,
                                      0x0f0f0f0f0f0f0f0full};
        int bits = 8 << (x->aux - cc::CC_BUILTIN_BITREVERSE8);
        codegen_value v = walk_value_emit_t<Target>(e, arg[0]);
        int r;

        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            uint64_t u = static_cast<uint64_t>(v.integer) &
                         (bits == 64 ? ~0ull : (1ull << bits) - 1),
                     o = 0;

            for (int i = 0; i < bits; i++)
                o |= ((u >> i) & 1) << (bits - 1 - i);
            return codegen_value_constant(static_cast<i128>(o));
        }
        r = walk_value_to_register_t<Target>(e, &v);
        if (bits < 64)
            Target::op_ext(e, r, bits / 8, false);
        for (int k = 0; k < 3; k++) {
            codegen_value lo =
                Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false,
                               walk_value_from_register_t<Target>(
                                   walk_register_duplicate_t<Target>(e, r)),
                               codegen_value_constant(static_cast<i128>(m[k])));
            codegen_value hi =
                Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false,
                               walk_value_from_register_t<Target>(r),
                               codegen_value_constant(1 << k));

            hi =
                Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false, hi,
                               codegen_value_constant(static_cast<i128>(m[k])));
            lo = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, lo,
                                codegen_value_constant(1 << k));
            r = Target::op_bin(e, lex::LEX_TOKEN_PIPE, 8, false, lo, hi)
                    .register_number;
        }
        v = Target::op_bitop(e, cc::CC_BUILTIN_BSWAP64, 8,
                             walk_value_from_register_t<Target>(r));
        if (bits < 64)
            v = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, v,
                               codegen_value_constant(64 - bits));
        return v;
    }
    case cc::CC_BUILTIN_ADDC:
    case cc::CC_BUILTIN_SUBC: {
        /* (arm64 only: elsewhere the front end gives these a C body, builtin-body.cpp)
           x +- y +- carry_in; *carry_out = the carry (borrow) of either step.  Up to 32 bits
           in 64, the carry is bit `bits` of the exact result; 64 bits by two compares */
        cc::ast_qualified_type ty = x->ty, tc = T(c, N(arg[3])->ty)->base,
                               wide = codegen_type_primitive(
                                   cc::AST_TYPE_UNSIGNED_LONG_LONG);
        int bits = walk_type_size_t<Target>(c, ty) * 8;
        bool add = x->aux == cc::CC_BUILTIN_ADDC;
        int op;
        if (add) {
            op = lex::LEX_TOKEN_PLUS;
        } else {
            op = lex::LEX_TOKEN_MINUS;
        }
        codegen_value v[3];
        for (int k = 0; k < 3; k++)
            v[k] = walk_value_convert_t<Target>(
                e,
                walk_value_convert_t<Target>(
                    e, walk_value_emit_t<Target>(e, arg[k]), N(arg[k])->ty, ty),
                ty, wide);
        codegen_lvalue l = walk_lvalue_from_value_t<Target>(
            e, walk_value_emit_t<Target>(e, arg[3]), tc);
        codegen_value sum, carry;
        if (bits < 64) {
            sum = Target::op_bin(e, op, 8, false,
                                 Target::op_bin(e, op, 8, false, v[0], v[1]),
                                 v[2]);
            int rs = walk_value_to_register_t<Target>(e, &sum),
                cp = Target::op_treg(e);
            Target::op_mov(e, cp, rs);
            carry = Target::op_bin(
                e, lex::LEX_TOKEN_AMPERSAND, 8, false,
                Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8, false,
                               walk_value_from_register_t<Target>(cp),
                               codegen_value_constant(bits)),
                codegen_value_constant(1));
            sum = walk_value_from_register_t<Target>(rs);
        } else {
            int r[3];
            for (int k = 0; k < 3; k++)
                r[k] = walk_value_to_register_t<Target>(e, &v[k]);
            /* s1 = a op b; c1 = add ? s1 < a : a < b */
            int a2 = Target::op_treg(e), s1c = Target::op_treg(e);
            Target::op_mov(e, a2, r[0]);
            codegen_value s1 = Target::op_bin(
                e, op, 8, false, walk_value_from_register_t<Target>(r[0]),
                walk_value_from_register_t<Target>(r[1]));
            int rs1 = walk_value_to_register_t<Target>(e, &s1);
            Target::op_mov(e, s1c, rs1);
            codegen_value c1;
            if (add) {
                c1 = Target::op_cmp(e, lex::LEX_TOKEN_LESS, 8, false,
                                    walk_value_from_register_t<Target>(s1c),
                                    walk_value_from_register_t<Target>(a2));
            } else {
                Target::op_tfree(e, s1c);
                c1 = Target::op_cmp(e, lex::LEX_TOKEN_LESS, 8, false,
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
            int rs = walk_value_to_register_t<Target>(e, &sum), s2c;
            codegen_value c2;
            if (add) {
                Target::op_tfree(e, cid);
                s2c = Target::op_treg(e);
                Target::op_mov(e, s2c, rs);
                c2 = Target::op_cmp(e, lex::LEX_TOKEN_LESS, 8, false,
                                    walk_value_from_register_t<Target>(s2c),
                                    walk_value_from_register_t<Target>(s1d));
            } else {
                c2 = Target::op_cmp(e, lex::LEX_TOKEN_LESS, 8, false,
                                    walk_value_from_register_t<Target>(s1d),
                                    walk_value_from_register_t<Target>(cid));
            }
            carry = Target::op_bin(e, lex::LEX_TOKEN_PIPE, 4, false, c1, c2);
            sum = walk_value_from_register_t<Target>(rs);
        }
        carry = walk_value_convert_t<Target>(
            e, carry, codegen_type_primitive(cc::AST_TYPE_INT), tc);
        int rc = walk_value_to_register_t<Target>(e, &carry);
        Target::op_store(e, rc, &l, walk_type_size_t<Target>(c, tc));
        Target::op_tfree(e, rc);
        walk_lvalue_free_t<Target>(e, &l);
        return walk_value_convert_t<Target>(e, sum, wide, ty);
    }
    case cc::CC_BUILTIN_ADD_OVERFLOW:
    case cc::CC_BUILTIN_SUB_OVERFLOW:
    case cc::CC_BUILTIN_MUL_OVERFLOW: {
        if (Target::op_i128mem() &&
            (walk_type_size_t<Target>(c, N(arg[0])->ty) > 8 ||
             walk_type_size_t<Target>(c, N(arg[1])->ty) > 8 ||
             (codegen_type_is_bitint(c, T(c, N(arg[2])->ty)->base) &&
              walk_type_size_t<Target>(c, T(c, N(arg[2])->ty)->base) > 8))) {
            int selected_3;
            if (x->aux == cc::CC_BUILTIN_ADD_OVERFLOW) {
                selected_3 = lex::LEX_TOKEN_PLUS;
            } else if (x->aux == cc::CC_BUILTIN_SUB_OVERFLOW) {
                selected_3 = lex::LEX_TOKEN_MINUS;
            } else {
                selected_3 = lex::LEX_TOKEN_STAR;
            }
            return walk_overflow_wide_emit_t<Target>(e, arg, selected_3);
        }
        if (walk_type_size_t<Target>(c, N(arg[0])->ty) <= 8 &&
            walk_type_size_t<Target>(c, N(arg[1])->ty) <= 8 &&
            (KIND(c, T(c, N(arg[2])->ty)->base) == cc::AST_TYPE_INT128 ||
             KIND(c, T(c, N(arg[2])->ty)->base) == cc::AST_TYPE_UINT128) &&
            !codegen_type_is_bitint(c, T(c, N(arg[2])->ty)->base) &&
            Target::op_i128mem()) {
            /*
			 * Operands of up to 64 bits, a 128-bit result: the exact value fits 128 bits
			 * (two unsigned 64-bit factors as unsigned 128, the rest as signed 128), so
			 * the overflow is its sign against the result's signedness.
			 */
            cc::ast_qualified_type ta = N(arg[0])->ty, tb = N(arg[1])->ty,
                                   tr = T(c, N(arg[2])->ty)->base,
                                   w = codegen_type_primitive(
                                       cc::AST_TYPE_INT128);
            int op;
            if (x->aux == cc::CC_BUILTIN_ADD_OVERFLOW) {
                op = lex::LEX_TOKEN_PLUS;
            } else if (x->aux == cc::CC_BUILTIN_SUB_OVERFLOW) {
                op = lex::LEX_TOKEN_MINUS;
            } else {
                op = lex::LEX_TOKEN_STAR;
            }
            bool uu = op == lex::LEX_TOKEN_STAR &&
                      !walk_type_is_signed_t<Target>(c, ta) &&
                      !walk_type_is_signed_t<Target>(c, tb);
            codegen_value a = walk_value_convert_t<Target>(
                              e, walk_value_emit_t<Target>(e, arg[0]), ta, w),
                          b4 = walk_value_convert_t<Target>(
                              e, walk_value_emit_t<Target>(e, arg[1]), tb, w),
                          r, d;
            codegen_lvalue hi;
            int rr, s;

            r = Target::op_wbin(e, op, true, a, b4);
            d = walk_value_emit_t<Target>(e, arg[2]);
            {
                codegen_lvalue l = walk_lvalue_from_value_t<Target>(e, d, tr);

                r = walk_lvalue_store_memory_t<Target>(
                    e, &l, tr, r); /* (the stored object's address) */
            }
            rr = walk_value_to_register_t<Target>(e, &r);
            if (uu == walk_type_is_signed_t<Target>(c, tr)) {
                /* unsigned x unsigned into signed, or anything else into unsigned: the sign bit */
                hi = VCC_LITERAL(
                    codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                    .register_number = (uint8_t)rr, .align = 8, .offset = 8);
                s = Target::op_treg(e);
                Target::op_load(e, s, &hi, 8, false);
                Target::op_tfree(e, rr);
                return Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8,
                                      false,
                                      walk_value_from_register_t<Target>(s),
                                      codegen_value_constant(63));
            }
            Target::op_tfree(e, rr);
            return codegen_value_constant(0);
        }
        /* the exact result in 128 bits; overflow when it differs from the stored one extended back */
        cc::ast_qualified_type ta = N(arg[0])->ty, tb = N(arg[1])->ty,
                               tr = T(c, N(arg[2])->ty)->base,
                               w = codegen_type_primitive(cc::AST_TYPE_INT128);
        int op;
        if (x->aux == cc::CC_BUILTIN_ADD_OVERFLOW) {
            op = lex::LEX_TOKEN_PLUS;
        } else if (x->aux == cc::CC_BUILTIN_SUB_OVERFLOW) {
            op = lex::LEX_TOKEN_MINUS;
        } else {
            op = lex::LEX_TOKEN_STAR;
        }
        codegen_value a, b3, r, lo, back;
        codegen_lvalue l;
        int rr, cp, rs;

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
            VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                        .register_number = (uint8_t)cp),
            w, tr);
        if (codegen_type_is_bitint(c, tr) && T(c, tr)->n < 64) {
            unsigned shift = 64 - T(c, tr)->n;

            lo = Target::op_bin(e, lex::LEX_TOKEN_LESS_LESS, 8, false, lo,
                                codegen_value_constant(shift));
            lo = Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 8,
                                codegen_type_is_signed(c, tr), lo,
                                codegen_value_constant(shift));
        }
        rs = walk_value_to_register_t<Target>(e, &lo);
        Target::op_store(e, rs, &l, walk_type_size_t<Target>(c, tr));
        walk_lvalue_free_t<Target>(e, &l);
        back = walk_value_convert_t<Target>(e, lo, tr, w);
        return Target::op_wcmp(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, true,
                               VCC_LITERAL(codegen_value,
                                           .kind = CODEGEN_VALUE_REGISTER,
                                           .register_number = (uint8_t)rr),
                               back);
    }
    case cc::CC_BUILTIN_ISINF_SIGN:
    case cc::CC_BUILTIN_FPCLASSIFY:
        return walk_float_class_emit_t<Target>(e, n);
    case cc::CC_BUILTIN_ISNAN:
    case cc::CC_BUILTIN_ISINF:
    case cc::CC_BUILTIN_ISFINITE:
    case cc::CC_BUILTIN_ISNORMAL:
    case cc::CC_BUILTIN_ISSIGNALING: {
        cc::ast_qualified_type at = N(arg[0])->ty;
        if (walk_type_is_quad_t<Target>(c, at) &&
            x->aux != cc::CC_BUILTIN_ISSIGNALING)
            return walk_float_class_emit_t<Target>(e, n);
        codegen_value v = walk_value_emit_t<Target>(e, arg[0]);
        int sz = walk_type_size_t<Target>(c, at);

        if (walk_type_is_quad_t<Target>(c, at)) {
            /* Signaling quad NaN: all-one exponent, nonzero fraction,
			   and a clear quiet bit. Preserve the low word as sticky. */
            codegen_lvalue l = walk_lvalue_from_value_t<Target>(e, v, at),
                           h = l;
            int lo = Target::op_treg(e), hi = Target::op_treg(e);
            h.offset += 8;
            Target::op_load(e, lo, &l, 8, false);
            Target::op_load(e, hi, &h, 8, false);
            walk_lvalue_free_t<Target>(e, &l);
            codegen_value sticky =
                Target::op_cmp(e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, 8, false,
                               walk_value_from_register_t<Target>(lo),
                               codegen_value_constant(0));
            codegen_value bits =
                Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false,
                               walk_value_from_register_t<Target>(hi),
                               codegen_value_constant(0x7fffffffffffffffULL));
            bits =
                Target::op_bin(e, lex::LEX_TOKEN_PIPE, 8, false, bits, sticky);
            bits =
                Target::op_bin(e, lex::LEX_TOKEN_MINUS, 8, false, bits,
                               codegen_value_constant(0x7fff000000000001ULL));
            return Target::op_cmp(e, lex::LEX_TOKEN_LESS, 8, false, bits,
                                  codegen_value_constant(0x7fffffffffffULL));
        }
        if (walk_type_is_in_memory_t<Target>(e, at)) {
            /* x87 stores an explicit integer bit next to its 63 fraction bits. */
            codegen_lvalue l = walk_lvalue_from_value_t<Target>(e, v, at),
                           hi = l;
            int re = Target::op_treg(e);
            codegen_value exp, mant;

            hi.offset += 8;
            Target::op_load(e, re, &hi, 2, false);
            exp = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 4, false,
                                 walk_value_from_register_t<Target>(re),
                                 codegen_value_constant(0x7fff));
            re = Target::op_treg(e);
            Target::op_load(e, re, &l, 8, false);
            walk_lvalue_free_t<Target>(e, &l);
            codegen_value sig = walk_value_from_register_t<Target>(re);
            codegen_value integer = codegen_value_constant(0);
            if (x->aux == cc::CC_BUILTIN_ISFINITE ||
                x->aux == cc::CC_BUILTIN_ISNORMAL ||
                x->aux == cc::CC_BUILTIN_ISNAN)
                integer = Target::op_cmp(
                    e, lex::LEX_TOKEN_GREATER_EQUAL, 8, false,
                    walk_value_from_register_t<Target>(
                        walk_register_duplicate_t<Target>(e,
                                                          sig.register_number)),
                    codegen_value_constant(static_cast<i128>(1) << 63));
            if (x->aux == cc::CC_BUILTIN_ISFINITE ||
                x->aux == cc::CC_BUILTIN_ISNORMAL) {
                codegen_value valid = integer;
                if (x->aux == cc::CC_BUILTIN_ISFINITE) {
                    codegen_value zeroexp =
                        Target::op_cmp(e, lex::LEX_TOKEN_EQUAL_EQUAL, 4, false,
                                       walk_value_from_register_t<Target>(
                                           walk_register_duplicate_t<Target>(
                                               e, exp.register_number)),
                                       codegen_value_constant(0));
                    valid = Target::op_bin(e, lex::LEX_TOKEN_PIPE, 4, false,
                                           valid, zeroexp);
                } else
                    exp = Target::op_bin(e, lex::LEX_TOKEN_MINUS, 4, false, exp,
                                         codegen_value_constant(1));
                i128 selected_4;
                if (x->aux == cc::CC_BUILTIN_ISNORMAL) {
                    selected_4 = 0x7ffe;
                } else {
                    selected_4 = 0x7fff;
                }
                exp = Target::op_cmp(e, lex::LEX_TOKEN_LESS, 4, false, exp,
                                     codegen_value_constant(selected_4));
                Target::op_tfree(e, sig.register_number);
                return Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 4, false,
                                      exp, valid);
            }
            if (x->aux == cc::CC_BUILTIN_ISSIGNALING) {
                /* Unsupported encodings (integer bit clear) are quiet NaNs. */
                mant = Target::op_bin(
                    e, lex::LEX_TOKEN_MINUS, 8, false, sig,
                    codegen_value_constant((static_cast<i128>(1) << 63) + 1));
                mant = Target::op_cmp(
                    e, lex::LEX_TOKEN_LESS, 8, false, mant,
                    codegen_value_constant((static_cast<i128>(1) << 62) - 1));
                exp = Target::op_cmp(e, lex::LEX_TOKEN_EQUAL_EQUAL, 4, false,
                                     exp, codegen_value_constant(0x7fff));
                return Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 4, false,
                                      exp, mant);
            }
            codegen_value unsupported = codegen_value_constant(0);
            if (x->aux == cc::CC_BUILTIN_ISNAN) {
                codegen_value nonzero = Target::op_cmp(
                    e, lex::LEX_TOKEN_EXCLAMATION_EQUAL, 4, false,
                    walk_value_from_register_t<Target>(
                        walk_register_duplicate_t<Target>(e,
                                                          exp.register_number)),
                    codegen_value_constant(0));
                codegen_value nointeger =
                    Target::op_bin(e, lex::LEX_TOKEN_CARET, 4, false, integer,
                                   codegen_value_constant(1));
                unsupported = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 4,
                                             false, nonzero, nointeger);
            }
            mant = Target::op_cmp(
                e,
                x->aux == cc::CC_BUILTIN_ISNAN
                    ? lex::LEX_TOKEN_EXCLAMATION_EQUAL
                    : lex::LEX_TOKEN_EQUAL_EQUAL,
                8, false, sig,
                codegen_value_constant(static_cast<i128>(1) << 63));
            exp = Target::op_cmp(e, lex::LEX_TOKEN_EQUAL_EQUAL, 4, false, exp,
                                 codegen_value_constant(0x7fff));
            codegen_value result = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND,
                                                  4, false, exp, mant);
            if (x->aux == cc::CC_BUILTIN_ISNAN) {
                return Target::op_bin(e, lex::LEX_TOKEN_PIPE, 4, false, result,
                                      unsupported);
            } else {
                return result;
            }
        }
        v = Target::op_fbits(e, v, sz);
        i128 selected_5;
        if (sz == 2) {
            selected_5 = 0x7fffULL;
        } else if (sz == 4) {
            selected_5 = 0x7fffffffULL;
        } else {
            selected_5 = 0x7fffffffffffffffULL;
        }
        v = Target::op_bin(e, lex::LEX_TOKEN_AMPERSAND, 8, false, v,
                           codegen_value_constant(selected_5));
        if (x->aux == cc::CC_BUILTIN_ISSIGNALING) {
            v = Target::op_bin(
                e, lex::LEX_TOKEN_MINUS, 8, false, v,
                codegen_value_constant(KIND(c, at) == cc::AST_TYPE_BFLOAT16
                                           ? 0x7f81ULL
                                       : sz == 2 ? 0x7c01ULL
                                       : sz == 4 ? 0x7f800001ULL
                                                 : 0x7ff0000000000001ULL));
            return Target::op_cmp(
                e, lex::LEX_TOKEN_LESS, 8, false, v,
                codegen_value_constant(KIND(c, at) == cc::AST_TYPE_BFLOAT16
                                           ? 0x3fULL
                                       : sz == 2 ? 0x1ffULL
                                       : sz == 4 ? 0x3fffffULL
                                                 : 0x7ffffffffffffULL));
        }
        if (x->aux == cc::CC_BUILTIN_ISNORMAL) {
            v = Target::op_bin(
                e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, v,
                codegen_value_constant(KIND(c, at) == cc::AST_TYPE_BFLOAT16 ? 7
                                       : sz == 2                            ? 10
                                       : sz == 4 ? 23
                                                 : 52));
            v = Target::op_bin(e, lex::LEX_TOKEN_MINUS, 8, false, v,
                               codegen_value_constant(1));
            return Target::op_cmp(
                e, lex::LEX_TOKEN_LESS, 8, false, v,
                codegen_value_constant(KIND(c, at) == cc::AST_TYPE_BFLOAT16
                                           ? 0xfe
                                       : sz == 2 ? 0x1e
                                       : sz == 4 ? 0xfe
                                                 : 0x7fe));
        }
        return Target::op_cmp(
            e,
            x->aux == cc::CC_BUILTIN_ISNAN   ? lex::LEX_TOKEN_GREATER
            : x->aux == cc::CC_BUILTIN_ISINF ? lex::LEX_TOKEN_EQUAL_EQUAL
                                             : lex::LEX_TOKEN_LESS,
            8, false, v,
            codegen_value_constant(KIND(c, at) == cc::AST_TYPE_BFLOAT16
                                       ? 0x7f80ULL
                                   : sz == 2 ? 0x7c00ULL
                                   : sz == 4 ? 0x7f800000ULL
                                             : 0x7ff0000000000000ULL));
    }
    case cc::CC_BUILTIN_SIGNBIT: {
        cc::ast_qualified_type at = N(arg[0])->ty;
        codegen_value v = walk_value_emit_t<Target>(e, arg[0]);

        if (walk_type_is_in_memory_t<Target>(e, at)) {
            /* the sign is bit 15 of the top word (x87: of its 10 bytes) */
            codegen_lvalue l = walk_lvalue_from_value_t<Target>(e, v, at);
            int r = Target::op_treg(e);

            if (walk_type_is_quad_t<Target>(c, at)) {
                l.offset += 14;
            } else {
                l.offset += 8;
            }
            Target::op_load(e, r, &l, 2, false);
            walk_lvalue_free_t<Target>(e, &l);
            return Target::op_bin(e, lex::LEX_TOKEN_GREATER_GREATER, 4, false,
                                  VCC_LITERAL(codegen_value,
                                              .kind = CODEGEN_VALUE_REGISTER,
                                              .register_number = (uint8_t)r),
                                  codegen_value_constant(15));
        }
        v = Target::op_fbits(e, v, walk_type_size_t<Target>(c, at));
        return Target::op_bin(
            e, lex::LEX_TOKEN_GREATER_GREATER, 8, false, v,
            codegen_value_constant(walk_type_size_t<Target>(c, at) * 8 - 1));
    }
    case cc::CC_BUILTIN_ISGREATER:
    case cc::CC_BUILTIN_ISGREATEREQUAL:
    case cc::CC_BUILTIN_ISLESS:
    case cc::CC_BUILTIN_ISLESSEQUAL:
    case cc::CC_BUILTIN_ISLESSGREATER:
    case cc::CC_BUILTIN_ISUNORDERED: {
        static const int ops[] = {lex::LEX_TOKEN_GREATER,
                                  lex::LEX_TOKEN_GREATER_EQUAL,
                                  lex::LEX_TOKEN_LESS,
                                  lex::LEX_TOKEN_LESS_EQUAL,
                                  WALK_FLOAT_COMPARE_ORDERED_NOT_EQUAL,
                                  WALK_FLOAT_COMPARE_UNORDERED};
        cc::ast_qualified_type at = N(arg[0])->ty, bt = N(arg[1])->ty;
        cc::ast_qualified_type ct =
            walk_operation_type_t<Target>(c, lex::LEX_TOKEN_PLUS, at, bt);
        codegen_value a = walk_value_emit_t<Target>(e, arg[0]),
                      b2 = walk_right_operand_emit_t<Target>(e, &a, arg[1], at);

        a = walk_value_convert_t<Target>(e, a, at, ct);
        b2 = walk_value_convert_t<Target>(e, b2, bt, ct);
        return Target::op_fcmp(e, ops[x->aux - cc::CC_BUILTIN_ISGREATER], ct, a,
                               b2);
    }
    case cc::CC_BUILTIN_VA_START: {
        int r = walk_valist_emit_t<Target>(e, arg[0]);

        e->msabi = cc::valist_is_ms(c, N(arg[0])->ty);
        Target::op_va_start(e, r);
        Target::op_tfree(e, r);
        return codegen_value_constant(0);
    }
    case cc::CC_BUILTIN_VA_END: {
        codegen_value v = walk_value_emit_t<Target>(e, arg[0]);

        walk_value_free_t<Target>(e, &v);
        return codegen_value_constant(0);
    }
    case cc::CC_BUILTIN_VA_COPY: {
        int rd = walk_valist_emit_t<Target>(e, arg[0]),
            rs = walk_valist_emit_t<Target>(e, arg[1]);

        /* (the Microsoft va_list: a char *, whatever the target's own is) */
        Target::op_copy(e, rd, rs,
                        cc::valist_is_ms(c, N(arg[0])->ty)
                            ? 8
                            : codegen_type_size(c, T(c, c->t_valist)->kind ==
                                                           cc::AST_TYPE_ARRAY
                                                       ? T(c, c->t_valist)->base
                                                       : c->t_valist));
        Target::op_tfree(e, rd);
        Target::op_tfree(e, rs);
        return codegen_value_constant(0);
    }
    default: {
        cc::Value cv;

        if (cc::eval(c, n, &cv)) {
            if (cv.kind == cc::CC_VALUE_INTEGER)
                return codegen_value_constant(
                    cv.i); /* __builtin_classify_type ... */
            if (cv.kind == cc::CC_VALUE_FLOAT) {
                walk_scalar_check_t<Target>(e, n, x->ty);
                return walk_float_constant_t<Target>(
                    e, x->ty, cv.f,
                    cv.ld ? cv.q : common::softfloat_of_double(cv.f));
            }
        }
        break;
    }
    }

    snprintf(b, sizeof b, "builtin %d", N(n)->aux);
    codegen_fatal_report(e, N(n)->loc,
                         "%s is not supported by the shared code generator yet",
                         b);
}

/* ---------------- expressions ---------------- */

/* a const (not volatile) global with a constant initializer: its value (arm64's const_global) */
template <class Target>
static bool walk_global_constant_value_t(codegen_context *e, uint32_t s,
                                         cc::Value *cv)
{
    cc::Context *c = e->compile_context;
    const cc::sym *y;

    s = codegen_symbol_canonical(c, s);
    y = &c->syms[s];
    return y->kind == cc::AST_SYMBOL_VARIABLE &&
           !codegen_symbol_is_local_variable(c, s) &&
           (AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) &
            (cc::AST_QUALIFIER_CONST | cc::AST_QUALIFIER_VOLATILE)) ==
               cc::AST_QUALIFIER_CONST &&
           (codegen_type_is_integer(c, y->ty) ||
            (codegen_type_is_float(c, y->ty) &&
             codegen_type_size(c, y->ty) != 2)) &&
           !walk_type_is_wide_t<Target>(c, y->ty) && y->body &&
           N(y->body)->op != cc::AST_NODE_INITIALIZER &&
           cc::eval(c, y->body, cv) &&
           cv->kind == (codegen_type_is_integer(c, y->ty) ? cc::CC_VALUE_INTEGER
                                                          : cc::CC_VALUE_FLOAT);
}

/* Integer storage and operation widths need not equal _BitInt precision.
   Normalize every produced value, including loads and call results, before
   another expression observes it. Wide values use private temporary storage. */
template <class Target>
codegen_value walk_value_emit_t(codegen_context *e, uint32_t n)
{
    if (n && n == e->reuse_from)
        n = e->reuse_to;
    cc::Context *c = e->compile_context;
    cc::ast_qualified_type t = N(n)->ty;

    if (codegen_type_is_bitint_big(c, t))
        return Target::op_bigcvt(e, walk_value_emit_inner_t<Target>(e, n), t,
                                 t);
    if (likely(!codegen_type_is_bitint(c, t)))
        return walk_value_emit_inner_t<Target>(e, n);
    codegen_value v = walk_value_emit_inner_t<Target>(e, n);
    return walk_bitint_value_normalize_t<Target>(e, v, t);
}

template <class Target>
static codegen_value walk_value_emit_inner_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);

    if (unlikely(port::stack_guard_low()))
        codegen_fatal_report(e, x->loc, "expression nested too deeply");
    switch (x->op) {
    case cc::AST_NODE_BITINT_NUMBER:
        return Target::op_bigconst(e, x->ty, &c->lists[x->a], 0);
    case cc::AST_NODE_NUMBER:
        if (codegen_type_is_bitint_big(c, x->ty))
            return Target::op_bigconst(e, x->ty, nullptr, c->ipool[x->a]);
        if (walk_type_is_in_memory_t<Target>(e, x->ty))
            return Target::op_wconst(e, c->ipool[x->a]); /* __int128 */
        return walk_value_constant_t<Target>(c, c->ipool[x->a], x->ty);
    case cc::AST_NODE_VARIABLE: {
        const cc::sym *y = &c->syms[x->a];

        if (y->kind == cc::AST_SYMBOL_ENUMERATOR)
            return codegen_value_constant(y->val);
        if (y->kind == cc::AST_SYMBOL_FUNCTION) {
            uint32_t s = codegen_symbol_canonical(c, x->a);

            codegen_reference_note(
                e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, s));
            return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_ADDRESS,
                               .reference = CODEGEN_REFERENCE_MAKE(
                                   CODEGEN_REFERENCE_SYMBOL, s));
        }
        {
            codegen_value k;

            if (walk_symbol_constant_get_t<Target>(e, x->a, &k))
                return k;
        }
        {
            cc::Value cv;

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
                !__builtin_isnan(cv.f))
                return walk_float_constant_t<Target>(e, x->ty, cv.f, 0);
        }
        if (y->sc == cc::AST_STORAGE_REGISTER &&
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
        codegen_lvalue l = walk_lvalue_emit_t<Target>(e, n);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AST_NODE_COMPOUND_LITERAL: {
        codegen_lvalue l = walk_lvalue_emit_t<Target>(e, n);

        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AST_NODE_INDEX: {
        int k;
        if (e->unit->options->opt && codegen_type_size(c, x->ty) <= 8) {
            k = codegen_array_element_slot(e, n, false);
        } else {
            k = -1;
        }
        uint32_t as;
        int64_t ak;
        int i;

        if (k >= 0 && (e->known_values_valid >> k & 1))
            return walk_value_constant_t<Target>(c, e->known_values[k], x->ty);
        if (walk_array_element_of_t<Target>(e, n, &as, &ak) &&
            (i = walk_array_element_find_t<Target>(e, as, ak)) >= 0)
            return codegen_value_constant(
                e->walk_state->array_elements[i].value);
        if (!codegen_type_is_array(c, x->ty) &&
            !codegen_type_is_function(c, x->ty))
            walk_scalar_check_t<Target>(e, n, x->ty);
        codegen_lvalue l = walk_lvalue_emit_t<Target>(e, n);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AST_NODE_CALL_INTO: {
        codegen_lvalue to = walk_lvalue_emit_t<Target>(e, x->a);
        int r = Target::op_laddr(e, &to);
        codegen_lvalue at = {.kind = CODEGEN_LVALUE_FRAME,
                             .align = 8,
                             .offset = walk_slot_temporary_t<Target>(e, 8, 8)};
        cc::ast_qualified_type rt = N(x->b)->ty;

        Target::op_store(e, r, &at, 8);
        Target::op_tfree(e, r);
        if (walk_type_is_in_memory_t<Target>(e, rt) && !CODEGEN_IS_WIN64(c)) {
            e->call_destination = at.offset;
            codegen_value done = walk_value_emit_t<Target>(e, x->b);

            walk_value_free_t<Target>(e, &done);
        } else {
            /* a result in registers (or Windows' convention): copied */
            codegen_value from = walk_value_emit_t<Target>(e, x->b);
            int rs = walk_value_to_register_t<Target>(e, &from);
            int rd = Target::op_treg(e);

            Target::op_load(e, rd, &at, 8, false);
            Target::op_copy(e, rd, rs, codegen_type_size(c, rt));
            Target::op_tfree(e, rs);
            Target::op_tfree(e, rd);
        }
        return codegen_value_constant(0);
    }
    case cc::AST_NODE_RESULT_OBJECT:
    case cc::AST_NODE_STRING:
    case cc::AST_NODE_MEMBER:
    case cc::AST_NODE_DEREFERENCE: {
        if (!codegen_type_is_array(c, x->ty) &&
            !codegen_type_is_function(c, x->ty))
            walk_scalar_check_t<Target>(e, n, x->ty);
        codegen_lvalue l = walk_lvalue_emit_t<Target>(e, n);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AST_NODE_ADDRESS: {
        codegen_lvalue l;

        if (N(x->a)->op == cc::AST_NODE_LABEL_ADDRESS)
            return walk_value_emit_t<Target>(e, x->a);
        if (N(x->a)->op == cc::AST_NODE_VARIABLE &&
            c->syms[N(x->a)->a].kind == cc::AST_SYMBOL_FUNCTION) {
            uint32_t s = codegen_symbol_canonical(c, N(x->a)->a);

            codegen_reference_note(
                e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, s));
            return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_ADDRESS,
                               .reference = CODEGEN_REFERENCE_MAKE(
                                   CODEGEN_REFERENCE_SYMBOL, s));
        }
        l = walk_lvalue_emit_t<Target>(e, x->a);
        if (l.kind == CODEGEN_LVALUE_SYMBOL)
            return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_ADDRESS,
                               .reference = l.reference, .integer = l.offset);
        return walk_value_from_register_t<Target>(Target::op_laddr(e, &l));
    }
    case cc::AST_NODE_CAST: {
        if (x->c)
            return walk_value_emit_t<Target>(e, x->c);
        cc::Value cv;

        /* (int)k for a const double k = 1.0: folded, as clang -O2 */
        if (codegen_type_is_integer(c, x->ty) &&
            !walk_type_is_wide_t<Target>(c, x->ty) &&
            KIND(c, x->ty) != cc::AST_TYPE_BOOL &&
            N(x->a)->op == cc::AST_NODE_VARIABLE &&
            codegen_type_is_float(c, N(x->a)->ty) &&
            !codegen_type_is_long_double(c, N(x->a)->ty) &&
            walk_global_constant_value_t<Target>(e, N(x->a)->a, &cv) &&
            cv.f > -9.2e18 && cv.f < 9.2e18) {
            i128 v = static_cast<i128>(static_cast<int64_t>(cv.f));

            if (codegen_integer_truncate(c, v, x->ty) ==
                v) /* (in range: else UB, left to the code) */
                return codegen_value_constant(v);
        }
        return walk_cast_emit_t<Target>(e, n);
    }
    case cc::AST_NODE_UNARY:
        return walk_unary_emit_t<Target>(e, n);
    case cc::AST_NODE_BINARY:
        return walk_binary_emit_t<Target>(e, n);
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
        return walk_condition_value_t<Target>(e, n);
    case cc::AST_NODE_ASSIGN:
        return walk_assignment_emit_t<Target>(e, n);
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
    case cc::AST_NODE_POST_INCREMENT:
    case cc::AST_NODE_POST_DECREMENT:
        return walk_increment_emit_t<Target>(e, n);
    case cc::AST_NODE_CONDITIONAL:
        return walk_ternary_emit_t<Target>(e, n);
    case cc::AST_NODE_COMMA: {
        codegen_value v = walk_value_emit_t<Target>(e, x->a);

        walk_value_free_t<Target>(e, &v);
        return walk_value_emit_t<Target>(e, x->b);
    }
    case cc::AST_NODE_CALL:
        return walk_call_emit_t<Target>(e, n);
    case cc::AST_NODE_STATEMENT_EXPRESSION:
        return walk_statement_expression_emit_t<Target>(e, n);
    case cc::AST_NODE_LABEL_ADDRESS:
        codegen_reference_note(
            e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_LABEL, x->a));
        return VCC_LITERAL(
            codegen_value, .kind = CODEGEN_VALUE_ADDRESS,
            .reference = CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_LABEL, x->a));
    case cc::AST_NODE_BUILTIN:
        return walk_builtin_emit_t<Target>(e, n);
    case cc::AST_NODE_VA_ARG: {
        int ra = walk_valist_emit_t<Target>(e, x->a), rp;
        codegen_lvalue l;

        walk_scalar_check_t<Target>(e, n, x->ty);
        e->msabi = cc::valist_is_ms(c, N(x->a)->ty);
        rp = Target::op_va_arg(e, ra, x->ty);
        Target::op_tfree(e, ra);
        l = VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_REGISTER,
                        .register_number = (uint8_t)rp, .align = 8);
        return walk_lvalue_load_t<Target>(e, &l, x->ty);
    }
    case cc::AST_NODE_FLOAT_NUMBER: {
        u128 q = 0;

        walk_scalar_check_t<Target>(e, n, x->ty);
        if (walk_type_is_in_memory_t<Target>(e, x->ty))
            memcpy(&q, &c->fpool[x->a + 1], 16);
        return walk_float_constant_t<Target>(e, x->ty, c->fpool[x->a], q);
    }
    case cc::AST_NODE_SIZEOF_VLA:
        if (x->aux == 1) {
            walk_vla_sizes_evaluate_t<Target>(e, x->b, false);
            return walk_vla_bytes_t<Target>(e, x->b);
        }
        if (x->a && N(x->a)->op == cc::AST_NODE_VARIABLE &&
            codegen_symbol_is_local_variable(c, N(x->a)->a) &&
            (T(c, c->syms[N(x->a)->a].ty)->flags & cc::AST_TYPE_FLAG_VLA)) {
            codegen_lvalue l = {
                .kind = CODEGEN_LVALUE_FRAME,
                .align = 8,
                .offset = walk_local_slot_t<Target>(e, N(x->a)->a) + 16};
            int r = Target::op_treg(e);

            Target::op_load(e, r, &l, 8, false);
            return walk_value_from_register_t<Target>(r);
        }
        if (x->a) {
            codegen_value operand = walk_value_emit_t<Target>(e, x->a);

            walk_value_free_t<Target>(e, &operand);
        }
        return walk_vla_bytes_t<Target>(e, x->b);
    case cc::AST_NODE_COMPLEX: {
        /* a _Complex value from its parts: both into a temporary object, its address */
        cc::ast_qualified_type et = c->tags[T(c, x->ty)->aux].f[0].ty;
        int64_t es = static_cast<int64_t>(codegen_type_size(c, et));
        codegen_lvalue d = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = codegen_type_alignment(c, et),
                            .offset = walk_slot_temporary_t<Target>(
                                e, 2 * static_cast<uint64_t>(es),
                                codegen_type_alignment(c, x->ty))};

        for (int k = 0; k < 2; k++, d.offset += es) {
            uint32_t selected;
            if (k) {
                selected = x->b;
            } else {
                selected = x->a;
            }
            codegen_value v = walk_value_emit_t<Target>(e, selected);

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
    case cc::AST_NODE_ZERO:
        /* a zero value of its type: a scalar's constant, else a zeroed temporary object */
        if (codegen_type_is_float(c, x->ty))
            return walk_float_constant_t<Target>(e, x->ty, 0.0, 0);
        if (codegen_type_is_bitint_big(c, x->ty))
            walk_unsupported_fail(e, n, "a zero _BitInt wider than 64 bits");
        if (!walk_type_is_in_memory_t<Target>(e, x->ty) &&
            !codegen_type_is_record(c, x->ty) &&
            !codegen_type_is_array(c, x->ty))
            return walk_value_constant_t<Target>(c, 0, x->ty);
        __attribute__((fallthrough));
    case cc::AST_NODE_INITIALIZER: {
        /* a braced initializer used as a value (a temporary, an argument, an
           assignment's source): built in a temporary object of its type,
           and the value is that object, as a compound literal's */
        uint64_t size = codegen_type_size(c, x->ty);
        uint32_t align = codegen_type_alignment(c, x->ty);
        codegen_lvalue l = {
            .kind = CODEGEN_LVALUE_FRAME,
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

/* Evaluate integer expressions after binding locals, without emitting code or
   changing the shared AST. The caller rejects side effects and volatile reads. */
template <class Target>
static bool walk_integer_value_evaluate_t(codegen_context *e, uint32_t n,
                                          i128 *out)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    cc::Value cv;
    i128 a, b, v;
    codegen_value k;
    if (!codegen_type_is_integer(c, x->ty) ||
        codegen_type_is_bitint_big(c, x->ty))
        return false;
    if (x->op == cc::AST_NODE_BUILTIN && x->aux == cc::CC_BUILTIN_CONSTANT_P) {
        *out = walk_builtin_constant_p_t<Target>(e, c->lists[x->b]);
        return true;
    }
    if ((x->op == cc::AST_NODE_NUMBER || x->op == cc::AST_NODE_VARIABLE ||
         x->op == cc::AST_NODE_BUILTIN) &&
        cc::eval(c, n, &cv) && cv.kind == cc::CC_VALUE_INTEGER) {
        *out = codegen_integer_truncate(c, cv.i, x->ty);
        return true;
    }
    switch (x->op) {
    case cc::AST_NODE_INDEX: {
        int slot;
        if (codegen_type_size(c, x->ty) <= 8) {
            slot = codegen_array_element_slot(e, n, false);
        } else {
            slot = -1;
        }
        if (slot < 0 || !(e->known_values_valid >> slot & 1))
            return false;
        *out = codegen_integer_truncate(c, e->known_values[slot], x->ty);
        return true;
    }
    case cc::AST_NODE_VARIABLE:
        if (!walk_symbol_constant_get_t<Target>(e, x->a, &k))
            return false;
        *out = k.integer;
        return true;
    case cc::AST_NODE_CAST:
        if (x->aux == cc::AST_CAST_FLOAT_TO_INTEGER &&
            N(x->a)->op == cc::AST_NODE_VARIABLE) {
            const cc::sym *y = &c->syms[N(x->a)->a];
            if ((AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) &
                 (cc::AST_QUALIFIER_CONST | cc::AST_QUALIFIER_VOLATILE)) !=
                    cc::AST_QUALIFIER_CONST ||
                (y->flags & cc::AST_SYMBOL_FLAG_WEAK) || !y->body ||
                !cc::eval(c, y->body, &cv) || cv.kind != cc::CC_VALUE_FLOAT)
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
        if (!codegen_type_is_integer(c, N(x->a)->ty) ||
            !walk_integer_value_evaluate_t<Target>(e, x->a, &a))
            return false;
        if (x->aux == cc::AST_CAST_BOOL) {
            *out = static_cast<i128>(a != 0);
        } else {
            *out = codegen_integer_truncate(c, a, x->ty);
        }
        return true;
    case cc::AST_NODE_UNARY:
        if (!walk_integer_value_evaluate_t<Target>(e, x->a, &a))
            return false;
        switch (x->aux) {
        case lex::LEX_TOKEN_PLUS:
            v = a;
            break;
        case lex::LEX_TOKEN_MINUS:
            v = static_cast<i128>(static_cast<u128>(0) - static_cast<u128>(a));
            break;
        case lex::LEX_TOKEN_TILDE:
            v = ~a;
            break;
        case lex::LEX_TOKEN_EXCLAMATION:
            v = !a;
            break;
        default:
            return false;
        }
        *out = codegen_integer_truncate(c, v, x->ty);
        return true;
    case cc::AST_NODE_BINARY:
        if (!walk_integer_value_evaluate_t<Target>(e, x->a, &a)) {
            int known;
            if (codegen_type_is_integer(c, N(x->a)->ty)) {
                known = codegen_condition_fold(e, n);
            } else {
                known = -1;
            }
            if (known < 0)
                return false;
            *out = known;
            return true;
        }
        if ((x->aux == lex::LEX_TOKEN_LESS_LESS ||
             x->aux == lex::LEX_TOKEN_GREATER_GREATER) &&
            (a == 0 || (a == -1 && x->aux == lex::LEX_TOKEN_GREATER_GREATER &&
                        walk_type_is_signed_t<Target>(c, x->ty)))) {
            *out = a;
            return true;
        }
        if (!walk_integer_value_evaluate_t<Target>(e, x->b, &b))
            return false;
        if (walk_operator_is_comparison_t<Target>(x->aux))
            v = walk_comparison_fold_t<Target>(
                x->aux, walk_type_is_signed_t<Target>(c, N(x->a)->ty), a, b);
        else if (!walk_integer_fold_t<Target>(c, x->aux, x->ty, a, b, &v))
            return false;
        *out = codegen_integer_truncate(c, v, x->ty);
        return true;
    case cc::AST_NODE_COMMA:
        return walk_integer_value_evaluate_t<Target>(e, x->b, out);
    case cc::AST_NODE_CONDITIONAL:
        if (!walk_integer_value_evaluate_t<Target>(e, x->a, &a))
            return false;
        if (a && !x->b) {
            *out = codegen_integer_truncate(c, a, x->ty);
            return true;
        }
        uint32_t selected;
        if (a) {
            selected = x->b;
        } else {
            selected = x->c;
        }
        return walk_integer_value_evaluate_t<Target>(e, selected, out);
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR: {
        bool ka = walk_integer_value_evaluate_t<Target>(e, x->a, &a),
             kb = walk_integer_value_evaluate_t<Target>(e, x->b, &b);
        if (x->op == cc::AST_NODE_LOGICAL_AND && ((ka && !a) || (kb && !b)))
            *out = 0;
        else if (x->op == cc::AST_NODE_LOGICAL_OR && ((ka && a) || (kb && b)))
            *out = 1;
        else if (ka && kb) {
            if (x->op == cc::AST_NODE_LOGICAL_AND) {
                *out = static_cast<i128>(a && b);
            } else {
                *out = static_cast<i128>(a || b);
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
template <class Target>
int walk_condition_fold_t(codegen_context *e, uint32_t n)
{
    i128 v;
    if (!e->unit->options->opt)
        return -1;
    int known;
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

/* to lbl if (n != 0) == jump_if */
template <class Target>
void walk_condition_emit_t(codegen_context *e, uint32_t n, bool jump_if,
                           uint32_t lbl)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    int known = walk_condition_fold_t<Target>(e, n);

    if (known >= 0) {
        if (known == static_cast<int>(jump_if))
            Target::op_jump(e, lbl),
                walk_state_get_t<Target>(e)->condition_jumped =
                    true; /* (always: what follows is dead) */
        return;
    }

    switch (x->op) {
    case cc::AST_NODE_BUILTIN:
        if (x->aux == cc::CC_BUILTIN_EXPECT ||
            x->aux == cc::CC_BUILTIN_EXPECT_PROB) {
            /* Branch on the original condition. Materializing !!expr here
			 * would turn a compare-and-branch into a chain of setccs. */
            for (uint32_t i = 1; i < x->c; i++) {
                codegen_value v =
                    walk_value_emit_t<Target>(e, c->lists[x->b + i]);
                walk_value_free_t<Target>(e, &v);
            }
            walk_condition_emit_t<Target>(e, c->lists[x->b], jump_if, lbl);
            return;
        }
        break;
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR: {
        bool is_and = x->op == cc::AST_NODE_LOGICAL_AND;

        if (is_and != jump_if) {
            /* a && b falls through when false: both must hold (or one hold for ||) */
            walk_state_get_t<Target>(e)->condition_jumped = false;
            walk_condition_emit_t<Target>(e, x->a, jump_if, lbl);
            if (walk_state_get_t<Target>(e)->condition_jumped)
                return; /* (a decided it: b is dead, __builtin_constant_p(x) && ...) */
            walk_condition_emit_t<Target>(e, x->b, jump_if, lbl);
        } else {
            uint32_t skip = walk_label_new_t<Target>(e);

            walk_state_get_t<Target>(e)->condition_jumped = false;
            walk_condition_emit_t<Target>(e, x->a, !jump_if, skip);
            if (!walk_state_get_t<Target>(e)
                     ->condition_jumped) /* (else b is dead: a always goes past it) */
                walk_condition_emit_t<Target>(e, x->b, jump_if, lbl);
            walk_label_place_t<Target>(e, skip);
            walk_state_get_t<Target>(e)->condition_jumped =
                false; /* (skip falls through) */
        }
        return;
    }
    case cc::AST_NODE_UNARY:
        if (x->aux == lex::LEX_TOKEN_EXCLAMATION) {
            walk_condition_emit_t<Target>(e, x->a, !jump_if, lbl);
            return;
        }
        break;
    case cc::AST_NODE_BINARY: {
        uint32_t operand;
        int bound = em_cmpbounds(e, n, &operand);
        int repeated = em_repeated_integer(e, n);
        if (repeated == EM_ID_ZERO || repeated == EM_ID_TRUE) {
            if ((repeated == EM_ID_TRUE) == jump_if)
                Target::op_jump(e, lbl),
                    walk_state_get_t<Target>(e)->condition_jumped = true;
            return;
        }
        if (bound >= 0) {
            codegen_value v = walk_value_emit_t<Target>(e, operand);
            walk_value_free_t<Target>(e, &v);
            if (bound == static_cast<int>(jump_if))
                Target::op_jump(e, lbl),
                    walk_state_get_t<Target>(e)->condition_jumped = true;
            return;
        }
        if (walk_operator_is_comparison_t<Target>(x->aux) &&
            !codegen_type_is_float(c, N(x->a)->ty) &&
            !walk_type_is_in_memory_t<Target>(e, N(x->a)->ty)) {
            cc::ast_qualified_type lt = N(x->a)->ty;
            int op = x->aux;
            codegen_value a, b;

            walk_scalar_check_t<Target>(e, x->a, lt);
            a = walk_value_emit_t<Target>(e, x->a);
            b = walk_right_operand_emit_t<Target>(e, &a, x->b, lt);
            if (a.kind == CODEGEN_VALUE_CONSTANT &&
                b.kind == CODEGEN_VALUE_CONSTANT) {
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
                if (op == lex::LEX_TOKEN_LESS) {
                    op = lex::LEX_TOKEN_GREATER_EQUAL;
                } else if (op == lex::LEX_TOKEN_LESS_EQUAL) {
                    op = lex::LEX_TOKEN_GREATER;
                } else if (op == lex::LEX_TOKEN_GREATER) {
                    op = lex::LEX_TOKEN_LESS_EQUAL;
                } else if (op == lex::LEX_TOKEN_GREATER_EQUAL) {
                    op = lex::LEX_TOKEN_LESS;
                } else if (op == lex::LEX_TOKEN_EQUAL_EQUAL) {
                    op = lex::LEX_TOKEN_EXCLAMATION_EQUAL;
                } else {
                    op = lex::LEX_TOKEN_EQUAL_EQUAL;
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
    case cc::AST_NODE_CAST:
        if ((x->aux == cc::AST_CAST_BOOL || x->aux == cc::AST_CAST_NOP ||
             x->aux == cc::AST_CAST_INTEGER) &&
            !codegen_type_is_float(c, N(x->a)->ty) &&
            walk_type_size_t<Target>(c, x->ty) >=
                walk_type_size_t<Target>(c, N(x->a)->ty)) {
            walk_condition_emit_t<Target>(e, x->a, jump_if, lbl);
            return;
        }
        break;
    case cc::AST_NODE_COMMA: {
        codegen_value v = walk_value_emit_t<Target>(e, x->a);

        walk_value_free_t<Target>(e, &v);
        walk_condition_emit_t<Target>(e, x->b, jump_if, lbl);
        return;
    }
    default:
        break;
    }
    walk_scalar_check_t<Target>(e, n, x->ty);
    {
        codegen_value v = walk_value_emit_t<Target>(e, n);

        if (codegen_type_is_float(c, x->ty) ||
            walk_type_is_wide_t<Target>(c, x->ty) ||
            codegen_type_is_bitint_big(c, x->ty)) {
            v = walk_value_convert_t<Target>(
                e, v, x->ty,
                codegen_type_primitive(
                    cc::AST_TYPE_BOOL)); /* != 0.0 (NaN is true) */
            Target::op_brz(e, v, 4, jump_if, lbl);
            return;
        }
        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            if ((v.integer != 0) == jump_if)
                Target::op_jump(e, lbl),
                    walk_state_get_t<Target>(e)->condition_jumped =
                        true; /* (always: what follows is dead) */
            return;
        }
        if (v.kind == CODEGEN_VALUE_ADDRESS &&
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

/* for the walker files compiled on their own */
template void walk_array_elements_clear_t<x64_walk_target>(codegen_context *e,
                                                           uint32_t s);
template void walk_bitfield_initialize_t<x64_walk_target>(
    codegen_context *e, const codegen_lvalue *l, cc::ast_qualified_type t,
    uint32_t init);
template void walk_condition_emit_t<x64_walk_target>(codegen_context *e,
                                                     uint32_t n, bool jump_if,
                                                     uint32_t lbl);
template int walk_condition_fold_t<x64_walk_target>(codegen_context *e,
                                                    uint32_t n);
template bool walk_expression_is_constant_t<x64_walk_target>(codegen_context *e,
                                                             uint32_t n);
template int64_t walk_local_slot_t<x64_walk_target>(codegen_context *e,
                                                    uint32_t s);
template codegen_value walk_lvalue_reload_t<x64_walk_target>(
    codegen_context *e, const codegen_lvalue *l, cc::ast_qualified_type t);
template void walk_lvalue_store_t<x64_walk_target>(codegen_context *e,
                                                   const codegen_lvalue *l,
                                                   cc::ast_qualified_type t,
                                                   codegen_value *v);
template codegen_value walk_lvalue_store_memory_t<x64_walk_target>(
    codegen_context *e, codegen_lvalue *l, cc::ast_qualified_type t,
    codegen_value v);
template bool
walk_symbol_address_may_be_zero_t<x64_walk_target>(cc::Context *c,
                                                   codegen_value v);
template bool
walk_type_is_in_memory_t<x64_walk_target>(codegen_context *e,
                                          cc::ast_qualified_type t);
template bool walk_type_is_signed_t<x64_walk_target>(cc::Context *c,
                                                     cc::ast_qualified_type t);
template bool walk_type_is_wide_t<x64_walk_target>(cc::Context *c,
                                                   cc::ast_qualified_type t);
template int walk_type_size_t<x64_walk_target>(cc::Context *c,
                                               cc::ast_qualified_type t);
template codegen_value
walk_value_convert_t<x64_walk_target>(codegen_context *e, codegen_value v,
                                      cc::ast_qualified_type from,
                                      cc::ast_qualified_type to);
template codegen_value walk_value_emit_t<x64_walk_target>(codegen_context *e,
                                                          uint32_t n);
template void walk_value_free_t<x64_walk_target>(codegen_context *e,
                                                 const codegen_value *v);
template int walk_value_to_register_t<x64_walk_target>(codegen_context *e,
                                                       codegen_value *v);
template void walk_vla_declare_t<x64_walk_target>(codegen_context *e,
                                                  uint32_t s, bool zero);
template void
walk_vla_sizes_evaluate_t<x64_walk_target>(codegen_context *e,
                                           cc::ast_qualified_type t, bool pure);
template void
walk_array_elements_clear_t<virbuild_walk_target>(codegen_context *e,
                                                  uint32_t s);
template void walk_bitfield_initialize_t<virbuild_walk_target>(
    codegen_context *e, const codegen_lvalue *l, cc::ast_qualified_type t,
    uint32_t init);
template void walk_condition_emit_t<virbuild_walk_target>(codegen_context *e,
                                                          uint32_t n,
                                                          bool jump_if,
                                                          uint32_t lbl);
template int walk_condition_fold_t<virbuild_walk_target>(codegen_context *e,
                                                         uint32_t n);
template bool
walk_expression_is_constant_t<virbuild_walk_target>(codegen_context *e,
                                                    uint32_t n);
template int64_t walk_local_slot_t<virbuild_walk_target>(codegen_context *e,
                                                         uint32_t s);
template codegen_value walk_lvalue_reload_t<virbuild_walk_target>(
    codegen_context *e, const codegen_lvalue *l, cc::ast_qualified_type t);
template void walk_lvalue_store_t<virbuild_walk_target>(
    codegen_context *e, const codegen_lvalue *l, cc::ast_qualified_type t,
    codegen_value *v);
template codegen_value walk_lvalue_store_memory_t<virbuild_walk_target>(
    codegen_context *e, codegen_lvalue *l, cc::ast_qualified_type t,
    codegen_value v);
template bool
walk_symbol_address_may_be_zero_t<virbuild_walk_target>(cc::Context *c,
                                                        codegen_value v);
template bool
walk_type_is_in_memory_t<virbuild_walk_target>(codegen_context *e,
                                               cc::ast_qualified_type t);
template bool
walk_type_is_signed_t<virbuild_walk_target>(cc::Context *c,
                                            cc::ast_qualified_type t);
template bool
walk_type_is_wide_t<virbuild_walk_target>(cc::Context *c,
                                          cc::ast_qualified_type t);
template int walk_type_size_t<virbuild_walk_target>(cc::Context *c,
                                                    cc::ast_qualified_type t);
template codegen_value
walk_value_convert_t<virbuild_walk_target>(codegen_context *e, codegen_value v,
                                           cc::ast_qualified_type from,
                                           cc::ast_qualified_type to);
template codegen_value
walk_value_emit_t<virbuild_walk_target>(codegen_context *e, uint32_t n);
template void walk_value_free_t<virbuild_walk_target>(codegen_context *e,
                                                      const codegen_value *v);
template int walk_value_to_register_t<virbuild_walk_target>(codegen_context *e,
                                                            codegen_value *v);
template void walk_vla_declare_t<virbuild_walk_target>(codegen_context *e,
                                                       uint32_t s, bool zero);
template void walk_vla_sizes_evaluate_t<virbuild_walk_target>(
    codegen_context *e, cc::ast_qualified_type t, bool pure);

/* what code outside the walker calls: this instantiation's target */
VPRIV __attribute__((unused)) int walk_type_size(cc::Context *c,
                                                 cc::ast_qualified_type t)
{
    return walk_type_size_t<x64_walk_target>(c, t);
}

VPRIV __attribute__((unused)) bool walk_type_is_signed(cc::Context *c,
                                                       cc::ast_qualified_type t)
{
    return walk_type_is_signed_t<x64_walk_target>(c, t);
}

VPRIV __attribute__((unused)) bool walk_type_is_wide(cc::Context *c,
                                                     cc::ast_qualified_type t)
{
    return walk_type_is_wide_t<x64_walk_target>(c, t);
}

VPRIV __attribute__((unused)) bool
walk_type_is_in_memory(codegen_context *e, cc::ast_qualified_type t)
{
    return walk_type_is_in_memory_t<x64_walk_target>(e, t);
}

VPRIV __attribute__((unused)) int walk_value_to_register(codegen_context *e,
                                                         codegen_value *v)
{
    return walk_value_to_register_t<x64_walk_target>(e, v);
}

VPRIV __attribute__((unused)) void walk_value_free(codegen_context *e,
                                                   const codegen_value *v)
{
    return walk_value_free_t<x64_walk_target>(e, v);
}

VPRIV codegen_value walk_value_from_register(int r)
{
    return walk_value_from_register_t<x64_walk_target>(r);
}

VPRIV __attribute__((unused)) bool
walk_symbol_address_may_be_zero(cc::Context *c, codegen_value v)
{
    return walk_symbol_address_may_be_zero_t<x64_walk_target>(c, v);
}

VPRIV __attribute__((unused)) int64_t walk_local_slot(codegen_context *e,
                                                      uint32_t s)
{
    return walk_local_slot_t<x64_walk_target>(e, s);
}

VPRIV __attribute__((unused)) void walk_array_elements_clear(codegen_context *e,
                                                             uint32_t s)
{
    return walk_array_elements_clear_t<x64_walk_target>(e, s);
}

VPRIV __attribute__((unused)) bool
walk_parameter_constant_get(codegen_context *e, uint32_t s, codegen_value *v)
{
    return walk_parameter_constant_get_t<x64_walk_target>(e, s, v);
}

VPRIV __attribute__((unused)) codegen_lvalue
walk_lvalue_emit(codegen_context *e, uint32_t n)
{
    return walk_lvalue_emit_t<x64_walk_target>(e, n);
}

VPRIV __attribute__((unused)) void
walk_lvalue_store_register(codegen_context *e, const codegen_lvalue *l,
                           cc::ast_qualified_type t, int r)
{
    return walk_lvalue_store_register_t<x64_walk_target>(e, l, t, r);
}

VPRIV __attribute__((unused)) void
walk_bitfield_initialize(codegen_context *e, const codegen_lvalue *l,
                         cc::ast_qualified_type t, uint32_t init)
{
    return walk_bitfield_initialize_t<x64_walk_target>(e, l, t, init);
}

VPRIV __attribute__((unused)) void walk_lvalue_store(codegen_context *e,
                                                     const codegen_lvalue *l,
                                                     cc::ast_qualified_type t,
                                                     codegen_value *v)
{
    return walk_lvalue_store_t<x64_walk_target>(e, l, t, v);
}

VPRIV __attribute__((unused)) codegen_value
walk_value_convert(codegen_context *e, codegen_value v,
                   cc::ast_qualified_type from, cc::ast_qualified_type to)
{
    return walk_value_convert_t<x64_walk_target>(e, v, from, to);
}

VPRIV __attribute__((unused)) void
walk_vla_sizes_evaluate(codegen_context *e, cc::ast_qualified_type t, bool pure)
{
    return walk_vla_sizes_evaluate_t<x64_walk_target>(e, t, pure);
}

VPRIV __attribute__((unused)) codegen_value
walk_vla_bytes(codegen_context *e, cc::ast_qualified_type t)
{
    return walk_vla_bytes_t<x64_walk_target>(e, t);
}

VPRIV __attribute__((unused)) void walk_vla_declare(codegen_context *e,
                                                    uint32_t s, bool zero)
{
    return walk_vla_declare_t<x64_walk_target>(e, s, zero);
}

VPRIV __attribute__((unused)) codegen_value walk_lvalue_reload(
    codegen_context *e, const codegen_lvalue *l, cc::ast_qualified_type t)
{
    return walk_lvalue_reload_t<x64_walk_target>(e, l, t);
}

VPRIV __attribute__((unused)) codegen_value
walk_lvalue_store_memory(codegen_context *e, codegen_lvalue *l,
                         cc::ast_qualified_type t, codegen_value v)
{
    return walk_lvalue_store_memory_t<x64_walk_target>(e, l, t, v);
}

VPRIV __attribute__((unused)) bool
walk_expression_is_constant(codegen_context *e, uint32_t n)
{
    return walk_expression_is_constant_t<x64_walk_target>(e, n);
}

VPRIV __attribute__((unused)) codegen_value walk_value_emit(codegen_context *e,
                                                            uint32_t n)
{
    return walk_value_emit_t<x64_walk_target>(e, n);
}

VPRIV __attribute__((unused)) int walk_condition_fold(codegen_context *e,
                                                      uint32_t n)
{
    return walk_condition_fold_t<x64_walk_target>(e, n);
}

VPRIV __attribute__((unused)) void
walk_condition_emit(codegen_context *e, uint32_t n, bool jump_if, uint32_t lbl)
{
    return walk_condition_emit_t<x64_walk_target>(e, n, jump_if, lbl);
}
template codegen_lvalue
walk_lvalue_emit_t<virbuild_walk_target>(codegen_context *e, uint32_t n);
template void walk_array_elements_clear_t<a64_walk_target>(codegen_context *e,
                                                           uint32_t s);
template void walk_bitfield_initialize_t<a64_walk_target>(
    codegen_context *e, const codegen_lvalue *l, cc::ast_qualified_type t,
    uint32_t init);
template void walk_condition_emit_t<a64_walk_target>(codegen_context *e,
                                                     uint32_t n, bool jump_if,
                                                     uint32_t lbl);
template int walk_condition_fold_t<a64_walk_target>(codegen_context *e,
                                                    uint32_t n);
template bool walk_expression_is_constant_t<a64_walk_target>(codegen_context *e,
                                                             uint32_t n);
template int64_t walk_local_slot_t<a64_walk_target>(codegen_context *e,
                                                    uint32_t s);
template codegen_value walk_lvalue_reload_t<a64_walk_target>(
    codegen_context *e, const codegen_lvalue *l, cc::ast_qualified_type t);
template void walk_lvalue_store_t<a64_walk_target>(codegen_context *e,
                                                   const codegen_lvalue *l,
                                                   cc::ast_qualified_type t,
                                                   codegen_value *v);
template codegen_value walk_lvalue_store_memory_t<a64_walk_target>(
    codegen_context *e, codegen_lvalue *l, cc::ast_qualified_type t,
    codegen_value v);
template bool
walk_symbol_address_may_be_zero_t<a64_walk_target>(cc::Context *c,
                                                   codegen_value v);
template bool
walk_type_is_in_memory_t<a64_walk_target>(codegen_context *e,
                                          cc::ast_qualified_type t);
template bool walk_type_is_signed_t<a64_walk_target>(cc::Context *c,
                                                     cc::ast_qualified_type t);
template bool walk_type_is_wide_t<a64_walk_target>(cc::Context *c,
                                                   cc::ast_qualified_type t);
template int walk_type_size_t<a64_walk_target>(cc::Context *c,
                                               cc::ast_qualified_type t);
template codegen_value
walk_value_convert_t<a64_walk_target>(codegen_context *e, codegen_value v,
                                      cc::ast_qualified_type from,
                                      cc::ast_qualified_type to);
template codegen_value walk_value_emit_t<a64_walk_target>(codegen_context *e,
                                                          uint32_t n);
template void walk_value_free_t<a64_walk_target>(codegen_context *e,
                                                 const codegen_value *v);
template int walk_value_to_register_t<a64_walk_target>(codegen_context *e,
                                                       codegen_value *v);
template void walk_vla_declare_t<a64_walk_target>(codegen_context *e,
                                                  uint32_t s, bool zero);
template void
walk_vla_sizes_evaluate_t<a64_walk_target>(codegen_context *e,
                                           cc::ast_qualified_type t, bool pure);
template codegen_lvalue walk_lvalue_emit_t<a64_walk_target>(codegen_context *e,
                                                            uint32_t n);

VPRIV void virbuild_walk_array_elements_clear(codegen_context *e, uint32_t s)
{
    return walk_array_elements_clear_t<virbuild_walk_target>(e, s);
}

VPRIV int64_t virbuild_walk_local_slot(codegen_context *e, uint32_t s)
{
    return walk_local_slot_t<virbuild_walk_target>(e, s);
}

VPRIV codegen_lvalue virbuild_walk_lvalue_emit(codegen_context *e, uint32_t n)
{
    return walk_lvalue_emit_t<virbuild_walk_target>(e, n);
}

VPRIV codegen_value virbuild_walk_lvalue_reload(codegen_context *e,
                                                const codegen_lvalue *l,
                                                cc::ast_qualified_type t)
{
    return walk_lvalue_reload_t<virbuild_walk_target>(e, l, t);
}

VPRIV void virbuild_walk_lvalue_store_register(codegen_context *e,
                                               const codegen_lvalue *l,
                                               cc::ast_qualified_type t, int r)
{
    return walk_lvalue_store_register_t<virbuild_walk_target>(e, l, t, r);
}

VPRIV bool virbuild_walk_type_is_in_memory(codegen_context *e,
                                           cc::ast_qualified_type t)
{
    return walk_type_is_in_memory_t<virbuild_walk_target>(e, t);
}

VPRIV bool virbuild_walk_type_is_signed(cc::Context *c,
                                        cc::ast_qualified_type t)
{
    return walk_type_is_signed_t<virbuild_walk_target>(c, t);
}

VPRIV int virbuild_walk_type_size(cc::Context *c, cc::ast_qualified_type t)
{
    return walk_type_size_t<virbuild_walk_target>(c, t);
}

VPRIV codegen_value virbuild_walk_value_emit(codegen_context *e, uint32_t n)
{
    return walk_value_emit_t<virbuild_walk_target>(e, n);
}

VPRIV int virbuild_walk_value_to_register(codegen_context *e, codegen_value *v)
{
    return walk_value_to_register_t<virbuild_walk_target>(e, v);
}
