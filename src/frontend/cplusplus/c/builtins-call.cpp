/* vcc front end: typing of a builtin call, cc_builtin_call_build's one switch by id; see builtin-table.c for where a builtin's other facts live */
module;

#include <array>
#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

uint32_t builtin_arguments_parse(Context *c, IdList *args)
{
    uint32_t open = tok(c)->loc;

    id_list_init(c, args);
    token_expect(c, lex::LexTokenLeftParen, "'('");
    if (!token_is(c, lex::LexTokenRightParen)) {
        do
            id_list_append(args, assignment_parse(c));
        while (token_accept(c, lex::LexTokenComma));
    }
    c->args_rp = tok(c)->loc;
    if (!token_is(c, lex::LexTokenRightParen)) [[unlikely]] {
        /* clang: a call without its ')' is invalid; the last argument says so */
        if (!args->empty() && node_is_error(c, (*args)[args->size() - 1]))
            recovery_skip_close(c, lex::LexTokenRightParen);
        else
            recovery_expect_match_fail(c, lex::LexTokenRightParen, open);
        if (!args->empty())
            (*args)[args->size() - 1] = node_error_new(c, open);
        else
            id_list_append(args, node_error_new(c, open));
    } else {
        next(c);
    }
    return args->size();
}

/* t without qualifiers, down through array element types (clang's unqualified array type) */
static AstQualifiedType type_unqualified_array(Context *c, AstQualifiedType t)
{

    t = ast_type_unqualified(t);
    if (!type_is_array(c, t))
        return t;
    const Ctype *x = type_at(c, t);
    if (x->flags & AstTypeFlagVla)
        return t;
    {
        AstQualifiedType e = x->base, ue = type_unqualified_array(c, e);
        int fl = x->flags & AstTypeFlagIncomplete;

        if (ue == e) {
            return t;
        }
        return type_array(c, ue, fl ? 0 : type_array_length(c, t), fl);
    }
}

uint32_t builtin_node_new(Context *c, BuiltinId id, AstQualifiedType ty,
                          uint32_t loc, const IdList *args)
{
    if (id == BuiltinId::ArmRsr && args->size() == 1)
        return arm_rsr_body_build(c, (*args)[0], ty, loc);
    if (id == BuiltinId::ThreadPointer && args->empty())
        return thread_pointer_body_build(c, ty, loc);
    if (id == BuiltinId::FltRounds && args->empty() && target_is_x86_64(c))
        return flt_rounds_body_build(c, ty, loc);
    if (id == BuiltinId::ReadCycleCounter && args->empty())
        return cycle_counter_body_build(c, ty, loc);
    /* A counted pointer has a runtime extent even if its allocation is
	   unknown. Read the sibling count at the query, not at declaration.
	   Restrict this lowering to a stable base so no operand effects are lost. */
    if (id == BuiltinId::DynamicObjectSize && args->size() == 2) {
        uint32_t m = (*args)[0];
        Value mode{};
        while (node_at(c, m)->op == AstNodeKind::Cast)
            m = node_at(c, m)->a;
        if (node_at(c, m)->op == AstNodeKind::Member &&
            type_is_pointer(c, node_at(c, m)->ty) &&
            !builtin_has_effects(c, (*args)[0], true) &&
            constant_eval(c, (*args)[1], &mode) &&
            mode.kind == ValueKind::Integer && mode.i >= 0 && mode.i <= 2) {
            uint32_t count = node_member_field(c, node_at(c, m))->counted_by;
            const Tag *r = &c->types.tags[node_at(c, m)->b];
            for (uint32_t i = 0; count && i < r->nfield; i++) {
                if (r->f[i].name != count || !type_is_integer(c, r->f[i].ty))
                    continue;
                uint32_t base = node_at(c, m)->a;
                uint64_t size =
                    type_size(c, type_at(c, node_at(c, m)->ty)->base);
                if (!size)
                    break;
                uint32_t cnt = conversion_apply(
                    c, node_rvalue(c, member(c, base, count, loc)), c->t_size);
                return node_binary_new(
                    c, lex::LexTokenStar, c->t_size, cnt,
                    node_integer_new(c, size, c->t_size, loc), loc);
            }
        }
    }
    uint32_t n = node_new(c, AstNodeKind::Builtin, ty, loc);

    node_at(c, n)->aux = static_cast<uint16_t>(id);
    if (c->fn &&
        (id == BuiltinId::ObjectSize || id == BuiltinId::DynamicObjectSize))
        c->syms[c->fn].flags |= AstSymbolFlagObjectSizeQuery;
    node_at(c, n)->b = id_list_freeze(c, args);
    node_at(c, n)->c = args->size();
    return n;
}

uint32_t builtin_offsetof_build(Context *c, uint32_t loc)
{
    I128 off = 0;
    uint32_t dyn = 0; /* non-constant part (node), 0 if none */

    token_expect(c, lex::LexTokenLeftParen, "'('");
    AstQualifiedType t = type_name_parse(c);
    token_expect(c, lex::LexTokenComma, "','");
    for (bool first = true;; first = false) {
        if (first || token_accept(c, lex::LexTokenPeriod)) {
            std::array<uint32_t, CC_MEMBER_FIND_DEPTH_MAX> path;

            if (!token_is(c, lex::LexTokenIdentifier))
                report_fatal(c, tok(c)->loc, "expected identifier");
            if (!type_is_record(c, t)) {
                report_error(c, tok(c)->loc,
                             "offsetof requires struct, union, or class "
                             "type, '%s' invalid",
                             tyname(c, t));
                next(c);
                break;
            }
            uint32_t ti = type_at(c, t)->aux;
            int d = member_find(c, ti, tok(c)->id, path.data(), 0);
            if (d < 0) {
                report_error(c, tok(c)->loc, "no member named '%.*s' in '%s'",
                             identifier_length(tok(c)->id),
                             identifier_string(tok(c)->id), tyname(c, t));
                next(c);
                break;
            }
            for (auto entry : common::vspan(path.data(), d)) {
                const Field *f = &c->types.tags[ti].f[entry];

                off += static_cast<I128>(f->off / 8);
                t = f->ty;
                if (type_is_record(c, t))
                    ti = type_at(c, t)->aux;
            }
            next(c);
        } else if (token_accept(c, lex::LexTokenLeftSquare)) {
            uint32_t ix = expr(c);
            I128 k = 0;

            token_expect(c, lex::LexTokenRightSquare, "']'");
            if (!type_is_array(c, t)) {
                report_error(c, loc,
                             "subscripted value is not an array ('%s' invalid)",
                             tyname(c, t));
                break;
            }
            t = type_at(c, t)->base;
            if (constant_integer(c, ix, &k)) {
                off += k * static_cast<I128>(type_size(c, t));
            } else {
                uint32_t sz = node_integer_new(
                    c, static_cast<I128>(type_size(c, t)), c->t_size, loc);
                uint32_t term = node_binary_new(
                    c, lex::LexTokenStar, c->t_size,
                    conversion_apply(c, node_rvalue(c, ix), c->t_size), sz,
                    loc);

                if (dyn) {
                    dyn = node_binary_new(c, lex::LexTokenPlus, c->t_size, dyn,
                                          term, loc);
                } else {
                    dyn = term;
                }
            }
        } else {
            break;
        }
    }
    token_expect_here(c, lex::LexTokenRightParen, "')'");
    uint32_t res = node_integer_new(c, off, c->t_size, loc);
    if (dyn)
        res = node_binary_new(c, lex::LexTokenPlus, c->t_size, res, dyn, loc);
    return res;
}

/* a call to the library function builtin b names (its type ft) */
uint32_t builtin_library_call_build(Context *c, const Builtin *b,
                                    AstQualifiedType ft, AstQualifiedType rt,
                                    IdList *args, uint32_t loc)
{
    uint32_t s = symbol_new(c, AstSymbolKind::Builtin, 0, ft, loc), fn = 0,
             n = 0;

    c->syms[s].val = static_cast<uint32_t>(b - builtin_table_get());
    if (!strcmp(b->name, "__builtin_abort") ||
        !strcmp(b->name, "__builtin_exit"))
        c->syms[s].flags |= AstSymbolFlagNoreturn;
    fn = node_new(c, AstNodeKind::Variable, ft, loc);
    node_at(c, fn)->a = s;
    n = node_new(c, AstNodeKind::Call, rt, loc);
    node_at(c, n)->a = conversion_decay(c, fn);
    node_at(c, n)->b = id_list_freeze(c, args);
    node_at(c, n)->c = args->size();
    return n;
}

/* the table's signature of the builtin is clang's: its arguments are
   converted as a call's.  (An instruction's says only how wide a vector is,
   and a va_list's type depends on the target.) */
static bool builtin_is_prototyped(BuiltinId id)
{
    switch (id) {
    case BuiltinId::AddOverflow:
    case BuiltinId::SubOverflow:
    case BuiltinId::MulOverflow:
    case BuiltinId::ClassifyType:
    case BuiltinId::Library:
    case BuiltinId::Alloca:
    case BuiltinId::AllocaUninitialized:
    case BuiltinId::Strlen:
    case BuiltinId::Nan:
    case BuiltinId::Nanf:
    case BuiltinId::Nans:
    case BuiltinId::Clz:
    case BuiltinId::Clzl:
    case BuiltinId::Clzll:
    case BuiltinId::Ctz:
    case BuiltinId::Ctzl:
    case BuiltinId::Ctzll:
    case BuiltinId::Popcount:
    case BuiltinId::Popcountl:
    case BuiltinId::Popcountll:
    case BuiltinId::Bswap16:
    case BuiltinId::Bswap32:
    case BuiltinId::Bswap64:
    case BuiltinId::Expect:
    case BuiltinId::ExpectProb:
    case BuiltinId::ObjectSize:
    case BuiltinId::DynamicObjectSize:
    case BuiltinId::Prefetch:
    case BuiltinId::AssumeAligned:
    case BuiltinId::ReturnAddress:
    case BuiltinId::FrameAddress:
        return true;
    default:
        return false;
    }
}

/* The argument (`written`: not converted yet, as an alignment is looked at)
   shall be a constant, which the builtin takes
   (frontend/builtin-arguments.h); false: an error was reported */
bool constant_argument_check(Context *c, const Builtin *b, uint32_t at,
                             uint32_t argument, bool written, uint32_t loc)
{
    using Kind = frontend::ConstantArgumentKind;
    const auto *asked = frontend::constant_argument(b->name, at);
    if (!asked || node_is_error(c, argument) ||
        written != (asked->kind == Kind::Alignment))
        return true;
    const diag::Span range = node_range(c, argument);
    const diag::Spans ranges = common::vspan(&range, 1);
    Value value{};
    const bool constant = constant_eval(c, argument, &value);
    if (asked->kind == Kind::Probability) {
        if (!constant || value.kind != ValueKind::Float)
            report(c, "error", range.b, ranges, {}, "%s",
                   frontend::probability_not_constant);
        else if (const double p = value.f; !(p >= 0 && p <= 1))
            report(c, "error", range.b, ranges, {}, "%s",
                   frontend::probability_out_of_range);
        else
            return true;
        return false;
    }
    if (!constant || value.kind != ValueKind::Integer) {
        report(c, "error", loc, ranges, {},
               "argument to '%s' must be a constant integer", b->name);
        return false;
    }
    if (asked->kind == Kind::Alignment) {
        const char *fault = frontend::alignment_fault(
            *asked, static_cast<common::UInt128>(value.i));
        if (fault)
            report(c, "error", loc, ranges, {}, "%s", fault);
        return !fault;
    }
    if (value.i >= 0 && value.i <= asked->limit)
        return true;
    report(c, "error", loc, ranges, {},
           "argument value %lld is outside the valid range [0, %u]",
           static_cast<long long>(value.i), asked->limit);
    return false;
}

/* isnan and the like of one floating-point value, isgreater and the like of
   two of which one is floating-point, an overflow builtin's three: clang's
   errors, false */
static bool arithmetic_arguments_check(Context *c, const Builtin *b,
                                       const IdList &args, uint32_t loc)
{
    const char *classes =
        "floating point classification requires argument of floating point "
        "type (passed in '%s')";
    switch (b->id) {
    case BuiltinId::Isnan:
    case BuiltinId::Isinf:
    case BuiltinId::Isfinite:
    case BuiltinId::Signbit:
    case BuiltinId::Isnormal:
    case BuiltinId::IsinfSign:
    case BuiltinId::Issignaling: {
        if (args.size() != 1) {
            builtin_arity_check(c, loc, 1, &args);
            return false;
        }
        const AstQualifiedType t = node_at(c, args[0])->ty;
        if (!type_is_float(c, t))
            report_error(c, node_range(c, args[0]).b, classes, tyname(c, t));
        return type_is_float(c, t);
    }
    case BuiltinId::Isgreater:
    case BuiltinId::Isgreaterequal:
    case BuiltinId::Isless:
    case BuiltinId::Islessequal:
    case BuiltinId::Islessgreater:
    case BuiltinId::Isunordered: {
        if (args.size() != 2) {
            builtin_arity_check(c, loc, 2, &args);
            return false;
        }
        AstQualifiedType l = node_at(c, args[0])->ty;
        AstQualifiedType r = node_at(c, args[1])->ty;
        const bool arithmetic =
            type_is_arithmetic(c, l) && type_is_arithmetic(c, r);
        if (arithmetic && (type_is_float(c, l) || type_is_float(c, r)))
            return true;
        if (arithmetic)
            l = r = type_arithmetic_conversion(c, l, r);
        const diag::Span range = {.b = node_range(c, args[0]).b,
                                  .e = node_range(c, args[1]).e};
        report(c, "error", range.b, common::vspan(&range, 1), {},
               "ordered compare requires two args of floating point type "
               "('%s' and '%s')",
               tyname(c, l), tyname(c, r));
        return false;
    }
    case BuiltinId::AddOverflow:
    case BuiltinId::SubOverflow:
    case BuiltinId::MulOverflow: {
        if (b->sig[1] != '.') /* (of given types: converted to them) */
            return true;
        if (args.size() != 3) {
            builtin_arity_check(c, loc, 3, &args);
            return false;
        }
        for (uint32_t i = 0; i < 2; i++) {
            const AstQualifiedType t = node_at(c, args[i])->ty;
            if (type_is_integer(c, t))
                continue;
            report_error(c, node_range(c, args[i]).b,
                         "operand argument to overflow builtin must be an "
                         "integer type ('%s' invalid)",
                         tyname(c, t));
            return false;
        }
        const AstQualifiedType t = node_at(c, args[2])->ty;
        AstQualifiedType object = 0;
        if (type_is_pointer(c, t))
            object = type_at(c, t)->base;
        if (object && type_is_integer(c, object) &&
            !(ast_type_qualifiers(object) & AstQualifierConst))
            return true;
        report_error(c, node_range(c, args[2]).b,
                     "result argument to overflow builtin must be a pointer to "
                     "a non-const integer type ('%s' invalid)",
                     tyname(c, t));
        return false;
    }
    default:
        return true;
    }
}

uint32_t builtin_call_build(Context *c, const Builtin *b, uint32_t loc)
{
    IdList args;
    const char *signature = b->sig;
    AstQualifiedType rt = builtin_signature_next(c, &signature);
    bool handled = false;
    uint32_t math = builtin_math_call_build(c, b, loc, &handled);
    if (handled)
        return math;

    if (b->body) [[unlikely]] {
        const frontend::BodyBinding *k = builtin_body_find(c, b);

        if (k) {
            builtin_arguments_parse(c, &args);
            if (args.size() != builtin_body_arity(k)) {
                builtin_arity_check(c, loc, builtin_body_arity(k), &args);
                return node_error_new(c, loc);
            }
            return builtin_body_apply(c, k, b, args.data(), args.size(), loc);
        }
    }
    switch (b->id) {
    case BuiltinId::OsLogFormat:
    case BuiltinId::OsLogSize:
        return builtin_os_log_build(c, b->id, loc);
    case BuiltinId::AtomicLockFree:
        return builtin_atomic_lock_free_build(c, b, loc);
    case BuiltinId::StdcRotl:
    case BuiltinId::StdcRotr:
        return builtin_rotate_build(c, b, loc);
    case BuiltinId::LaneGeneric: {
        IdList operands;
        builtin_arguments_parse(c, &operands);
        for (auto &operand : operands)
            operand = conversion_decay(c, operand);
        return lane_generic_build(c, b->name, operands.data(), operands.size(),
                                  loc);
    }
    case BuiltinId::Nondeterministic: {
        /* any value of the operand's type: its own */
        IdList operands;
        builtin_arguments_parse(c, &operands);
        if (operands.size() != 1) {
            builtin_arity_check(c, loc, 1, &operands);
            return node_error_new(c, loc);
        }
        uint32_t a = conversion_decay(c, operands[0]);
        return conversion_apply(c, a, ast_type_unqualified(node_at(c, a)->ty));
    }
    case BuiltinId::NontemporalStore:
    case BuiltinId::NontemporalLoad: {
        /* the access through the pointer; the cache hint is left out */
        bool store = b->id == BuiltinId::NontemporalStore;
        uint32_t wanted = 1;
        if (store)
            wanted = 2;
        IdList operands;
        builtin_arguments_parse(c, &operands);
        if (operands.size() != wanted) {
            builtin_arity_check(c, loc, wanted, &operands);
            return node_error_new(c, loc);
        }
        uint32_t address = conversion_decay(c, operands[wanted - 1]);
        if (!type_is_pointer(c, node_at(c, address)->ty)) {
            report_error(c, loc, "'%s' needs a pointer", b->name);
            return node_error_new(c, loc);
        }
        AstQualifiedType t = type_at(c, node_at(c, address)->ty)->base;
        uint32_t object = node_new(c, AstNodeKind::Dereference, t, loc);
        node_at(c, object)->a = address;
        node_at(c, object)->flags = AstNodeFlagLvalue;
        if (!store)
            return node_rvalue(c, object);
        uint32_t value = conversion_apply(c, conversion_decay(c, operands[0]),
                                          ast_type_unqualified(t));
        return conversion_apply(
            c, node_new_operands(c, AstNodeKind::Assign, t, loc, object, value),
            type_basic(AstTypeKind::Void));
    }
    case BuiltinId::ReduceAdd:
    case BuiltinId::ReduceMax:
    case BuiltinId::ReduceMin:
    case BuiltinId::ReduceAnd:
    case BuiltinId::ReduceOr:
    case BuiltinId::ReduceXor: {
        IdList operands;
        builtin_arguments_parse(c, &operands);
        if (operands.size() != 1) {
            builtin_arity_check(c, loc, 1, &operands);
            return node_error_new(c, loc);
        }
        return vector_reduce(c, static_cast<int>(b->id - BuiltinId::ReduceAdd),
                             conversion_decay(c, operands[0]), loc);
    }
    case BuiltinId::ElementwiseAbs:
        return builtin_elementwise_abs_build(c, b, loc);
    case BuiltinId::ElementwiseMin:
    case BuiltinId::ElementwiseMax:
    case BuiltinId::ElementwiseAddSat:
    case BuiltinId::ElementwiseSubSat:
        return builtin_elementwise_minmax_build(c, b, loc);
    case BuiltinId::ChooseExpr: {
        uint32_t cond = 0, x = 0, y = 0;
        I128 v = 0;

        token_expect(c, lex::LexTokenLeftParen, "'('");
        cond = assignment_parse(c);
        token_expect(c, lex::LexTokenComma, "','");
        x = assignment_parse(c);
        token_expect(c, lex::LexTokenComma, "','");
        y = assignment_parse(c);
        token_expect_here(c, lex::LexTokenRightParen, "')'");
        if (!constant_integer(c, conversion_decay(c, cond), &v))
            report_error(
                c, node_at(c, cond)->loc,
                "'__builtin_choose_expr' requires a constant expression");
        if (v) {
            return x;
        }
        return y;
    }
    case BuiltinId::TypesCompatible: {
        AstQualifiedType a = 0, t = 0;

        token_expect(c, lex::LexTokenLeftParen, "'('");
        a = type_name_parse(c);
        token_expect(c, lex::LexTokenComma, "','");
        t = type_name_parse(c);
        token_expect_here(c, lex::LexTokenRightParen, "')'");
        return node_integer_new(
            c,
            type_is_compatible(c, type_unqualified_array(c, a),
                               type_unqualified_array(c, t)),
            type_basic(AstTypeKind::Int), loc);
    }
    /* clang's number of lanes of a vector's type or of an expression's, which
       is not evaluated */
    case BuiltinId::VectorElements: {
        AstQualifiedType of = 0;
        token_expect(c, lex::LexTokenLeftParen, "'('");
        if (token_is_type_start(c, tok(c))) {
            of = type_name_parse(c);
        } else {
            c->unevaluated++;
            of = node_at(c, expr(c))->ty;
            c->unevaluated--;
        }
        token_expect_here(c, lex::LexTokenRightParen, "')'");
        if (!type_is_vector(c, of)) {
            report_error(c, loc,
                         "argument to __builtin_vectorelements must be of "
                         "vector type");
            return node_error_new(c, loc);
        }
        return node_integer_new(c, vector_lanes(c, of),
                                builtin_signature_type(c, b->sig[0]), loc);
    }
    case BuiltinId::Offsetof:
        return builtin_offsetof_build(c, loc);
    case BuiltinId::VaArg: {
        uint32_t ap = 0, n = 0, first_bound = 0;

        token_expect(c, lex::LexTokenLeftParen, "'('");
        ap = assignment_parse(c);
        token_expect(c, lex::LexTokenComma, "','");
        first_bound = c->nnode;
        AstQualifiedType t = type_name_parse(c);
        token_expect_here(c, lex::LexTokenRightParen, "')'");
        n = node_new(c, AstNodeKind::VaArg, t, loc);
        node_at(c, n)->a = ap;
        return vla_bounds_capture(c, t, first_bound, n, loc);
    }
    case BuiltinId::ConstantP: {

        c->unevaluated++, c->bcp++; /* (clang: what it names is used) */
        builtin_arguments_parse(c, &args);
        c->unevaluated--, c->bcp--;
        if (args.size() != 1)
            builtin_arity_check(c, loc, 1, &args);
        for (auto &arg : args)
            arg = conversion_decay(c, arg);
        uint32_t n = builtin_node_new(c, b->id, type_basic(AstTypeKind::Int),
                                      loc, &args);
        return n;
    }
    case BuiltinId::AtomicLoadN:
    case BuiltinId::AtomicStoreN:
    case BuiltinId::AtomicExchangeN:
    case BuiltinId::AtomicCmpxchgN:
    case BuiltinId::AtomicLoad:
    case BuiltinId::AtomicStore:
    case BuiltinId::AtomicExchange:
    case BuiltinId::AtomicCmpxchg:
    case BuiltinId::AtomicFetchAdd:
    case BuiltinId::AtomicFetchSub:
    case BuiltinId::AtomicFetchAnd:
    case BuiltinId::AtomicFetchOr:
    case BuiltinId::AtomicFetchXor:
    case BuiltinId::AtomicAddFetch:
    case BuiltinId::AtomicSubFetch:
    case BuiltinId::AtomicAndFetch:
    case BuiltinId::AtomicOrFetch:
    case BuiltinId::AtomicXorFetch:
    case BuiltinId::AtomicFetchNand:
    case BuiltinId::AtomicFetchMax:
    case BuiltinId::AtomicFetchMin:
    case BuiltinId::AtomicNandFetch:
    case BuiltinId::AtomicMaxFetch:
    case BuiltinId::AtomicMinFetch:
    case BuiltinId::AtomicTestAndSet:
    case BuiltinId::AtomicClear:
    case BuiltinId::SyncValCas:
    case BuiltinId::SyncBoolCas:
    case BuiltinId::SyncLockRelease:
    case BuiltinId::SyncSynchronize:
        return builtin_atomic_build(c, b, loc);
    case BuiltinId::Complex: {
        builtin_arguments_parse(c, &args);
        if (args.size() != 2) {
            builtin_arity_check(c, loc, 2, &args);
            return node_error_new(c, loc);
        }
        for (int i = 0; i < 2; i++) {
            args[i] = node_rvalue(c, args[i]);
            if (!type_is_float(c, node_at(c, args[i])->ty)) {
                report_error(
                    c, node_at(c, args[i])->loc,
                    "argument type '%s' is not a real floating point type",
                    tyname(c, node_at(c, args[i])->ty));
                return node_error_new(c, loc);
            }
        }
        AstQualifiedType t = node_at(c, args[0])->ty;
        if (ast_type_index(canon(c, t)) !=
            ast_type_index(canon(c, node_at(c, args[1])->ty))) {
            report_error(c, loc,
                         "arguments are of different types ('%s' vs '%s')",
                         tyname(c, t), tyname(c, node_at(c, args[1])->ty));
            return node_error_new(c, loc);
        }
        /* Both arguments are evaluated even if a surrounding __real__ or
		   __imag__ expression only extracts one component. */
        uint32_t p0 = 0, p1 = 0;
        uint32_t re = lowering_once(c, args[0], &p0),
                 im = lowering_once(c, args[1], &p1);
        return lowering_sequence(
            c, p0,
            lowering_sequence(
                c, p1, complex_node_new(c, type_complex(c, t), re, im, loc)));
    }
    case BuiltinId::Conj:
    case BuiltinId::Creal:
    case BuiltinId::Cimag: {
        AstQualifiedType ct =
            type_complex(c, builtin_signature_type(c, b->sig[0]));

        builtin_arguments_parse(c, &args);
        if (args.size() != 1) {
            builtin_arity_check(c, loc, 1, &args);
            return node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc);
        }
        uint32_t a = conversion_apply(c, node_rvalue(c, args[0]), ct);
        if (b->id == BuiltinId::Conj)
            return complex_unary(c, lex::LexTokenTilde, a, loc);
        return node_rvalue(c, complex_part(c, a, b->id == BuiltinId::Cimag));
    }
    case BuiltinId::AlignUp:
    case BuiltinId::AlignDown:
    case BuiltinId::IsAligned:
        return builtin_align_build(c, b, loc);
    case BuiltinId::Launder:
    case BuiltinId::ClearPadding:
    case BuiltinId::AddressOf:
    case BuiltinId::FunctionStart:
        return builtin_object_pointer_build(c, b, loc);
    case BuiltinId::Masked:
        return builtin_masked_build(c, b, loc);
    case BuiltinId::DumpStruct:
        return builtin_dump_struct_build(c, loc);
    case BuiltinId::Clzg:
    case BuiltinId::Ctzg:
    case BuiltinId::Popcountg:
        return builtin_bit_count_generic(c, b->id, loc);
    case BuiltinId::CountedByRef: {

        builtin_arguments_parse(c, &args);
        uint32_t m = !args.empty() ? args[0] : 0;
        if (m && node_at(c, m)->op == AstNodeKind::Member &&
            node_member_field(c, node_at(c, m))->counted_by) {
            uint32_t cnt =
                member(c, node_at(c, m)->a,
                       node_member_field(c, node_at(c, m))->counted_by, loc);

            return address_of_build(c, cnt, loc);
        }
        return cast_insert(
            c, node_integer_new(c, 0, type_basic(AstTypeKind::Int), loc),
            type_pointer(c, type_basic(AstTypeKind::Void)),
            AstCastKind::NullPointer);
    }
    default:
        break;
    }
    builtin_arguments_parse(c, &args);
    if (b->id == BuiltinId::X86Addcarry)
        return builtin_x86_addcarry_build(c, b, &args, loc);
    /* MSVC's __va_start takes the va_list's address: the operand is the list itself */
    if (!strcmp(b->name, "__va_start") && !args.empty() &&
        c->nodes[args[0]].op == AstNodeKind::Address)
        args[0] = c->nodes[args[0]].a;
    if (b->id == BuiltinId::VaStart &&
        !strcmp(b->name, "__builtin_c23_va_start") && args.size() > 2) {
        builtin_arity_check(c, loc, 2, &args);
        return node_error_new(c, loc);
    }
    /* (the code generator knows this va_list on x86-64 alone: elsewhere it
       would copy and read the target's own) */
    if (!target_is_x86_64(c) && !strncmp(b->name, "__builtin_ms_va_", 16)) {
        report_error(c, loc, "'%s' is supported for x86-64 only", b->name);
        return node_error_new(c, loc);
    }
    /* (clang's err_ms_va_start_used_in_sysv_function: the Microsoft
       va_list starts only in a function of Microsoft's convention) */
    if (b->id == BuiltinId::VaStart && c->fn &&
        !strcmp(b->name, "__builtin_ms_va_start") &&
        func_abi(c, c->syms[c->fn].ty) != FunctionAbi::Ms) {
        report_error(c, loc,
                     "'__builtin_ms_va_start' used in System V ABI function");
        return node_error_new(c, loc);
    }
    {
        AstQualifiedType ft = builtin_type(c, b);
        const Ctype *f = type_at(c, ft);
        uint32_t np = f->n;

        for (uint32_t i = 0; i < args.size(); i++) {
            uint32_t a = conversion_decay(c, args[i]);

            if (!constant_argument_check(c, b, i, a, true, loc))
                return node_error_new(c, loc);
            if (i < np && builtin_is_prototyped(b->id)) {
                /* as a call's */
                c->cv_fn = 0;
                c->cv_arg = i;
                c->cv_callee = loc;
                a = conversion_apply_as(c, a, c->types.params[f->aux + i],
                                        ConversionContext::Argument, loc);
                if (node_is_error(c, a))
                    return node_error_new(c, loc);
            } else if (i < np)
                a = conversion_apply(c, a, c->types.params[f->aux + i]);
            else if (b->id == BuiltinId::Library) {
                /* the variable part of __builtin_printf and the _chk
				   forms: default argument promotions, as a call */
                a = node_rvalue(c, a);
                if (type_kind(c, node_at(c, a)->ty) == AstTypeKind::Float)
                    a = cast_insert(c, a, type_basic(AstTypeKind::Double),
                                    AstCastKind::FloatToFloat);
            }
            args[i] = a;
        }
        if (b->id == BuiltinId::ClassifyType && args.size() != 1)
            builtin_arity_check(c, loc, 1, &args);
        if (b->id == BuiltinId::Prefetch && args.empty())
            builtin_arity_check(c, loc, 1, &args, "at least ");
        else if (args.size() < np && f->flags & AstTypeFlagVariadic)
            builtin_arity_check(c, loc, np, &args, "at least ");
        else if (args.size() != np && !(f->flags & AstTypeFlagVariadic))
            builtin_arity_check(c, loc, np, &args);
        if (b->id == BuiltinId::Prefetch && args.size() > 3)
            builtin_arity_check(c, loc, 3, &args, "at most ");
        for (uint32_t i = 0; i < args.size(); i++)
            if (!constant_argument_check(c, b, i, args[i], false, loc))
                return node_error_new(c, loc);
        if ((b->id == BuiltinId::Alloca ||
             b->id == BuiltinId::AllocaUninitialized) &&
            np == 2 && args.size() == 2)
            return builtin_alloca_aligned_build(c, b, args.data(), loc);
        /* (__builtin_sadd_overflow and its like: int, int, int *) */
        if ((b->id == BuiltinId::AddOverflow ||
             b->id == BuiltinId::SubOverflow ||
             b->id == BuiltinId::MulOverflow) &&
            b->sig[1] != '.') {
            if (args.size() != 3) {
                builtin_arity_check(c, loc, 3, &args);
                return node_error_new(c, loc);
            }
            args[2] = builtin_pointer_argument(
                c, args[2], builtin_signature_type(c, b->sig[1]), 2, loc);
            if (node_is_error(c, args[2]))
                return node_error_new(c, loc);
        }
        if (!arithmetic_arguments_check(c, b, args, loc))
            return node_error_new(c, loc);
        if (b->id == BuiltinId::ArmFp16Add || b->id == BuiltinId::ArmFp16Sub) {
            if (!pp::target_is_arm64(c->o->target)) {
                report_error(c, loc, "builtin '%s' requires AArch64", b->name);
                return node_error_new(c, loc);
            }
            if (args.size() != 2)
                return node_error_new(c, loc);
            int op = b->id == BuiltinId::ArmFp16Add ? lex::LexTokenPlus
                                                    : lex::LexTokenMinus;
            return node_binary_new(c, op, rt, args[0], args[1], loc);
        }
        if (b->id == BuiltinId::CpuSupports || b->id == BuiltinId::CpuIs ||
            b->id == BuiltinId::CpuInit)
            return builtin_x86_cpu_build(c, b, &args, loc);
        if (b->id == BuiltinId::X86Pcmpstr)
            return builtin_x86_pcmpstr_build(c, b, &args, rt, loc);
        if (b->id == BuiltinId::X86Instruction)
            return builtin_x86_instruction_build(c, b, &args, rt, loc);
        if (b->id == BuiltinId::Wasm)
            return builtin_wasm_build(c, b, &args, rt, loc);
        if (b->id == BuiltinId::WasmFunctionTest)
            return builtin_wasm_function_test_build(c, &args, rt, loc);
        if (b->id == BuiltinId::X86Stencil)
            return builtin_x86_stencil_build(c, b, &args, rt, loc);
        if (b->id == BuiltinId::X86Simd)
            return builtin_x86_simd_build(c, b, &args, rt, loc);
        switch (b->id) {
        case BuiltinId::Longjmp: {
            I128 value = 0;
            if (args.size() == 2 &&
                (!constant_integer(c, args[1], &value) || value != 1))
                report_error(c, node_at(c, args[1])->loc,
                             "second argument to '__builtin_longjmp' must "
                             "be the constant integer 1");
            break;
        }
        case BuiltinId::Addc:
        case BuiltinId::Subc:
            if (args.size() == 4)
                args[3] = builtin_pointer_argument(c, args[3], rt, 3, loc);
            break;
        default:
            break;
        }
        if (b->id == BuiltinId::Strlen || b->id == BuiltinId::Nan ||
            b->id == BuiltinId::Nanf || b->id == BuiltinId::Nans) {
            /* Fold known strings/payloads; otherwise emit the library call. */
            if (args.size() != 1)
                return node_error_new(c, loc);
            uint32_t n = builtin_node_new(c, b->id, rt, loc, &args);
            Value cv{};

            if (eval(c, n, &cv) &&
                (cv.kind == ValueKind::Integer || cv.kind == ValueKind::Float))
                return n;
        }
        if (b->id == BuiltinId::Library && !c->o->no_builtin &&
            !library_builtin_is_disabled(c->o, "strncmp", 7) &&
            !strcmp(b->name, "__builtin_strncmp")) {
            uint32_t folded = builtin_strncmp_zero_fold(c, &args, loc);
            if (folded)
                return folded;
        }
        if (b->id == BuiltinId::Library && args.size() == 1) {
            /* (__builtin_abs is computed whatever -fno-builtin says) */
            uint32_t absolute = builtin_abs_build(
                c, b->name + 10, strlen(b->name + 10), args[0], loc);
            if (absolute)
                return absolute;
        }
        if (b->id == BuiltinId::Library) {
            uint32_t result = builtin_fp_sign_build(
                c, b->name + 10, strlen(b->name + 10), ft, &args, loc);
            if (!result)
                result = builtin_fast_math_build(
                    c, b->name + 10, strlen(b->name + 10), ft, &args, loc);
            if (result)
                return result;
        }
        if (b->id == BuiltinId::Library || b->id == BuiltinId::Strlen ||
            b->id == BuiltinId::Nan || b->id == BuiltinId::Nanf ||
            b->id == BuiltinId::Nans) {
            /* a call to the library function the builtin names */
            return builtin_library_call_build(c, b, ft, rt, &args, loc);
        }
        return builtin_node_new(c, b->id, rt, loc, &args);
    }
}

} // namespace cc

} // extern "C++"
