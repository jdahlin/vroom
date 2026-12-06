/* vcc front end: typing of a builtin call, cc_builtin_call_build's one switch by id; see builtin-table.c for where a builtin's other facts live */
#include <array>
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

CC_PRIVATE uint32_t builtin_arguments_parse(cc::Context *c, cc::IdList *args)
{
    uint32_t open = cc::tok(c)->loc;

    cc::id_list_init(args);
    cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
    if (!cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN)) {
        do
            cc::id_list_append(c, args, cc::assignment_parse(c));
        while (cc::token_accept(c, lex::LEX_TOKEN_COMMA));
    }
    c->args_rp = cc::tok(c)->loc;
    if (!cc::token_is(c, lex::LEX_TOKEN_RIGHT_PAREN)) [[unlikely]] {
        /* clang: a call without its ')' is invalid; the last argument says so */
        if (args->n && AST_NODE_IS_ERROR(args->v[args->n - 1]))
            cc::recovery_skip_close(c, lex::LEX_TOKEN_RIGHT_PAREN);
        else
            cc::recovery_expect_match_fail(c, lex::LEX_TOKEN_RIGHT_PAREN, open);
        if (args->n)
            args->v[args->n - 1] = cc::node_error_new(c, open);
        else
            cc::id_list_append(c, args, cc::node_error_new(c, open));
    } else {
        cc::next(c);
    }
    return args->n;
}

/* t without qualifiers, down through array element types (clang's unqualified array type) */
static cc::ast_qualified_type type_unqualified_array(cc::Context *c,
                                                     cc::ast_qualified_type t)
{
    const cc::ctype *x;

    t = AST_QUALIFIED_TYPE_UNQUALIFIED(t);
    if (!cc::type_is_array(c, t))
        return t;
    x = AST_TYPE(c, t);
    if (x->flags & cc::AST_TYPE_FLAG_VLA)
        return t;
    {
        cc::ast_qualified_type e = x->base,
                               ue = cc::type_unqualified_array(c, e);
        int fl = x->flags & cc::AST_TYPE_FLAG_INCOMPLETE;

        if (ue == e) {
            return t;
        } else {
            return cc::type_array(c, ue, fl ? 0 : cc::type_array_length(c, t),
                                  fl);
        }
    }
}

CC_PRIVATE uint32_t builtin_node_new(cc::Context *c, int id,
                                     cc::ast_qualified_type ty, uint32_t loc,
                                     const cc::IdList *args)
{
    if (id == cc::CC_BUILTIN_ARM_RSR && args->n == 1)
        return cc::arm_rsr_body_build(c, args->v[0], ty, loc);
    if (id == cc::CC_BUILTIN_THREAD_POINTER && !args->n)
        return cc::thread_pointer_body_build(c, ty, loc);
    /* A counted pointer has a runtime extent even if its allocation is
	   unknown. Read the sibling count at the query, not at declaration.
	   Restrict this lowering to a stable base so no operand effects are lost. */
    if (id == cc::CC_BUILTIN_DYNAMIC_OBJECT_SIZE && args->n == 2) {
        uint32_t m = args->v[0];
        cc::Value mode;
        while (AST_NODE(m)->op == cc::AST_NODE_CAST)
            m = AST_NODE(m)->a;
        if (AST_NODE(m)->op == cc::AST_NODE_MEMBER &&
            cc::type_is_pointer(c, AST_NODE(m)->ty) &&
            !cc::builtin_has_effects(c, args->v[0], true) &&
            cc::constant_eval(c, args->v[1], &mode) &&
            mode.kind == cc::CC_VALUE_INTEGER && mode.i >= 0 && mode.i <= 2) {
            uint32_t count = cc::node_member_field(c, AST_NODE(m))->counted_by;
            const cc::tag *r = &c->tags[AST_NODE(m)->b];
            for (uint32_t i = 0; count && i < r->nfield; i++) {
                if (r->f[i].name != count ||
                    !cc::type_is_integer(c, r->f[i].ty))
                    continue;
                uint32_t base = AST_NODE(m)->a;
                uint64_t size =
                    cc::type_size(c, AST_TYPE(c, AST_NODE(m)->ty)->base);
                if (!size)
                    break;
                uint32_t cnt = cc::conversion_apply(
                    c, cc::node_rvalue(c, cc::member(c, base, count, loc)),
                    c->t_size);
                return cc::node_binary_new(
                    c, lex::LEX_TOKEN_STAR, c->t_size, cnt,
                    cc::node_integer_new(c, size, c->t_size, loc), loc);
            }
        }
    }
    uint32_t n = cc::node_new(c, cc::AST_NODE_BUILTIN, ty, loc);

    AST_NODE(n)->aux = static_cast<uint16_t>(id);
    if (c->fn && (id == cc::CC_BUILTIN_OBJECT_SIZE ||
                  id == cc::CC_BUILTIN_DYNAMIC_OBJECT_SIZE))
        c->syms[c->fn].flags |= cc::AST_SYMBOL_FLAG_OBJECT_SIZE_QUERY;
    AST_NODE(n)->b = cc::id_list_freeze(c, args);
    AST_NODE(n)->c = args->n;
    return n;
}

CC_PRIVATE uint32_t builtin_offsetof_build(cc::Context *c, uint32_t loc)
{
    cc::ast_qualified_type t;
    uint32_t res;
    i128 off = 0;
    uint32_t dyn = 0; /* non-constant part (node), 0 if none */

    cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
    t = cc::type_name_parse(c);
    cc::token_expect(c, lex::LEX_TOKEN_COMMA, "','");
    for (bool first = true;; first = false) {
        if (first || cc::token_accept(c, lex::LEX_TOKEN_PERIOD)) {
            std::array<uint32_t, CC_MEMBER_FIND_DEPTH_MAX> path;
            uint32_t ti;
            int d;

            if (!cc::token_is(c, lex::LEX_TOKEN_IDENTIFIER))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            if (!cc::type_is_record(c, t)) {
                cc::report_error(c, cc::tok(c)->loc,
                                 "offsetof requires struct, union, or class "
                                 "type, '%s' invalid",
                                 cc::tyname(c, t));
                cc::next(c);
                break;
            }
            ti = AST_TYPE(c, t)->aux;
            d = cc::member_find(c, ti, cc::tok(c)->id, path.data(), 0);
            if (d < 0) {
                cc::report_error(
                    c, cc::tok(c)->loc, "no member named '%.*s' in '%s'",
                    CC_IDENTIFIER(cc::tok(c)->id), cc::tyname(c, t));
                cc::next(c);
                break;
            }
            if (c->field_uses) [[unlikely]]
                cc::field_uses_path_record(c, cc::FU_OFFSETOF, ti, path.data(),
                                           d);
            for (auto entry : common::vspan(path.data(), d)) {
                const cc::field *f = &c->tags[ti].f[entry];

                off += static_cast<i128>(f->off / 8);
                t = f->ty;
                if (cc::type_is_record(c, t))
                    ti = AST_TYPE(c, t)->aux;
            }
            cc::next(c);
        } else if (cc::token_accept(c, lex::LEX_TOKEN_LEFT_SQUARE)) {
            uint32_t ix = cc::expr(c);
            i128 k;

            cc::token_expect(c, lex::LEX_TOKEN_RIGHT_SQUARE, "']'");
            if (!cc::type_is_array(c, t)) {
                cc::report_error(
                    c, loc, "subscripted value is not an array ('%s' invalid)",
                    cc::tyname(c, t));
                break;
            }
            t = AST_TYPE(c, t)->base;
            if (cc::constant_integer(c, ix, &k)) {
                off += k * static_cast<i128>(cc::type_size(c, t));
            } else {
                uint32_t sz = cc::node_integer_new(
                    c, static_cast<i128>(cc::type_size(c, t)), c->t_size, loc);
                uint32_t term = cc::node_binary_new(
                    c, lex::LEX_TOKEN_STAR, c->t_size,
                    cc::conversion_apply(c, cc::node_rvalue(c, ix), c->t_size),
                    sz, loc);

                if (dyn) {
                    dyn = cc::node_binary_new(c, lex::LEX_TOKEN_PLUS, c->t_size,
                                              dyn, term, loc);
                } else {
                    dyn = term;
                }
            }
        } else {
            break;
        }
    }
    cc::token_expect_here(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
    res = cc::node_integer_new(c, off, c->t_size, loc);
    if (dyn)
        res = cc::node_binary_new(c, lex::LEX_TOKEN_PLUS, c->t_size, res, dyn,
                                  loc);
    return res;
}

/* a call to the library function builtin b names (its type ft) */
CC_PRIVATE uint32_t builtin_library_call_build(cc::Context *c,
                                               const cc::Builtin *b,
                                               cc::ast_qualified_type ft,
                                               cc::ast_qualified_type rt,
                                               cc::IdList *args, uint32_t loc)
{
    uint32_t s = cc::symbol_new(c, cc::AST_SYMBOL_BUILTIN, 0, ft, loc), fn, n;

    c->syms[s].val = static_cast<uint32_t>(b - cc::builtin_table_get());
    fn = cc::node_new(c, cc::AST_NODE_VARIABLE, ft, loc);
    AST_NODE(fn)->a = s;
    n = cc::node_new(c, cc::AST_NODE_CALL, rt, loc);
    AST_NODE(n)->a = cc::conversion_decay(c, fn);
    AST_NODE(n)->b = cc::id_list_freeze(c, args);
    AST_NODE(n)->c = args->n;
    return n;
}

CC_PRIVATE uint32_t builtin_call_build(cc::Context *c, const cc::Builtin *b,
                                       uint32_t loc)
{
    cc::IdList args;
    const char *signature = b->sig;
    cc::ast_qualified_type rt = cc::builtin_signature_next(c, &signature);
    bool handled;
    uint32_t math = cc::builtin_math_call_build(c, b, loc, &handled);
    if (handled)
        return math;

    if (b->body) [[unlikely]] {
        const struct cc::BodyBinding *k = cc::builtin_body_find(c, b);

        if (k) {
            cc::builtin_arguments_parse(c, &args);
            if (args.n != cc::builtin_body_arity(k)) {
                cc::builtin_arity_check(c, loc, cc::builtin_body_arity(k),
                                        &args);
                return cc::node_error_new(c, loc);
            }
            return cc::builtin_body_apply(c, k, b, args.v, args.n, loc);
        }
    }
    switch (b->id) {
    case cc::CC_BUILTIN_OS_LOG_FORMAT:
    case cc::CC_BUILTIN_OS_LOG_SIZE:
        return cc::builtin_os_log_build(c, b->id, loc);
    case cc::CC_BUILTIN_ATOMIC_LOCK_FREE:
        return cc::builtin_atomic_lock_free_build(c, b, loc);
    case cc::CC_BUILTIN_STDC_ROTL:
    case cc::CC_BUILTIN_STDC_ROTR:
        return cc::builtin_rotate_build(c, b, loc);
    case cc::CC_BUILTIN_X86_GENERIC: {
        cc::IdList operands;
        cc::builtin_arguments_parse(c, &operands);
        for (auto &operand : operands)
            operand = cc::conversion_decay(c, operand);
        return cc::x86_generic_build(c, b->name, operands.v, operands.n, loc);
    }
    case cc::CC_BUILTIN_NONDETERMINISTIC: {
        /* any value of the operand's type: its own */
        cc::IdList operands;
        cc::builtin_arguments_parse(c, &operands);
        if (operands.n != 1) {
            cc::builtin_arity_check(c, loc, 1, &operands);
            return cc::node_error_new(c, loc);
        }
        uint32_t a = cc::conversion_decay(c, operands.v[0]);
        return cc::conversion_apply(
            c, a, AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(a)->ty));
    }
    case cc::CC_BUILTIN_NONTEMPORAL_STORE:
    case cc::CC_BUILTIN_NONTEMPORAL_LOAD: {
        /* the access through the pointer; the cache hint is left out */
        bool store = b->id == cc::CC_BUILTIN_NONTEMPORAL_STORE;
        uint32_t wanted = 1;
        if (store)
            wanted = 2;
        cc::IdList operands;
        cc::builtin_arguments_parse(c, &operands);
        if (operands.n != wanted) {
            cc::builtin_arity_check(c, loc, wanted, &operands);
            return cc::node_error_new(c, loc);
        }
        uint32_t address = cc::conversion_decay(c, operands.v[wanted - 1]);
        if (!cc::type_is_pointer(c, AST_NODE(address)->ty)) {
            cc::report_error(c, loc, "'%s' needs a pointer", b->name);
            return cc::node_error_new(c, loc);
        }
        cc::ast_qualified_type t = AST_TYPE(c, AST_NODE(address)->ty)->base;
        uint32_t object = cc::node_new(c, cc::AST_NODE_DEREFERENCE, t, loc);
        AST_NODE(object)->a = address;
        AST_NODE(object)->flags = cc::AST_NODE_FLAG_LVALUE;
        if (!store)
            return cc::node_rvalue(c, object);
        uint32_t value =
            cc::conversion_apply(c, cc::conversion_decay(c, operands.v[0]),
                                 AST_QUALIFIED_TYPE_UNQUALIFIED(t));
        return cc::conversion_apply(
            c,
            cc::node_new_operands(c, cc::AST_NODE_ASSIGN, t, loc, object,
                                  value),
            cc::type_basic(cc::AST_TYPE_VOID));
    }
    case cc::CC_BUILTIN_REDUCE_ADD:
    case cc::CC_BUILTIN_REDUCE_MAX:
    case cc::CC_BUILTIN_REDUCE_MIN:
    case cc::CC_BUILTIN_REDUCE_AND:
    case cc::CC_BUILTIN_REDUCE_OR:
    case cc::CC_BUILTIN_REDUCE_XOR: {
        cc::IdList operands;
        cc::builtin_arguments_parse(c, &operands);
        if (operands.n != 1) {
            cc::builtin_arity_check(c, loc, 1, &operands);
            return cc::node_error_new(c, loc);
        }
        return cc::vector_reduce(
            c, static_cast<int>(b->id - cc::CC_BUILTIN_REDUCE_ADD),
            cc::conversion_decay(c, operands.v[0]), loc);
    }
    case cc::CC_BUILTIN_ELEMENTWISE_ABS:
        return cc::builtin_elementwise_abs_build(c, b, loc);
    case cc::CC_BUILTIN_ELEMENTWISE_MIN:
    case cc::CC_BUILTIN_ELEMENTWISE_MAX:
    case cc::CC_BUILTIN_ELEMENTWISE_ADD_SAT:
    case cc::CC_BUILTIN_ELEMENTWISE_SUB_SAT:
        return cc::builtin_elementwise_minmax_build(c, b, loc);
    case cc::CC_BUILTIN_CHOOSE_EXPR: {
        uint32_t cond, x, y;
        i128 v = 0;

        cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
        cond = cc::assignment_parse(c);
        cc::token_expect(c, lex::LEX_TOKEN_COMMA, "','");
        x = cc::assignment_parse(c);
        cc::token_expect(c, lex::LEX_TOKEN_COMMA, "','");
        y = cc::assignment_parse(c);
        cc::token_expect_here(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
        if (!cc::constant_integer(c, cc::conversion_decay(c, cond), &v))
            cc::report_error(
                c, AST_NODE(cond)->loc,
                "'__builtin_choose_expr' requires a constant expression");
        if (v) {
            return x;
        } else {
            return y;
        }
    }
    case cc::CC_BUILTIN_TYPES_COMPATIBLE: {
        cc::ast_qualified_type a, t;

        cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
        a = cc::type_name_parse(c);
        cc::token_expect(c, lex::LEX_TOKEN_COMMA, "','");
        t = cc::type_name_parse(c);
        cc::token_expect_here(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
        return cc::node_integer_new(
            c,
            cc::type_is_compatible(c, cc::type_unqualified_array(c, a),
                                   cc::type_unqualified_array(c, t)),
            cc::type_basic(cc::AST_TYPE_INT), loc);
    }
    case cc::CC_BUILTIN_OFFSETOF:
        return cc::builtin_offsetof_build(c, loc);
    case cc::CC_BUILTIN_VA_ARG: {
        uint32_t ap, n, first_bound;
        cc::ast_qualified_type t;

        cc::token_expect(c, lex::LEX_TOKEN_LEFT_PAREN, "'('");
        ap = cc::assignment_parse(c);
        cc::token_expect(c, lex::LEX_TOKEN_COMMA, "','");
        first_bound = c->nnode;
        t = cc::type_name_parse(c);
        cc::token_expect_here(c, lex::LEX_TOKEN_RIGHT_PAREN, "')'");
        n = cc::node_new(c, cc::AST_NODE_VA_ARG, t, loc);
        AST_NODE(n)->a = ap;
        return cc::vla_bounds_capture(c, t, first_bound, n, loc);
    }
    case cc::CC_BUILTIN_CONSTANT_P: {
        uint32_t n;

        c->unevaluated++, c->bcp++; /* (clang: what it names is used) */
        cc::builtin_arguments_parse(c, &args);
        c->unevaluated--, c->bcp--;
        if (args.n != 1)
            cc::builtin_arity_check(c, loc, 1, &args);
        for (auto &arg : args)
            arg = cc::conversion_decay(c, arg);
        n = cc::builtin_node_new(c, b->id, cc::type_basic(cc::AST_TYPE_INT),
                                 loc, &args);
        return n;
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
    case cc::CC_BUILTIN_ATOMIC_FETCH_NAND:
    case cc::CC_BUILTIN_ATOMIC_FETCH_MAX:
    case cc::CC_BUILTIN_ATOMIC_FETCH_MIN:
    case cc::CC_BUILTIN_ATOMIC_NAND_FETCH:
    case cc::CC_BUILTIN_ATOMIC_MAX_FETCH:
    case cc::CC_BUILTIN_ATOMIC_MIN_FETCH:
    case cc::CC_BUILTIN_ATOMIC_TEST_AND_SET:
    case cc::CC_BUILTIN_ATOMIC_CLEAR:
    case cc::CC_BUILTIN_SYNC_VAL_CAS:
    case cc::CC_BUILTIN_SYNC_BOOL_CAS:
    case cc::CC_BUILTIN_SYNC_LOCK_RELEASE:
    case cc::CC_BUILTIN_SYNC_SYNCHRONIZE:
        return cc::builtin_atomic_build(c, b, loc);
    case cc::CC_BUILTIN_COMPLEX: {
        cc::builtin_arguments_parse(c, &args);
        if (args.n != 2) {
            cc::builtin_arity_check(c, loc, 2, &args);
            return cc::node_error_new(c, loc);
        }
        for (int i = 0; i < 2; i++) {
            args.v[i] = cc::node_rvalue(c, args.v[i]);
            if (!cc::type_is_float(c, AST_NODE(args.v[i])->ty)) {
                cc::report_error(
                    c, AST_NODE(args.v[i])->loc,
                    "argument type '%s' is not a real floating point type",
                    cc::tyname(c, AST_NODE(args.v[i])->ty));
                return cc::node_error_new(c, loc);
            }
        }
        cc::ast_qualified_type t = AST_NODE(args.v[0])->ty;
        if (AST_QUALIFIED_TYPE_INDEX(cc::canon(c, t)) !=
            AST_QUALIFIED_TYPE_INDEX(cc::canon(c, AST_NODE(args.v[1])->ty))) {
            cc::report_error(
                c, loc, "arguments are of different types ('%s' vs '%s')",
                cc::tyname(c, t), cc::tyname(c, AST_NODE(args.v[1])->ty));
            return cc::node_error_new(c, loc);
        }
        /* Both arguments are evaluated even if a surrounding __real__ or
		   __imag__ expression only extracts one component. */
        uint32_t p0, p1;
        uint32_t re = cc::lowering_once(c, args.v[0], &p0),
                 im = cc::lowering_once(c, args.v[1], &p1);
        return cc::lowering_sequence(
            c, p0,
            cc::lowering_sequence(
                c, p1,
                cc::complex_node_new(c, cc::type_complex(c, t), re, im, loc)));
    }
    case cc::CC_BUILTIN_CONJ:
    case cc::CC_BUILTIN_CREAL:
    case cc::CC_BUILTIN_CIMAG: {
        cc::ast_qualified_type ct =
            cc::type_complex(c, cc::builtin_signature_type(c, b->sig[0]));
        uint32_t a;

        cc::builtin_arguments_parse(c, &args);
        if (args.n != 1) {
            cc::builtin_arity_check(c, loc, 1, &args);
            return cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT),
                                        loc);
        }
        a = cc::conversion_apply(c, cc::node_rvalue(c, args.v[0]), ct);
        if (b->id == cc::CC_BUILTIN_CONJ)
            return cc::complex_unary(c, lex::LEX_TOKEN_TILDE, a, loc);
        return cc::node_rvalue(
            c, cc::complex_part(c, a, b->id == cc::CC_BUILTIN_CIMAG));
    }
    case cc::CC_BUILTIN_CLZG:
    case cc::CC_BUILTIN_CTZG:
    case cc::CC_BUILTIN_POPCOUNTG:
        return cc::builtin_bit_count_generic(c, b->id, loc);
    case cc::CC_BUILTIN_COUNTED_BY_REF: {
        uint32_t m;

        cc::builtin_arguments_parse(c, &args);
        if (args.n) {
            m = args.v[0];
        } else {
            m = 0;
        }
        if (m && AST_NODE(m)->op == cc::AST_NODE_MEMBER &&
            cc::node_member_field(c, AST_NODE(m))->counted_by) {
            uint32_t cnt = cc::member(
                c, AST_NODE(m)->a,
                cc::node_member_field(c, AST_NODE(m))->counted_by, loc);

            return cc::address_of_build(c, cnt, loc);
        }
        return cc::cast_insert(
            c,
            cc::node_integer_new(c, 0, cc::type_basic(cc::AST_TYPE_INT), loc),
            cc::type_pointer(c, cc::type_basic(cc::AST_TYPE_VOID)),
            cc::AST_CAST_NULL_POINTER);
    }
    default:
        break;
    }
    cc::builtin_arguments_parse(c, &args);
    if (b->id == cc::CC_BUILTIN_X86_ADDCARRY)
        return cc::builtin_x86_addcarry_build(c, b, &args, loc);
    if (b->id == cc::CC_BUILTIN_VA_START &&
        !strcmp(b->name, "__builtin_c23_va_start") && args.n > 2) {
        cc::builtin_arity_check(c, loc, 2, &args);
        return cc::node_error_new(c, loc);
    }
    /* (clang's err_ms_va_start_used_in_sysv_function: the Microsoft
       va_list starts only in a function of Microsoft's convention) */
    if (b->id == cc::CC_BUILTIN_VA_START && CC_X86_64(c) && c->fn &&
        !strcmp(b->name, "__builtin_ms_va_start") &&
        cc::func_abi(c, c->syms[c->fn].ty) != cc::CC_FNABI_MS) {
        cc::report_error(
            c, loc, "'__builtin_ms_va_start' used in System V ABI function");
        return cc::node_error_new(c, loc);
    }
    {
        cc::ast_qualified_type ft = cc::builtin_type(c, b);
        const cc::ctype *f = AST_TYPE(c, ft);
        uint32_t np = f->n;

        for (uint32_t i = 0; i < args.n; i++) {
            uint32_t a = cc::conversion_decay(c, args.v[i]);

            if (i < np)
                a = cc::conversion_apply(c, a, c->params[f->aux + i]);
            else if (b->id == cc::CC_BUILTIN_LIBRARY) {
                /* the variable part of __builtin_printf and the _chk
				   forms: default argument promotions, as a call */
                a = cc::node_rvalue(c, a);
                if (AST_TYPE_KIND(c, AST_NODE(a)->ty) == cc::AST_TYPE_FLOAT)
                    a = cc::cast_insert(c, a,
                                        cc::type_basic(cc::AST_TYPE_DOUBLE),
                                        cc::AST_CAST_FLOAT_TO_FLOAT);
            }
            args.v[i] = a;
        }
        if (args.n < np ||
            (args.n > np && !(f->flags & cc::AST_TYPE_FLAG_VARIADIC)))
            cc::builtin_arity_check(c, loc, np, &args);
        if (b->id == cc::CC_BUILTIN_ARM_FP16_ADD ||
            b->id == cc::CC_BUILTIN_ARM_FP16_SUB) {
            if (c->o->target != pp::PP_LINUX_AARCH64 &&
                c->o->target != pp::PP_DARWIN) {
                cc::report_error(c, loc, "builtin '%s' requires AArch64",
                                 b->name);
                return cc::node_error_new(c, loc);
            }
            if (args.n != 2)
                return cc::node_error_new(c, loc);
            int op;
            if (b->id == cc::CC_BUILTIN_ARM_FP16_ADD) {
                op = lex::LEX_TOKEN_PLUS;
            } else {
                op = lex::LEX_TOKEN_MINUS;
            }
            return cc::node_binary_new(c, op, rt, args.v[0], args.v[1], loc);
        }
        if (b->id == cc::CC_BUILTIN_CPU_SUPPORTS ||
            b->id == cc::CC_BUILTIN_CPU_IS || b->id == cc::CC_BUILTIN_CPU_INIT)
            return cc::builtin_x86_cpu_build(c, b, &args, loc);
        if (b->id == cc::CC_BUILTIN_X86_PCMPSTR)
            return cc::builtin_x86_pcmpstr_build(c, b, &args, rt, loc);
        if (b->id == cc::CC_BUILTIN_X86_INSTRUCTION)
            return cc::builtin_x86_instruction_build(c, b, &args, rt, loc);
        if (b->id == cc::CC_BUILTIN_X86_STENCIL)
            return cc::builtin_x86_stencil_build(c, b, &args, rt, loc);
        if (b->id == cc::CC_BUILTIN_X86_SIMD)
            return cc::builtin_x86_simd_build(c, b, &args, rt, loc);
        switch (b->id) {
        case cc::CC_BUILTIN_ADD_OVERFLOW:
        case cc::CC_BUILTIN_SUB_OVERFLOW:
        case cc::CC_BUILTIN_MUL_OVERFLOW:
            if (args.n != 3 || !cc::type_is_pointer(c, AST_NODE(args.v[2])->ty))
                cc::report_error(
                    c, args.n == 3 ? AST_NODE(args.v[2])->loc : loc,
                    "result argument to overflow builtin must be a pointer to "
                    "a non-const integer type ('%s' invalid)",
                    args.n == 3 ? cc::tyname(c, AST_NODE(args.v[2])->ty)
                                : "void");
            break;
        case cc::CC_BUILTIN_LONGJMP: {
            i128 value;
            if (args.n == 2 &&
                (!cc::constant_integer(c, args.v[1], &value) || value != 1))
                cc::report_error(c, AST_NODE(args.v[1])->loc,
                                 "second argument to '__builtin_longjmp' must "
                                 "be the constant integer 1");
            break;
        }
        case cc::CC_BUILTIN_ADDC:
        case cc::CC_BUILTIN_SUBC:
            if (args.n == 4)
                args.v[3] =
                    cc::builtin_pointer_argument(c, args.v[3], rt, 3, loc);
            break;
        case cc::CC_BUILTIN_ISNAN:
        case cc::CC_BUILTIN_ISINF:
        case cc::CC_BUILTIN_ISFINITE:
        case cc::CC_BUILTIN_SIGNBIT:
        case cc::CC_BUILTIN_ISNORMAL:
        case cc::CC_BUILTIN_ISINF_SIGN:
        case cc::CC_BUILTIN_FPCLASSIFY:
            break;
        case cc::CC_BUILTIN_ISSIGNALING:
            if (args.n != 1) {
                cc::builtin_arity_check(c, loc, 1, &args);
                return cc::node_error_new(c, loc);
            }
            if (!cc::type_is_float(c, AST_NODE(args.v[0])->ty)) {
                cc::report_error(
                    c, c->prevloc,
                    "floating point classification requires argument of "
                    "floating point type (passed in '%s')",
                    cc::tyname(c, AST_NODE(args.v[0])->ty));
                return cc::node_error_new(c, loc);
            }
            break;
        }
        if (b->id == cc::CC_BUILTIN_STRLEN || b->id == cc::CC_BUILTIN_NAN ||
            b->id == cc::CC_BUILTIN_NANF || b->id == cc::CC_BUILTIN_NANS) {
            /* Fold known strings/payloads; otherwise emit the library call. */
            if (args.n != 1)
                return cc::node_error_new(c, loc);
            uint32_t n = cc::builtin_node_new(c, b->id, rt, loc, &args);
            cc::Value cv;

            if (cc::eval(c, n, &cv) && (cv.kind == cc::CC_VALUE_INTEGER ||
                                        cv.kind == cc::CC_VALUE_FLOAT))
                return n;
        }
        if (b->id == cc::CC_BUILTIN_LIBRARY && !c->o->no_builtin &&
            !cc::library_builtin_is_disabled(c->o, "strncmp", 7) &&
            !strcmp(b->name, "__builtin_strncmp")) {
            uint32_t folded = cc::builtin_strncmp_zero_fold(c, &args, loc);
            if (folded)
                return folded;
        }
        if (b->id == cc::CC_BUILTIN_LIBRARY && args.n == 1) {
            /* (__builtin_abs is computed whatever -fno-builtin says) */
            uint32_t absolute = cc::builtin_abs_build(
                c, b->name + 10, strlen(b->name + 10), args.v[0], loc);
            if (absolute)
                return absolute;
        }
        if (b->id == cc::CC_BUILTIN_LIBRARY) {
            uint32_t result = cc::builtin_fp_sign_build(
                c, b->name + 10, strlen(b->name + 10), ft, &args, loc);
            if (!result)
                result = cc::builtin_fast_math_build(
                    c, b->name + 10, strlen(b->name + 10), ft, &args, loc);
            if (result)
                return result;
        }
        if (b->id == cc::CC_BUILTIN_LIBRARY || b->id == cc::CC_BUILTIN_STRLEN ||
            b->id == cc::CC_BUILTIN_NAN || b->id == cc::CC_BUILTIN_NANF ||
            b->id == cc::CC_BUILTIN_NANS) {
            /* a call to the library function the builtin names */
            uint32_t n =
                cc::builtin_library_call_build(c, b, ft, rt, &args, loc);
            if (b->id == cc::CC_BUILTIN_LIBRARY) {
                uint32_t computed = cc::builtin_math_inline_build(
                    c, b->name + 10, strlen(b->name + 10), n, loc);
                if (computed)
                    return computed;
            }
            return n;
        }
        return cc::builtin_node_new(c, b->id, rt, loc, &args);
    }
}

} // namespace cc
