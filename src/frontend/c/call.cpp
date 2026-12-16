/* vcc front end: function calls: argument checks, overload choice at the call, rewrites of library calls */
#include <array>
#include "common/attributes.h"
#include "cc-internal.h"

namespace cc
{

/* clang's -Wnonnull: a null pointer constant passed for a nonnull parameter */
static void call_nonnull_check(cc::Context *c, uint32_t fs,
                               cc::AstQualifiedType ft, const uint32_t *args,
                               uint32_t n)
{
    const cc::Sym *y = &c->syms[fs];
    uint32_t all = 0;
    if (y->attrs) {
        all = c->attr[y->attrs].nonnull;
    } else {
        all = 0;
    }
    uint32_t call_end =
        c->prevloc; /* ')': where clang points for a plain nonnull */
    const cc::Ctype *f = AST_TYPE(c, ft);

    if (!all && !y->psyms)
        return;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p = 0;
        if (y->psyms && i < f->n) {
            p = c->lists[y->psyms - 1 + i];
        } else {
            p = 0;
        }
        bool pn = p && (c->syms[p].flags & cc::AstSymbolFlagNonnull),
             idx = i < 31 && (all >> (i + 1) & 1);
        bool any = (all & 1) && i < f->n &&
                   cc::type_is_pointer(c, c->types.params[f->aux + i]);
        cc::Value cv;

        if (!pn && !idx && !any)
            continue;
        if (!cc::type_is_pointer(c, AST_NODE(args[i])->ty) ||
            !cc::constant_eval(c, args[i], &cv) ||
            cv.kind != cc::CcValueInteger || cv.i)
            continue;
        {
            pp::DiagSpan r = cc::node_range(c, args[i]);

            if (cc::report_runtime_is_quiet(
                    c)) /* (clang: DiagRuntimeBehavior, at the body's end) */
                continue;
            uint32_t selected = 0;
            if (pn || idx) {
                selected = r.b;
            } else {
                selected = call_end;
            }
            cc::report_runtime_defer(
                c, "nonnull", nullptr, selected, &r, 1, nullptr, 0,
                "null passed to a callee that requires a non-null argument");
        }
    }
}

CC_PRIVATE VNOINLINE uint32_t call(cc::Context *c, uint32_t fn, uint32_t loc)
{
    uint32_t callee = 0;
    cc::IdList args{};
    cc::AstQualifiedType ft = 0;
    const cc::Ctype *f = nullptr;
    uint32_t n = 0, fmt = 0;
    std::array<cc::AstQualifiedType, 64> aty;
    std::array<uint32_t, 64> atd;
    bool have_args = false;
    unsigned aflags = 0; /* the arguments' NF_* together */

    if (AST_NODE(fn)->op == cc::AstNodeVariable &&
        (c->syms[AST_NODE(fn)->a].flags & cc::AstSymbolFlagOverload) &&
        c->syms[AST_NODE(fn)->a].kind == cc::AstSymbolFunction) {
        uint32_t s = 0;

        cc::builtin_arguments_parse(c, &args);
        have_args = true;
        s = cc::overload_pick(c, AST_NODE(fn)->a, &args, loc);
        AST_NODE(fn)->a = s;
        AST_NODE(fn)->ty = c->syms[s].ty;
        if (c->syms[s].flags & cc::AstSymbolFlagDeprecated) [[unlikely]]
            cc::deprecated_use_report(c, AST_NODE(fn)->loc, c->syms[s].name,
                                      &c->attr[c->syms[s].attrs],
                                      c->syms[s].loc);
        if (!c->unevaluated)
            c->syms[s].flags |= cc::AstSymbolFlagUsed;
        c->syms[s].flags |= cc::AstSymbolFlagReferenced;
    }
    if (AST_NODE_IS_ERROR(fn))
        [[unlikely]] { /* an invalid declaration (or expression): silent */
        if (!have_args)
            cc::builtin_arguments_parse(c, &args);
        return cc::node_error_new(c, loc);
    }
    fn = cc::node_rvalue(c, fn);
    callee = fn;
    ft = AST_NODE(fn)->ty;
    if (!cc::type_is_pointer(c, ft) ||
        !cc::type_is_function(c, AST_TYPE(c, ft)->base)) {
        pp::DiagSpan r = cc::node_range(c, fn);

        cc::report(
            c, "error", loc, &r, 1, nullptr, 0,
            "called object type '%s' is not a function or function pointer",
            cc::tyname(c, ft));
        if (!have_args)
            cc::builtin_arguments_parse(c, &args);
        return cc::node_error_new(c, loc);
    }
    ft = AST_TYPE(c, ft)->base;
    f = AST_TYPE(c, ft);
    if (!have_args)
        cc::builtin_arguments_parse(c, &args);
    f = AST_TYPE(c, ft);
    while (AST_NODE(callee)->op == cc::AstNodeCast && !c->span[callee].e)
        callee = AST_NODE(callee)->a;
    if (!(f->flags & cc::AstTypeFlagNoPrototype)) {
        if (args.n < f->n ||
            (args.n > f->n && !(f->flags & cc::AstTypeFlagVariadic))) {
            for (uint32_t i = 0; i < args.n; i++)
                if (AST_NODE_IS_ERROR(
                        args.v
                            [i])) /* clang: no count check on an invalid argument list */
                    return cc::node_error_new(c, loc);
            const char *v = nullptr;
            if (f->flags & cc::AstTypeFlagVariadic) {
                v = "at least ";
            } else {
                v = "";
            }
            uint32_t fs = AST_NODE(callee)->op == cc::AstNodeVariable &&
                                  c->syms[AST_NODE(callee)->a].kind ==
                                      cc::AstSymbolFunction
                              ? AST_NODE(callee)->a
                              : 0;
            uint32_t p1 = 0;
            if (fs && c->syms[fs].psyms && f->n == 1) {
                p1 = c->lists[c->syms[fs].psyms - 1];
            } else {
                p1 = 0;
            }
            pp::DiagSpan cr = cc::node_range(c, callee);

            if (p1 && !c->syms[p1].name)
                p1 = 0;
            if (args.n < f->n) {
                if (p1)
                    cc::report(c, "error", c->prevloc, &cr, 1, nullptr, 0,
                               "too few arguments to function call, single "
                               "argument '%.*s' was not specified",
                               CC_IDENTIFIER(c->syms[p1].name));
                else
                    cc::report(
                        c, "error", c->prevloc, &cr, 1, nullptr, 0,
                        "too few arguments to function call, %sexpected %u, "
                        "have %u",
                        v, f->n, args.n);
            } else {
                std::array<pp::DiagSpan, 2> r = {
                    cr,
                    {.b = cc::node_range(c, args.v[f->n]).b,
                     .e = cc::node_range(c, args.v[args.n - 1]).e}};

                if (p1)
                    cc::report(c, "error", r[1].b, r.data(), 2, nullptr, 0,
                               "too many arguments to function call, expected "
                               "single argument '%.*s', have %u arguments",
                               CC_IDENTIFIER(c->syms[p1].name), args.n);
                else
                    cc::report(
                        c, "error", r[1].b, r.data(), 2, nullptr, 0,
                        "too many arguments to function call, expected %u, "
                        "have %u",
                        f->n, args.n);
            }
            if (fs) {
                const cc::Sym *y = &c->syms[fs];
                pp::DiagSpan pr = {.b = y->plb, .e = y->ple};
                size_t len = 0;
                const char *t = nullptr;
                if (y->ple > y->plb) {
                    t = pp::source_text(c->p, y->plb, y->ple, &len);
                } else {
                    t = nullptr;
                }

                if (t) {
                    while (len && (t[len - 1] == ' ' || t[len - 1] == '\t' ||
                                   t[len - 1] == '\n'))
                        len--;
                    pr.e = pr.b + static_cast<uint32_t>(len);
                }
                cc::report(c, "note", y->loc, &pr, t && len ? 1 : 0, nullptr, 0,
                           "'%.*s' declared here", CC_IDENTIFIER(y->name));
            }
            return cc::node_error_new(
                c, loc); /* clang: the arguments are not converted */
        }
    }
    {
        uint32_t fs =
            AST_NODE(callee)->op == cc::AstNodeVariable &&
                    c->syms[AST_NODE(callee)->a].kind == cc::AstSymbolFunction
                ? AST_NODE(callee)->a
                : 0;

        if (fs && cc::format_check_attribute(c, fs) && args.n <= 64 &&
            !c->unevaluated) {
            fmt = fs;
        } else {
            fmt = 0;
        }
    }
    for (uint32_t i = 0; i < args.n; i++) {
        uint32_t a = args.v[i];

        f = AST_TYPE(c, ft);
        if (fmt) {
            int k = AST_TYPE_KIND(c, AST_NODE(a)->ty);

            if (k == cc::AstTypeArray) {
                atd[i] = 0;
            } else {
                atd[i] = cc::typedef_sugar_expression(c, a);
            }
            aty[i] =
                cc::node_bitfield(c, a) ? 0
                : k == cc::AstTypeArray
                    ? cc::type_pointer(c, AST_TYPE(c, AST_NODE(a)->ty)->base)
                : k == cc::AstTypeFunction
                    ? 0
                    : AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(a)->ty);
        }
        if (!(f->flags & cc::AstTypeFlagNoPrototype) && i < f->n) {
            c->cv_fn = AST_NODE(callee)->op == cc::AstNodeVariable &&
                               c->syms[AST_NODE(callee)->a].kind ==
                                   cc::AstSymbolFunction
                           ? AST_NODE(callee)->a
                           : 0;
            c->cv_arg = i;
            c->cv_callee = cc::node_range(c, callee).b;
            a = cc::conversion_apply_as(
                c, cc::conversion_decay(c, a),
                AST_QUALIFIED_TYPE_UNQUALIFIED(c->types.params[f->aux + i]),
                cc::CcConversionContextArgument,
                loc); /* (clang: the parameter type without its top-level qualifiers) */
            c->cv_fn = 0;
        } else {
            /* default argument promotions */
            a = cc::node_rvalue(c, a);
            if (!(AST_NODE(a)->flags & cc::AstNodeFlagError) &&
                !cc::type_complete(c, AST_NODE(a)->ty)) {
                pp::DiagSpan r = cc::node_range(c, a);

                cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                           "argument type '%s' is incomplete",
                           cc::tyname(c, AST_NODE(a)->ty));
                cc::report_forward_note(c, AST_NODE(a)->ty);
                a = cc::node_error_new(c, AST_NODE(a)->loc);
            }
            if (AST_TYPE_KIND(c, AST_NODE(a)->ty) == cc::AstTypeFloat)
                a = cc::cast_insert(c, a, cc::type_basic(cc::AstTypeDouble),
                                    cc::AstCastFloatToFloat);
        }
        args.v[i] = a;
        aflags |= AST_NODE(a)->flags;
    }
    if (AST_NODE(callee)->op == cc::AstNodeVariable &&
        c->syms[AST_NODE(callee)->a].kind == cc::AstSymbolFunction &&
        !c->unevaluated)
        cc::call_nonnull_check(c, AST_NODE(callee)->a, ft, args.v, args.n);
    if (fmt)
        cc::format_check(c, fmt, args.v, aty.data(), atd.data(), args.n);
    if (!c->o->no_builtin &&
        !cc::library_builtin_is_disabled(c->o, "strncmp", 7) && args.n == 3 &&
        AST_NODE(callee)->op == cc::AstNodeVariable &&
        c->syms[AST_NODE(callee)->a].kind == cc::AstSymbolFunction &&
        (c->syms[AST_NODE(callee)->a].flags & cc::AstSymbolFlagGlobal) &&
        c->syms[AST_NODE(callee)->a].sc != cc::AstStorageStatic &&
        !(c->syms[AST_NODE(callee)->a].attrs &&
          c->attr[c->syms[AST_NODE(callee)->a].attrs].asmname)) {
        int nl = 0;
        const char *nm =
            cc::identifier_name(c->syms[AST_NODE(callee)->a].name, &nl);
        if (nl == 7 && !memcmp(nm, "strncmp", 7) && f->n == 3 &&
            !(f->flags &
              (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) &&
            cc::type_is_compatible(
                c, ft, cc::builtin_signature_function_type(c, "iSSz"))) {
            uint32_t folded = cc::builtin_strncmp_zero_fold(c, &args, loc);
            if (folded)
                return folded;
        }
    }
    if (!c->o->no_builtin && AST_NODE(callee)->op == cc::AstNodeVariable &&
        c->syms[AST_NODE(callee)->a].kind == cc::AstSymbolFunction) {
        const cc::Sym *y = &c->syms[AST_NODE(callee)->a];
        if ((y->flags & cc::AstSymbolFlagGlobal) &&
            y->sc != cc::AstStorageStatic &&
            !(y->attrs && c->attr[y->attrs].asmname) && !c->in_musttail &&
            !cc::library_builtin_is_disabled(
                c->o, cc::identifier_string(y->name),
                static_cast<size_t>(cc::identifier_length(y->name)))) {
            uint32_t result = cc::builtin_fp_sign_build(
                c, cc::identifier_string(y->name),
                static_cast<size_t>(cc::identifier_length(y->name)), ft, &args,
                loc);
            if (!result)
                result = cc::builtin_fast_math_build(
                    c, cc::identifier_string(y->name),
                    static_cast<size_t>(cc::identifier_length(y->name)), ft,
                    &args, loc);
            if (result) {
                AST_NODE(result)->flags |= aflags & cc::AstNodeFlagError;
                return result;
            }
        }
    }
    if (!c->o->no_builtin && args.n == 1 &&
        AST_NODE(callee)->op == cc::AstNodeVariable &&
        c->syms[AST_NODE(callee)->a].kind == cc::AstSymbolFunction &&
        (c->syms[AST_NODE(callee)->a].flags & cc::AstSymbolFlagGlobal) &&
        c->syms[AST_NODE(callee)->a].sc != cc::AstStorageStatic &&
        !(c->syms[AST_NODE(callee)->a].attrs &&
          c->attr[c->syms[AST_NODE(callee)->a].attrs].asmname) &&
        !cc::library_builtin_is_disabled(
            c->o, cc::identifier_string(c->syms[AST_NODE(callee)->a].name),
            static_cast<size_t>(
                cc::identifier_length(c->syms[AST_NODE(callee)->a].name)))) {
        /* clang: abs, labs and llabs declared with their library types are builtins (inline) */
        int nl = 0, k = AST_TYPE_KIND(c, AST_TYPE(c, ft)->base);
        const char *nm =
            cc::identifier_name(c->syms[AST_NODE(callee)->a].name, &nl);

        if (f->n == 1 && AST_TYPE_KIND(c, c->types.params[f->aux]) == k) {
            uint32_t absolute = cc::builtin_abs_build(
                c, nm, static_cast<size_t>(nl), args.v[0], loc);
            if (absolute)
                return absolute;
        }
        if (k == cc::AstTypeDouble && f->n == 1 &&
            !(f->flags &
              (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) &&
            AST_TYPE_KIND(c, c->types.params[f->aux]) == cc::AstTypeDouble &&
            c->syms[AST_NODE(callee)->a].sc != cc::AstStorageStatic) {
            uint32_t narrowed = cc::builtin_narrow_math_build(
                c, nm, static_cast<size_t>(nl), args.v[0], loc);
            if (narrowed)
                return narrowed;
        }
        /* clang folds the libm functions on a constant (double f(double)) */
        static const struct {
            const char *s;
            double (*f)(double);
        } mf[] = {
            {.s = "sin", .f = sin},   {.s = "cos", .f = cos},
            {.s = "tan", .f = tan},   {.s = "exp", .f = exp},
            {.s = "log", .f = log},   {.s = "sqrt", .f = sqrt},
            {.s = "fabs", .f = fabs}, {.s = "floor", .f = floor},
            {.s = "ceil", .f = ceil}, {.s = "log10", .f = log10},
            {.s = "atan", .f = atan},
        };
        cc::Value cv;

        if (k == cc::AstTypeDouble && f->n == 1 &&
            AST_TYPE_KIND(c, c->types.params[f->aux]) == cc::AstTypeDouble &&
            cc::eval(c, args.v[0], &cv) && cv.kind == cc::CcValueFloat)
            for (size_t q = 0; q < std::size(mf); q++)
                if (static_cast<size_t>(nl) == strlen(mf[q].s) &&
                    !memcmp(nm, mf[q].s, static_cast<size_t>(nl))) {
                    double r = mf[q].f(cv.f);

                    if (r == r && (q != 5 || cv.f >= 0) &&
                        (q != 4 && q != 9 ? 1 : cv.f > 0))
                        return cc::node_float_new(
                            c, r, cc::type_basic(cc::AstTypeDouble), loc);
                }
    }
    if (AST_NODE(callee)->op == cc::AstNodeVariable) {
        const cc::Sym *fns = &c->syms[AST_NODE(callee)->a];
        if (fns->attrs && c->attr[fns->attrs].interrupt)
            cc::report_error(
                c, loc, "interrupt service routine cannot be called directly");
    }
    if (AST_NODE(callee)->op == cc::AstNodeVariable &&
        !(aflags & cc::AstNodeFlagError)) {
        const cc::Sym *y = &c->syms[AST_NODE(callee)->a];
        if (y->kind == cc::AstSymbolFunction && !y->body &&
            (y->flags & cc::AstSymbolFlagGlobal) &&
            !(y->flags & cc::AstSymbolFlagDefined) &&
            y->sc != cc::AstStorageStatic &&
            !(y->attrs && c->attr[y->attrs].asmname)) {
            uint32_t made = cc::x86_header_call_build(
                c, cc::identifier_string(y->name),
                static_cast<size_t>(cc::identifier_length(y->name)), args.v,
                args.n, loc);
            if (made)
                return made;
        }
    }
    /* a standard name means the library's function, whether or not this unit
       defines it, as clang (-fno-builtin-NAME: the program's own) */
    if (!c->o->no_builtin && AST_NODE(callee)->op == cc::AstNodeVariable &&
        !(aflags & cc::AstNodeFlagError)) {
        const cc::Sym *y = &c->syms[AST_NODE(callee)->a];

        if (y->kind == cc::AstSymbolFunction &&
            (y->flags & cc::AstSymbolFlagGlobal) &&
            y->sc != cc::AstStorageStatic &&
            !(y->attrs && c->attr[y->attrs].asmname) &&
            !cc::library_builtin_is_disabled(
                c->o, cc::identifier_string(y->name),
                static_cast<size_t>(cc::identifier_length(y->name)))) {
            uint32_t made = cc::library_forward_build(
                c, cc::identifier_string(y->name),
                static_cast<size_t>(cc::identifier_length(y->name)),
                AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, ft)->base), args.v,
                args.n, loc);
            if (made)
                return made;
        }
    }
    n = cc::node_new(c, cc::AstNodeCall,
                     AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, ft)->base),
                     loc);
    AST_NODE(n)->a = fn;
    AST_NODE(n)->b = cc::id_list_freeze(c, &args);
    AST_NODE(n)->c = args.n;
    AST_NODE(n)->flags |=
        aflags &
        cc::AstNodeFlagError; /* clang: a call with an invalid argument is invalid */
    if (!c->o->no_builtin && !c->in_musttail &&
        !(aflags & cc::AstNodeFlagError) &&
        AST_NODE(callee)->op == cc::AstNodeVariable) {
        const cc::Sym *y = &c->syms[AST_NODE(callee)->a];

        /* (a sqrt the unit defines is called, as clang: seen only when the
           definition comes first) */
        if (y->kind == cc::AstSymbolFunction &&
            !(y->body && !strncmp(cc::identifier_string(y->name), "sqrt", 4)) &&
            (y->flags & cc::AstSymbolFlagGlobal) &&
            y->sc != cc::AstStorageStatic &&
            !(y->attrs && c->attr[y->attrs].asmname) &&
            !cc::library_builtin_is_disabled(
                c->o, cc::identifier_string(y->name),
                static_cast<size_t>(cc::identifier_length(y->name)))) {
            uint32_t computed = cc::builtin_math_inline_build(
                c, cc::identifier_string(y->name),
                static_cast<size_t>(cc::identifier_length(y->name)), n, loc);
            if (computed)
                return computed;
        }
    }
    return n;
}

} // namespace cc
