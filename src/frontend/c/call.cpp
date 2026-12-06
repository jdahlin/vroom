/* vcc front end: function calls: argument checks, overload choice at the call, rewrites of library calls */
#include <array>
#include "cc-internal.h"

namespace cc
{

/* clang's -Wnonnull: a null pointer constant passed for a nonnull parameter */
static void call_nonnull_check(cc::Context *c, uint32_t fs,
                               cc::ast_qualified_type ft, const uint32_t *args,
                               uint32_t n)
{
    const cc::sym *y = &c->syms[fs];
    uint32_t all;
    if (y->attrs) {
        all = c->attr[y->attrs].nonnull;
    } else {
        all = 0;
    }
    uint32_t call_end =
        c->prevloc; /* ')': where clang points for a plain nonnull */
    const cc::ctype *f = AST_TYPE(c, ft);

    if (!all && !y->psyms)
        return;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p;
        if (y->psyms && i < f->n) {
            p = c->lists[y->psyms - 1 + i];
        } else {
            p = 0;
        }
        bool pn = p && (c->syms[p].flags & cc::AST_SYMBOL_FLAG_NONNULL),
             idx = i < 31 && (all >> (i + 1) & 1);
        bool any = (all & 1) && i < f->n &&
                   cc::type_is_pointer(c, c->params[f->aux + i]);
        cc::Value cv;

        if (!pn && !idx && !any)
            continue;
        if (!cc::type_is_pointer(c, AST_NODE(args[i])->ty) ||
            !cc::constant_eval(c, args[i], &cv) ||
            cv.kind != cc::CC_VALUE_INTEGER || cv.i)
            continue;
        {
            pp::diag_span r = cc::node_range(c, args[i]);

            if (cc::report_runtime_is_quiet(
                    c)) /* (clang: DiagRuntimeBehavior, at the body's end) */
                continue;
            uint32_t selected;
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

CC_PRIVATE __attribute__((noinline)) uint32_t call(cc::Context *c, uint32_t fn,
                                                   uint32_t loc)
{
    uint32_t callee;
    cc::IdList args;
    cc::ast_qualified_type ft;
    const cc::ctype *f;
    uint32_t n, fmt;
    std::array<cc::ast_qualified_type, 64> aty;
    std::array<uint32_t, 64> atd;
    bool have_args = false;
    unsigned aflags = 0; /* the arguments' NF_* together */

    if (AST_NODE(fn)->op == cc::AST_NODE_VARIABLE &&
        (c->syms[AST_NODE(fn)->a].flags & cc::AST_SYMBOL_FLAG_OVERLOAD) &&
        c->syms[AST_NODE(fn)->a].kind == cc::AST_SYMBOL_FUNCTION) {
        uint32_t s;

        cc::builtin_arguments_parse(c, &args);
        have_args = true;
        s = cc::overload_pick(c, AST_NODE(fn)->a, &args, loc);
        AST_NODE(fn)->a = s;
        AST_NODE(fn)->ty = c->syms[s].ty;
        if (c->syms[s].flags & cc::AST_SYMBOL_FLAG_DEPRECATED) [[unlikely]]
            cc::deprecated_use_report(c, AST_NODE(fn)->loc, c->syms[s].name,
                                      &c->attr[c->syms[s].attrs],
                                      c->syms[s].loc);
        if (!c->unevaluated)
            c->syms[s].flags |= cc::AST_SYMBOL_FLAG_USED;
        c->syms[s].flags |= cc::AST_SYMBOL_FLAG_REFERENCED;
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
        pp::diag_span r = cc::node_range(c, fn);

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
    while (AST_NODE(callee)->op == cc::AST_NODE_CAST && !c->span[callee].e)
        callee = AST_NODE(callee)->a;
    if (!(f->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE)) {
        if (args.n < f->n ||
            (args.n > f->n && !(f->flags & cc::AST_TYPE_FLAG_VARIADIC))) {
            for (uint32_t i = 0; i < args.n; i++)
                if (AST_NODE_IS_ERROR(
                        args.v
                            [i])) /* clang: no count check on an invalid argument list */
                    return cc::node_error_new(c, loc);
            const char *v;
            if (f->flags & cc::AST_TYPE_FLAG_VARIADIC) {
                v = "at least ";
            } else {
                v = "";
            }
            uint32_t fs = AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
                                  c->syms[AST_NODE(callee)->a].kind ==
                                      cc::AST_SYMBOL_FUNCTION
                              ? AST_NODE(callee)->a
                              : 0;
            uint32_t p1;
            if (fs && c->syms[fs].psyms && f->n == 1) {
                p1 = c->lists[c->syms[fs].psyms - 1];
            } else {
                p1 = 0;
            }
            pp::diag_span cr = cc::node_range(c, callee);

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
                std::array<pp::diag_span, 2> r = {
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
                const cc::sym *y = &c->syms[fs];
                pp::diag_span pr = {.b = y->plb, .e = y->ple};
                size_t len = 0;
                const char *t;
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
            AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
                    c->syms[AST_NODE(callee)->a].kind == cc::AST_SYMBOL_FUNCTION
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

            if (k == cc::AST_TYPE_ARRAY) {
                atd[i] = 0;
            } else {
                atd[i] = cc::typedef_sugar_expression(c, a);
            }
            aty[i] =
                cc::node_bitfield(c, a) ? 0
                : k == cc::AST_TYPE_ARRAY
                    ? cc::type_pointer(c, AST_TYPE(c, AST_NODE(a)->ty)->base)
                : k == cc::AST_TYPE_FUNCTION
                    ? 0
                    : AST_QUALIFIED_TYPE_UNQUALIFIED(AST_NODE(a)->ty);
        }
        if (!(f->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE) && i < f->n) {
            c->cv_fn = AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
                               c->syms[AST_NODE(callee)->a].kind ==
                                   cc::AST_SYMBOL_FUNCTION
                           ? AST_NODE(callee)->a
                           : 0;
            c->cv_arg = i;
            c->cv_callee = cc::node_range(c, callee).b;
            a = cc::conversion_apply_as(
                c, cc::conversion_decay(c, a),
                AST_QUALIFIED_TYPE_UNQUALIFIED(c->params[f->aux + i]),
                cc::CC_CONVERSION_CONTEXT_ARGUMENT,
                loc); /* (clang: the parameter type without its top-level qualifiers) */
            c->cv_fn = 0;
        } else {
            /* default argument promotions */
            a = cc::node_rvalue(c, a);
            if (!(AST_NODE(a)->flags & cc::AST_NODE_FLAG_ERROR) &&
                !cc::type_complete(c, AST_NODE(a)->ty)) {
                pp::diag_span r = cc::node_range(c, a);

                cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                           "argument type '%s' is incomplete",
                           cc::tyname(c, AST_NODE(a)->ty));
                cc::report_forward_note(c, AST_NODE(a)->ty);
                a = cc::node_error_new(c, AST_NODE(a)->loc);
            }
            if (AST_TYPE_KIND(c, AST_NODE(a)->ty) == cc::AST_TYPE_FLOAT)
                a = cc::cast_insert(c, a, cc::type_basic(cc::AST_TYPE_DOUBLE),
                                    cc::AST_CAST_FLOAT_TO_FLOAT);
        }
        args.v[i] = a;
        aflags |= AST_NODE(a)->flags;
    }
    if (AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
        c->syms[AST_NODE(callee)->a].kind == cc::AST_SYMBOL_FUNCTION &&
        !c->unevaluated)
        cc::call_nonnull_check(c, AST_NODE(callee)->a, ft, args.v, args.n);
    if (fmt)
        cc::format_check(c, fmt, args.v, aty.data(), atd.data(), args.n);
    if (!c->o->no_builtin &&
        !cc::library_builtin_is_disabled(c->o, "strncmp", 7) && args.n == 3 &&
        AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
        c->syms[AST_NODE(callee)->a].kind == cc::AST_SYMBOL_FUNCTION &&
        (c->syms[AST_NODE(callee)->a].flags & cc::AST_SYMBOL_FLAG_GLOBAL) &&
        c->syms[AST_NODE(callee)->a].sc != cc::AST_STORAGE_STATIC &&
        !(c->syms[AST_NODE(callee)->a].attrs &&
          c->attr[c->syms[AST_NODE(callee)->a].attrs].asmname)) {
        int nl;
        const char *nm =
            cc::identifier_name(c->syms[AST_NODE(callee)->a].name, &nl);
        if (nl == 7 && !memcmp(nm, "strncmp", 7) && f->n == 3 &&
            !(f->flags &
              (cc::AST_TYPE_FLAG_NO_PROTOTYPE | cc::AST_TYPE_FLAG_VARIADIC)) &&
            cc::type_is_compatible(
                c, ft, cc::builtin_signature_function_type(c, "iSSz"))) {
            uint32_t folded = cc::builtin_strncmp_zero_fold(c, &args, loc);
            if (folded)
                return folded;
        }
    }
    if (!c->o->no_builtin && AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
        c->syms[AST_NODE(callee)->a].kind == cc::AST_SYMBOL_FUNCTION) {
        const cc::sym *y = &c->syms[AST_NODE(callee)->a];
        if ((y->flags & cc::AST_SYMBOL_FLAG_GLOBAL) &&
            y->sc != cc::AST_STORAGE_STATIC &&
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
                AST_NODE(result)->flags |= aflags & cc::AST_NODE_FLAG_ERROR;
                return result;
            }
        }
    }
    if (!c->o->no_builtin && args.n == 1 &&
        AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
        c->syms[AST_NODE(callee)->a].kind == cc::AST_SYMBOL_FUNCTION &&
        (c->syms[AST_NODE(callee)->a].flags & cc::AST_SYMBOL_FLAG_GLOBAL) &&
        c->syms[AST_NODE(callee)->a].sc != cc::AST_STORAGE_STATIC &&
        !(c->syms[AST_NODE(callee)->a].attrs &&
          c->attr[c->syms[AST_NODE(callee)->a].attrs].asmname) &&
        !cc::library_builtin_is_disabled(
            c->o, cc::identifier_string(c->syms[AST_NODE(callee)->a].name),
            static_cast<size_t>(
                cc::identifier_length(c->syms[AST_NODE(callee)->a].name)))) {
        /* clang: abs, labs and llabs declared with their library types are builtins (inline) */
        int nl, k = AST_TYPE_KIND(c, AST_TYPE(c, ft)->base);
        const char *nm =
            cc::identifier_name(c->syms[AST_NODE(callee)->a].name, &nl);

        if (f->n == 1 && AST_TYPE_KIND(c, c->params[f->aux]) == k) {
            uint32_t absolute = cc::builtin_abs_build(
                c, nm, static_cast<size_t>(nl), args.v[0], loc);
            if (absolute)
                return absolute;
        }
        if (k == cc::AST_TYPE_DOUBLE && f->n == 1 &&
            !(f->flags &
              (cc::AST_TYPE_FLAG_NO_PROTOTYPE | cc::AST_TYPE_FLAG_VARIADIC)) &&
            AST_TYPE_KIND(c, c->params[f->aux]) == cc::AST_TYPE_DOUBLE &&
            c->syms[AST_NODE(callee)->a].sc != cc::AST_STORAGE_STATIC) {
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

        if (k == cc::AST_TYPE_DOUBLE && f->n == 1 &&
            AST_TYPE_KIND(c, c->params[f->aux]) == cc::AST_TYPE_DOUBLE &&
            cc::eval(c, args.v[0], &cv) && cv.kind == cc::CC_VALUE_FLOAT)
            for (size_t q = 0; q < sizeof(mf) / sizeof(mf[0]); q++)
                if (static_cast<size_t>(nl) == strlen(mf[q].s) &&
                    !memcmp(nm, mf[q].s, static_cast<size_t>(nl))) {
                    double r = mf[q].f(cv.f);

                    if (r == r && (q != 5 || cv.f >= 0) &&
                        (q != 4 && q != 9 ? 1 : cv.f > 0))
                        return cc::node_float_new(
                            c, r, cc::type_basic(cc::AST_TYPE_DOUBLE), loc);
                }
    }
    if (AST_NODE(callee)->op == cc::AST_NODE_VARIABLE) {
        const cc::sym *fns = &c->syms[AST_NODE(callee)->a];
        if (fns->attrs && c->attr[fns->attrs].interrupt)
            cc::report_error(
                c, loc, "interrupt service routine cannot be called directly");
    }
    if (AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
        !(aflags & cc::AST_NODE_FLAG_ERROR)) {
        const cc::sym *y = &c->syms[AST_NODE(callee)->a];
        if (y->kind == cc::AST_SYMBOL_FUNCTION && !y->body &&
            (y->flags & cc::AST_SYMBOL_FLAG_GLOBAL) &&
            !(y->flags & cc::AST_SYMBOL_FLAG_DEFINED) &&
            y->sc != cc::AST_STORAGE_STATIC &&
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
    if (!c->o->no_builtin && AST_NODE(callee)->op == cc::AST_NODE_VARIABLE &&
        !(aflags & cc::AST_NODE_FLAG_ERROR)) {
        const cc::sym *y = &c->syms[AST_NODE(callee)->a];

        if (y->kind == cc::AST_SYMBOL_FUNCTION &&
            (y->flags & cc::AST_SYMBOL_FLAG_GLOBAL) &&
            y->sc != cc::AST_STORAGE_STATIC &&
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
    n = cc::node_new(c, cc::AST_NODE_CALL,
                     AST_QUALIFIED_TYPE_UNQUALIFIED(AST_TYPE(c, ft)->base),
                     loc);
    AST_NODE(n)->a = fn;
    AST_NODE(n)->b = cc::id_list_freeze(c, &args);
    AST_NODE(n)->c = args.n;
    AST_NODE(n)->flags |=
        aflags &
        cc::AST_NODE_FLAG_ERROR; /* clang: a call with an invalid argument is invalid */
    if (!c->o->no_builtin && !c->in_musttail &&
        !(aflags & cc::AST_NODE_FLAG_ERROR) &&
        AST_NODE(callee)->op == cc::AST_NODE_VARIABLE) {
        const cc::sym *y = &c->syms[AST_NODE(callee)->a];

        /* (a sqrt the unit defines is called, as clang: seen only when the
           definition comes first) */
        if (y->kind == cc::AST_SYMBOL_FUNCTION &&
            !(y->body && !strncmp(cc::identifier_string(y->name), "sqrt", 4)) &&
            (y->flags & cc::AST_SYMBOL_FLAG_GLOBAL) &&
            y->sc != cc::AST_STORAGE_STATIC &&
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
