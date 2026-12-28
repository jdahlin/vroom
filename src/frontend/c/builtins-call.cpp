/* vcc front end: typing of a builtin call, cc_builtin_call_build's one switch by id; see builtin-table.c for where a builtin's other facts live */
#include <array>
#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

CC_PRIVATE uint32_t builtin_arguments_parse(cc::Context *c, cc::IdList *args)
{
    uint32_t open = cc::tok(c)->loc;

    cc::id_list_init(c, args);
    cc::token_expect(c, lex::LexTokenLeftParen, "'('");
    if (!cc::token_is(c, lex::LexTokenRightParen)) {
        do
            cc::id_list_append(args, cc::assignment_parse(c));
        while (cc::token_accept(c, lex::LexTokenComma));
    }
    c->args_rp = cc::tok(c)->loc;
    if (!cc::token_is(c, lex::LexTokenRightParen)) [[unlikely]] {
        /* clang: a call without its ')' is invalid; the last argument says so */
        if (!args->empty() && cc::node_is_error(c, (*args)[args->size() - 1]))
            cc::recovery_skip_close(c, lex::LexTokenRightParen);
        else
            cc::recovery_expect_match_fail(c, lex::LexTokenRightParen, open);
        if (!args->empty())
            (*args)[args->size() - 1] = cc::node_error_new(c, open);
        else
            cc::id_list_append(args, cc::node_error_new(c, open));
    } else {
        cc::next(c);
    }
    return args->size();
}

/* t without qualifiers, down through array element types (clang's unqualified array type) */
static cc::AstQualifiedType type_unqualified_array(cc::Context *c,
                                                   cc::AstQualifiedType t)
{
    const cc::Ctype *x = nullptr;

    t = cc::ast_type_unqualified(t);
    if (!cc::type_is_array(c, t))
        return t;
    x = cc::type_at(c, t);
    if (x->flags & cc::AstTypeFlagVla)
        return t;
    {
        cc::AstQualifiedType e = x->base, ue = cc::type_unqualified_array(c, e);
        int fl = x->flags & cc::AstTypeFlagIncomplete;

        if (ue == e) {
            return t;
        }
        return cc::type_array(c, ue, fl ? 0 : cc::type_array_length(c, t), fl);
    }
}

CC_PRIVATE uint32_t builtin_node_new(cc::Context *c, int id,
                                     cc::AstQualifiedType ty, uint32_t loc,
                                     const cc::IdList *args)
{
    if (id == cc::CcBuiltinArmRsr && args->size() == 1)
        return cc::arm_rsr_body_build(c, (*args)[0], ty, loc);
    if (id == cc::CcBuiltinThreadPointer && args->empty())
        return cc::thread_pointer_body_build(c, ty, loc);
    if (id == cc::CcBuiltinFltRounds && args->empty() &&
        cc::target_is_x86_64(c))
        return cc::flt_rounds_body_build(c, ty, loc);
    if (id == cc::CcBuiltinReadCycleCounter && args->empty())
        return cc::cycle_counter_body_build(c, ty, loc);
    /* A counted pointer has a runtime extent even if its allocation is
	   unknown. Read the sibling count at the query, not at declaration.
	   Restrict this lowering to a stable base so no operand effects are lost. */
    if (id == cc::CcBuiltinDynamicObjectSize && args->size() == 2) {
        uint32_t m = (*args)[0];
        cc::Value mode{};
        while (cc::node_at(c, m)->op == cc::AstNodeCast)
            m = cc::node_at(c, m)->a;
        if (cc::node_at(c, m)->op == cc::AstNodeMember &&
            cc::type_is_pointer(c, cc::node_at(c, m)->ty) &&
            !cc::builtin_has_effects(c, (*args)[0], true) &&
            cc::constant_eval(c, (*args)[1], &mode) &&
            mode.kind == cc::CcValueInteger && mode.i >= 0 && mode.i <= 2) {
            uint32_t count =
                cc::node_member_field(c, cc::node_at(c, m))->counted_by;
            const cc::Tag *r = &c->types.tags[cc::node_at(c, m)->b];
            for (uint32_t i = 0; count && i < r->nfield; i++) {
                if (r->f[i].name != count ||
                    !cc::type_is_integer(c, r->f[i].ty))
                    continue;
                uint32_t base = cc::node_at(c, m)->a;
                uint64_t size = cc::type_size(
                    c, cc::type_at(c, cc::node_at(c, m)->ty)->base);
                if (!size)
                    break;
                uint32_t cnt = cc::conversion_apply(
                    c, cc::node_rvalue(c, cc::member(c, base, count, loc)),
                    c->t_size);
                return cc::node_binary_new(
                    c, lex::LexTokenStar, c->t_size, cnt,
                    cc::node_integer_new(c, size, c->t_size, loc), loc);
            }
        }
    }
    uint32_t n = cc::node_new(c, cc::AstNodeBuiltin, ty, loc);

    cc::node_at(c, n)->aux = static_cast<uint16_t>(id);
    if (c->fn &&
        (id == cc::CcBuiltinObjectSize || id == cc::CcBuiltinDynamicObjectSize))
        c->syms[c->fn].flags |= cc::AstSymbolFlagObjectSizeQuery;
    cc::node_at(c, n)->b = cc::id_list_freeze(c, args);
    cc::node_at(c, n)->c = args->size();
    return n;
}

CC_PRIVATE uint32_t builtin_offsetof_build(cc::Context *c, uint32_t loc)
{
    cc::AstQualifiedType t = 0;
    uint32_t res = 0;
    I128 off = 0;
    uint32_t dyn = 0; /* non-constant part (node), 0 if none */

    cc::token_expect(c, lex::LexTokenLeftParen, "'('");
    t = cc::type_name_parse(c);
    cc::token_expect(c, lex::LexTokenComma, "','");
    for (bool first = true;; first = false) {
        if (first || cc::token_accept(c, lex::LexTokenPeriod)) {
            std::array<uint32_t, CC_MEMBER_FIND_DEPTH_MAX> path;
            uint32_t ti = 0;
            int d = 0;

            if (!cc::token_is(c, lex::LexTokenIdentifier))
                cc::report_fatal(c, cc::tok(c)->loc, "expected identifier");
            if (!cc::type_is_record(c, t)) {
                cc::report_error(c, cc::tok(c)->loc,
                                 "offsetof requires struct, union, or class "
                                 "type, '%s' invalid",
                                 cc::tyname(c, t));
                cc::next(c);
                break;
            }
            ti = cc::type_at(c, t)->aux;
            d = cc::member_find(c, ti, cc::tok(c)->id, path.data(), 0);
            if (d < 0) {
                cc::report_error(
                    c, cc::tok(c)->loc, "no member named '%.*s' in '%s'",
                    cc::identifier_length(cc::tok(c)->id),
                    cc::identifier_string(cc::tok(c)->id), cc::tyname(c, t));
                cc::next(c);
                break;
            }
            for (auto entry : common::vspan(path.data(), d)) {
                const cc::Field *f = &c->types.tags[ti].f[entry];

                off += static_cast<I128>(f->off / 8);
                t = f->ty;
                if (cc::type_is_record(c, t))
                    ti = cc::type_at(c, t)->aux;
            }
            cc::next(c);
        } else if (cc::token_accept(c, lex::LexTokenLeftSquare)) {
            uint32_t ix = cc::expr(c);
            I128 k = 0;

            cc::token_expect(c, lex::LexTokenRightSquare, "']'");
            if (!cc::type_is_array(c, t)) {
                cc::report_error(
                    c, loc, "subscripted value is not an array ('%s' invalid)",
                    cc::tyname(c, t));
                break;
            }
            t = cc::type_at(c, t)->base;
            if (cc::constant_integer(c, ix, &k)) {
                off += k * static_cast<I128>(cc::type_size(c, t));
            } else {
                uint32_t sz = cc::node_integer_new(
                    c, static_cast<I128>(cc::type_size(c, t)), c->t_size, loc);
                uint32_t term = cc::node_binary_new(
                    c, lex::LexTokenStar, c->t_size,
                    cc::conversion_apply(c, cc::node_rvalue(c, ix), c->t_size),
                    sz, loc);

                if (dyn) {
                    dyn = cc::node_binary_new(c, lex::LexTokenPlus, c->t_size,
                                              dyn, term, loc);
                } else {
                    dyn = term;
                }
            }
        } else {
            break;
        }
    }
    cc::token_expect_here(c, lex::LexTokenRightParen, "')'");
    res = cc::node_integer_new(c, off, c->t_size, loc);
    if (dyn)
        res =
            cc::node_binary_new(c, lex::LexTokenPlus, c->t_size, res, dyn, loc);
    return res;
}

/* a call to the library function builtin b names (its type ft) */
CC_PRIVATE uint32_t builtin_library_call_build(cc::Context *c,
                                               const cc::Builtin *b,
                                               cc::AstQualifiedType ft,
                                               cc::AstQualifiedType rt,
                                               cc::IdList *args, uint32_t loc)
{
    uint32_t s = cc::symbol_new(c, cc::AstSymbolBuiltin, 0, ft, loc), fn = 0,
             n = 0;

    c->syms[s].val = static_cast<uint32_t>(b - cc::builtin_table_get());
    if (!strcmp(b->name, "__builtin_abort") ||
        !strcmp(b->name, "__builtin_exit"))
        c->syms[s].flags |= cc::AstSymbolFlagNoreturn;
    fn = cc::node_new(c, cc::AstNodeVariable, ft, loc);
    cc::node_at(c, fn)->a = s;
    n = cc::node_new(c, cc::AstNodeCall, rt, loc);
    cc::node_at(c, n)->a = cc::conversion_decay(c, fn);
    cc::node_at(c, n)->b = cc::id_list_freeze(c, args);
    cc::node_at(c, n)->c = args->size();
    return n;
}

CC_PRIVATE uint32_t builtin_call_build(cc::Context *c, const cc::Builtin *b,
                                       uint32_t loc)
{
    cc::IdList args;
    const char *signature = b->sig;
    cc::AstQualifiedType rt = cc::builtin_signature_next(c, &signature);
    bool handled = false;
    uint32_t math = cc::builtin_math_call_build(c, b, loc, &handled);
    if (handled)
        return math;

    if (b->body) [[unlikely]] {
        const struct cc::BodyBinding *k = cc::builtin_body_find(c, b);

        if (k) {
            cc::builtin_arguments_parse(c, &args);
            if (args.size() != cc::builtin_body_arity(k)) {
                cc::builtin_arity_check(c, loc, cc::builtin_body_arity(k),
                                        &args);
                return cc::node_error_new(c, loc);
            }
            return cc::builtin_body_apply(c, k, b, args.data(), args.size(),
                                          loc);
        }
    }
    switch (b->id) {
    case cc::CcBuiltinOsLogFormat:
    case cc::CcBuiltinOsLogSize:
        return cc::builtin_os_log_build(c, b->id, loc);
    case cc::CcBuiltinAtomicLockFree:
        return cc::builtin_atomic_lock_free_build(c, b, loc);
    case cc::CcBuiltinStdcRotl:
    case cc::CcBuiltinStdcRotr:
        return cc::builtin_rotate_build(c, b, loc);
    case cc::CcBuiltinLaneGeneric: {
        cc::IdList operands;
        cc::builtin_arguments_parse(c, &operands);
        for (auto &operand : operands)
            operand = cc::conversion_decay(c, operand);
        return cc::lane_generic_build(c, b->name, operands.data(),
                                      operands.size(), loc);
    }
    case cc::CcBuiltinNondeterministic: {
        /* any value of the operand's type: its own */
        cc::IdList operands;
        cc::builtin_arguments_parse(c, &operands);
        if (operands.size() != 1) {
            cc::builtin_arity_check(c, loc, 1, &operands);
            return cc::node_error_new(c, loc);
        }
        uint32_t a = cc::conversion_decay(c, operands[0]);
        return cc::conversion_apply(
            c, a, cc::ast_type_unqualified(cc::node_at(c, a)->ty));
    }
    case cc::CcBuiltinNontemporalStore:
    case cc::CcBuiltinNontemporalLoad: {
        /* the access through the pointer; the cache hint is left out */
        bool store = b->id == cc::CcBuiltinNontemporalStore;
        uint32_t wanted = 1;
        if (store)
            wanted = 2;
        cc::IdList operands;
        cc::builtin_arguments_parse(c, &operands);
        if (operands.size() != wanted) {
            cc::builtin_arity_check(c, loc, wanted, &operands);
            return cc::node_error_new(c, loc);
        }
        uint32_t address = cc::conversion_decay(c, operands[wanted - 1]);
        if (!cc::type_is_pointer(c, cc::node_at(c, address)->ty)) {
            cc::report_error(c, loc, "'%s' needs a pointer", b->name);
            return cc::node_error_new(c, loc);
        }
        cc::AstQualifiedType t =
            cc::type_at(c, cc::node_at(c, address)->ty)->base;
        uint32_t object = cc::node_new(c, cc::AstNodeDereference, t, loc);
        cc::node_at(c, object)->a = address;
        cc::node_at(c, object)->flags = cc::AstNodeFlagLvalue;
        if (!store)
            return cc::node_rvalue(c, object);
        uint32_t value =
            cc::conversion_apply(c, cc::conversion_decay(c, operands[0]),
                                 cc::ast_type_unqualified(t));
        return cc::conversion_apply(
            c,
            cc::node_new_operands(c, cc::AstNodeAssign, t, loc, object, value),
            cc::type_basic(cc::AstTypeVoid));
    }
    case cc::CcBuiltinReduceAdd:
    case cc::CcBuiltinReduceMax:
    case cc::CcBuiltinReduceMin:
    case cc::CcBuiltinReduceAnd:
    case cc::CcBuiltinReduceOr:
    case cc::CcBuiltinReduceXor: {
        cc::IdList operands;
        cc::builtin_arguments_parse(c, &operands);
        if (operands.size() != 1) {
            cc::builtin_arity_check(c, loc, 1, &operands);
            return cc::node_error_new(c, loc);
        }
        return cc::vector_reduce(
            c, static_cast<int>(b->id - cc::CcBuiltinReduceAdd),
            cc::conversion_decay(c, operands[0]), loc);
    }
    case cc::CcBuiltinElementwiseAbs:
        return cc::builtin_elementwise_abs_build(c, b, loc);
    case cc::CcBuiltinElementwiseMin:
    case cc::CcBuiltinElementwiseMax:
    case cc::CcBuiltinElementwiseAddSat:
    case cc::CcBuiltinElementwiseSubSat:
        return cc::builtin_elementwise_minmax_build(c, b, loc);
    case cc::CcBuiltinChooseExpr: {
        uint32_t cond = 0, x = 0, y = 0;
        I128 v = 0;

        cc::token_expect(c, lex::LexTokenLeftParen, "'('");
        cond = cc::assignment_parse(c);
        cc::token_expect(c, lex::LexTokenComma, "','");
        x = cc::assignment_parse(c);
        cc::token_expect(c, lex::LexTokenComma, "','");
        y = cc::assignment_parse(c);
        cc::token_expect_here(c, lex::LexTokenRightParen, "')'");
        if (!cc::constant_integer(c, cc::conversion_decay(c, cond), &v))
            cc::report_error(
                c, cc::node_at(c, cond)->loc,
                "'__builtin_choose_expr' requires a constant expression");
        if (v) {
            return x;
        }
        return y;
    }
    case cc::CcBuiltinTypesCompatible: {
        cc::AstQualifiedType a = 0, t = 0;

        cc::token_expect(c, lex::LexTokenLeftParen, "'('");
        a = cc::type_name_parse(c);
        cc::token_expect(c, lex::LexTokenComma, "','");
        t = cc::type_name_parse(c);
        cc::token_expect_here(c, lex::LexTokenRightParen, "')'");
        return cc::node_integer_new(
            c,
            cc::type_is_compatible(c, cc::type_unqualified_array(c, a),
                                   cc::type_unqualified_array(c, t)),
            cc::type_basic(cc::AstTypeInt), loc);
    }
    case cc::CcBuiltinOffsetof:
        return cc::builtin_offsetof_build(c, loc);
    case cc::CcBuiltinVaArg: {
        uint32_t ap = 0, n = 0, first_bound = 0;
        cc::AstQualifiedType t = 0;

        cc::token_expect(c, lex::LexTokenLeftParen, "'('");
        ap = cc::assignment_parse(c);
        cc::token_expect(c, lex::LexTokenComma, "','");
        first_bound = c->nnode;
        t = cc::type_name_parse(c);
        cc::token_expect_here(c, lex::LexTokenRightParen, "')'");
        n = cc::node_new(c, cc::AstNodeVaArg, t, loc);
        cc::node_at(c, n)->a = ap;
        return cc::vla_bounds_capture(c, t, first_bound, n, loc);
    }
    case cc::CcBuiltinConstantP: {
        uint32_t n = 0;

        c->unevaluated++, c->bcp++; /* (clang: what it names is used) */
        cc::builtin_arguments_parse(c, &args);
        c->unevaluated--, c->bcp--;
        if (args.size() != 1)
            cc::builtin_arity_check(c, loc, 1, &args);
        for (auto &arg : args)
            arg = cc::conversion_decay(c, arg);
        n = cc::builtin_node_new(c, b->id, cc::type_basic(cc::AstTypeInt), loc,
                                 &args);
        return n;
    }
    case cc::CcBuiltinAtomicLoadN:
    case cc::CcBuiltinAtomicStoreN:
    case cc::CcBuiltinAtomicExchangeN:
    case cc::CcBuiltinAtomicCmpxchgN:
    case cc::CcBuiltinAtomicLoad:
    case cc::CcBuiltinAtomicStore:
    case cc::CcBuiltinAtomicExchange:
    case cc::CcBuiltinAtomicCmpxchg:
    case cc::CcBuiltinAtomicFetchAdd:
    case cc::CcBuiltinAtomicFetchSub:
    case cc::CcBuiltinAtomicFetchAnd:
    case cc::CcBuiltinAtomicFetchOr:
    case cc::CcBuiltinAtomicFetchXor:
    case cc::CcBuiltinAtomicAddFetch:
    case cc::CcBuiltinAtomicSubFetch:
    case cc::CcBuiltinAtomicAndFetch:
    case cc::CcBuiltinAtomicOrFetch:
    case cc::CcBuiltinAtomicXorFetch:
    case cc::CcBuiltinAtomicFetchNand:
    case cc::CcBuiltinAtomicFetchMax:
    case cc::CcBuiltinAtomicFetchMin:
    case cc::CcBuiltinAtomicNandFetch:
    case cc::CcBuiltinAtomicMaxFetch:
    case cc::CcBuiltinAtomicMinFetch:
    case cc::CcBuiltinAtomicTestAndSet:
    case cc::CcBuiltinAtomicClear:
    case cc::CcBuiltinSyncValCas:
    case cc::CcBuiltinSyncBoolCas:
    case cc::CcBuiltinSyncLockRelease:
    case cc::CcBuiltinSyncSynchronize:
        return cc::builtin_atomic_build(c, b, loc);
    case cc::CcBuiltinComplex: {
        cc::builtin_arguments_parse(c, &args);
        if (args.size() != 2) {
            cc::builtin_arity_check(c, loc, 2, &args);
            return cc::node_error_new(c, loc);
        }
        for (int i = 0; i < 2; i++) {
            args[i] = cc::node_rvalue(c, args[i]);
            if (!cc::type_is_float(c, cc::node_at(c, args[i])->ty)) {
                cc::report_error(
                    c, cc::node_at(c, args[i])->loc,
                    "argument type '%s' is not a real floating point type",
                    cc::tyname(c, cc::node_at(c, args[i])->ty));
                return cc::node_error_new(c, loc);
            }
        }
        cc::AstQualifiedType t = cc::node_at(c, args[0])->ty;
        if (cc::ast_type_index(cc::canon(c, t)) !=
            cc::ast_type_index(cc::canon(c, cc::node_at(c, args[1])->ty))) {
            cc::report_error(
                c, loc, "arguments are of different types ('%s' vs '%s')",
                cc::tyname(c, t), cc::tyname(c, cc::node_at(c, args[1])->ty));
            return cc::node_error_new(c, loc);
        }
        /* Both arguments are evaluated even if a surrounding __real__ or
		   __imag__ expression only extracts one component. */
        uint32_t p0 = 0, p1 = 0;
        uint32_t re = cc::lowering_once(c, args[0], &p0),
                 im = cc::lowering_once(c, args[1], &p1);
        return cc::lowering_sequence(
            c, p0,
            cc::lowering_sequence(
                c, p1,
                cc::complex_node_new(c, cc::type_complex(c, t), re, im, loc)));
    }
    case cc::CcBuiltinConj:
    case cc::CcBuiltinCreal:
    case cc::CcBuiltinCimag: {
        cc::AstQualifiedType ct =
            cc::type_complex(c, cc::builtin_signature_type(c, b->sig[0]));
        uint32_t a = 0;

        cc::builtin_arguments_parse(c, &args);
        if (args.size() != 1) {
            cc::builtin_arity_check(c, loc, 1, &args);
            return cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt),
                                        loc);
        }
        a = cc::conversion_apply(c, cc::node_rvalue(c, args[0]), ct);
        if (b->id == cc::CcBuiltinConj)
            return cc::complex_unary(c, lex::LexTokenTilde, a, loc);
        return cc::node_rvalue(
            c, cc::complex_part(c, a, b->id == cc::CcBuiltinCimag));
    }
    case cc::CcBuiltinClzg:
    case cc::CcBuiltinCtzg:
    case cc::CcBuiltinPopcountg:
        return cc::builtin_bit_count_generic(c, b->id, loc);
    case cc::CcBuiltinCountedByRef: {
        uint32_t m = 0;

        cc::builtin_arguments_parse(c, &args);
        if (!args.empty()) {
            m = args[0];
        } else {
            m = 0;
        }
        if (m && cc::node_at(c, m)->op == cc::AstNodeMember &&
            cc::node_member_field(c, cc::node_at(c, m))->counted_by) {
            uint32_t cnt = cc::member(
                c, cc::node_at(c, m)->a,
                cc::node_member_field(c, cc::node_at(c, m))->counted_by, loc);

            return cc::address_of_build(c, cnt, loc);
        }
        return cc::cast_insert(
            c, cc::node_integer_new(c, 0, cc::type_basic(cc::AstTypeInt), loc),
            cc::type_pointer(c, cc::type_basic(cc::AstTypeVoid)),
            cc::AstCastNullPointer);
    }
    default:
        break;
    }
    cc::builtin_arguments_parse(c, &args);
    if (b->id == cc::CcBuiltinX86Addcarry)
        return cc::builtin_x86_addcarry_build(c, b, &args, loc);
    /* MSVC's __va_start takes the va_list's address: the operand is the list itself */
    if (!strcmp(b->name, "__va_start") && !args.empty() &&
        c->nodes[args[0]].op == cc::AstNodeAddress)
        args[0] = c->nodes[args[0]].a;
    if (b->id == cc::CcBuiltinVaStart &&
        !strcmp(b->name, "__builtin_c23_va_start") && args.size() > 2) {
        cc::builtin_arity_check(c, loc, 2, &args);
        return cc::node_error_new(c, loc);
    }
    /* (the code generator knows this va_list on x86-64 alone: elsewhere it
       would copy and read the target's own) */
    if (!cc::target_is_x86_64(c) && !strncmp(b->name, "__builtin_ms_va_", 16)) {
        cc::report_error(c, loc, "'%s' is supported for x86-64 only", b->name);
        return cc::node_error_new(c, loc);
    }
    /* (clang's err_ms_va_start_used_in_sysv_function: the Microsoft
       va_list starts only in a function of Microsoft's convention) */
    if (b->id == cc::CcBuiltinVaStart && c->fn &&
        !strcmp(b->name, "__builtin_ms_va_start") &&
        cc::func_abi(c, c->syms[c->fn].ty) != cc::CcFnabiMs) {
        cc::report_error(
            c, loc, "'__builtin_ms_va_start' used in System V ABI function");
        return cc::node_error_new(c, loc);
    }
    {
        cc::AstQualifiedType ft = cc::builtin_type(c, b);
        const cc::Ctype *f = cc::type_at(c, ft);
        uint32_t np = f->n;

        for (uint32_t i = 0; i < args.size(); i++) {
            uint32_t a = cc::conversion_decay(c, args[i]);

            if (i < np)
                a = cc::conversion_apply(c, a, c->types.params[f->aux + i]);
            else if (b->id == cc::CcBuiltinLibrary) {
                /* the variable part of __builtin_printf and the _chk
				   forms: default argument promotions, as a call */
                a = cc::node_rvalue(c, a);
                if (cc::type_kind(c, cc::node_at(c, a)->ty) == cc::AstTypeFloat)
                    a = cc::cast_insert(c, a, cc::type_basic(cc::AstTypeDouble),
                                        cc::AstCastFloatToFloat);
            }
            args[i] = a;
        }
        if (args.size() < np ||
            (args.size() > np && !(f->flags & cc::AstTypeFlagVariadic)))
            cc::builtin_arity_check(c, loc, np, &args);
        if (b->id == cc::CcBuiltinArmFp16Add ||
            b->id == cc::CcBuiltinArmFp16Sub) {
            if (c->o->target != pp::PpLinuxAarch64 &&
                c->o->target != pp::PpDarwin) {
                cc::report_error(c, loc, "builtin '%s' requires AArch64",
                                 b->name);
                return cc::node_error_new(c, loc);
            }
            if (args.size() != 2)
                return cc::node_error_new(c, loc);
            int op = 0;
            if (b->id == cc::CcBuiltinArmFp16Add) {
                op = lex::LexTokenPlus;
            } else {
                op = lex::LexTokenMinus;
            }
            return cc::node_binary_new(c, op, rt, args[0], args[1], loc);
        }
        if (b->id == cc::CcBuiltinCpuSupports || b->id == cc::CcBuiltinCpuIs ||
            b->id == cc::CcBuiltinCpuInit)
            return cc::builtin_x86_cpu_build(c, b, &args, loc);
        if (b->id == cc::CcBuiltinX86Pcmpstr)
            return cc::builtin_x86_pcmpstr_build(c, b, &args, rt, loc);
        if (b->id == cc::CcBuiltinX86Instruction)
            return cc::builtin_x86_instruction_build(c, b, &args, rt, loc);
        if (b->id == cc::CcBuiltinWasm)
            return cc::builtin_wasm_build(c, b, &args, rt, loc);
        if (b->id == cc::CcBuiltinWasmFunctionTest)
            return cc::builtin_wasm_function_test_build(c, &args, rt, loc);
        if (b->id == cc::CcBuiltinX86Stencil)
            return cc::builtin_x86_stencil_build(c, b, &args, rt, loc);
        if (b->id == cc::CcBuiltinX86Simd)
            return cc::builtin_x86_simd_build(c, b, &args, rt, loc);
        switch (b->id) {
        case cc::CcBuiltinAddOverflow:
        case cc::CcBuiltinSubOverflow:
        case cc::CcBuiltinMulOverflow:
            if (args.size() != 3 ||
                !cc::type_is_pointer(c, cc::node_at(c, args[2])->ty))
                cc::report_error(
                    c, args.size() == 3 ? cc::node_at(c, args[2])->loc : loc,
                    "result argument to overflow builtin must be a pointer to "
                    "a non-const integer type ('%s' invalid)",
                    args.size() == 3
                        ? cc::tyname(c, cc::node_at(c, args[2])->ty)
                        : "void");
            break;
        case cc::CcBuiltinLongjmp: {
            I128 value = 0;
            if (args.size() == 2 &&
                (!cc::constant_integer(c, args[1], &value) || value != 1))
                cc::report_error(c, cc::node_at(c, args[1])->loc,
                                 "second argument to '__builtin_longjmp' must "
                                 "be the constant integer 1");
            break;
        }
        case cc::CcBuiltinAddc:
        case cc::CcBuiltinSubc:
            if (args.size() == 4)
                args[3] = cc::builtin_pointer_argument(c, args[3], rt, 3, loc);
            break;
        case cc::CcBuiltinIsnan:
        case cc::CcBuiltinIsinf:
        case cc::CcBuiltinIsfinite:
        case cc::CcBuiltinSignbit:
        case cc::CcBuiltinIsnormal:
        case cc::CcBuiltinIsinfSign:
        case cc::CcBuiltinFpclassify:
            break;
        case cc::CcBuiltinIssignaling:
            if (args.size() != 1) {
                cc::builtin_arity_check(c, loc, 1, &args);
                return cc::node_error_new(c, loc);
            }
            if (!cc::type_is_float(c, cc::node_at(c, args[0])->ty)) {
                cc::report_error(
                    c, c->prevloc,
                    "floating point classification requires argument of "
                    "floating point type (passed in '%s')",
                    cc::tyname(c, cc::node_at(c, args[0])->ty));
                return cc::node_error_new(c, loc);
            }
            break;
        }
        if (b->id == cc::CcBuiltinStrlen || b->id == cc::CcBuiltinNan ||
            b->id == cc::CcBuiltinNanf || b->id == cc::CcBuiltinNans) {
            /* Fold known strings/payloads; otherwise emit the library call. */
            if (args.size() != 1)
                return cc::node_error_new(c, loc);
            uint32_t n = cc::builtin_node_new(c, b->id, rt, loc, &args);
            cc::Value cv{};

            if (cc::eval(c, n, &cv) &&
                (cv.kind == cc::CcValueInteger || cv.kind == cc::CcValueFloat))
                return n;
        }
        if (b->id == cc::CcBuiltinLibrary && !c->o->no_builtin &&
            !cc::library_builtin_is_disabled(c->o, "strncmp", 7) &&
            !strcmp(b->name, "__builtin_strncmp")) {
            uint32_t folded = cc::builtin_strncmp_zero_fold(c, &args, loc);
            if (folded)
                return folded;
        }
        if (b->id == cc::CcBuiltinLibrary && args.size() == 1) {
            /* (__builtin_abs is computed whatever -fno-builtin says) */
            uint32_t absolute = cc::builtin_abs_build(
                c, b->name + 10, strlen(b->name + 10), args[0], loc);
            if (absolute)
                return absolute;
        }
        if (b->id == cc::CcBuiltinLibrary) {
            uint32_t result = cc::builtin_fp_sign_build(
                c, b->name + 10, strlen(b->name + 10), ft, &args, loc);
            if (!result)
                result = cc::builtin_fast_math_build(
                    c, b->name + 10, strlen(b->name + 10), ft, &args, loc);
            if (result)
                return result;
        }
        if (b->id == cc::CcBuiltinLibrary || b->id == cc::CcBuiltinStrlen ||
            b->id == cc::CcBuiltinNan || b->id == cc::CcBuiltinNanf ||
            b->id == cc::CcBuiltinNans) {
            /* a call to the library function the builtin names */
            return cc::builtin_library_call_build(c, b, ft, rt, &args, loc);
        }
        return cc::builtin_node_new(c, b->id, rt, loc, &args);
    }
}

} // namespace cc
