/* vcc front end: function calls: argument checks, overload choice at the call, rewrites of library calls */
module;

#include <math.h>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"

module cc;

import :internal;

extern "C++" {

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
        c->previous.loc; /* ')': where clang points for a plain nonnull */
    const cc::Ctype *f = cc::type_at(c, ft);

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
        cc::Value cv{};

        if (!pn && !idx && !any)
            continue;
        if (!cc::type_is_pointer(c, cc::node_at(c, args[i])->ty) ||
            !cc::constant_eval(c, args[i], &cv) ||
            cv.kind != cc::CcValueInteger || cv.i)
            continue;
        {
            diag::Span r = cc::node_range(c, args[i]);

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

VNOINLINE uint32_t call(cc::Context *c, uint32_t fn, uint32_t loc)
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

    if (cc::node_at(c, fn)->op == cc::AstNodeVariable &&
        (c->syms[cc::node_at(c, fn)->a].flags & cc::AstSymbolFlagOverload) &&
        c->syms[cc::node_at(c, fn)->a].kind == cc::AstSymbolFunction) {
        uint32_t s = 0;

        cc::builtin_arguments_parse(c, &args);
        have_args = true;
        s = cc::overload_pick(c, cc::node_at(c, fn)->a, &args, loc);
        cc::node_at(c, fn)->a = s;
        cc::node_at(c, fn)->ty = c->syms[s].ty;
        if (c->syms[s].flags & cc::AstSymbolFlagDeprecated) [[unlikely]]
            cc::deprecated_use_report(
                c, cc::node_at(c, fn)->loc, c->syms[s].name,
                &c->attr[c->syms[s].attrs], c->syms[s].loc);
        if (!c->unevaluated)
            c->syms[s].flags |= cc::AstSymbolFlagUsed;
        c->syms[s].flags |= cc::AstSymbolFlagReferenced;
    }
    if (cc::node_is_error(c, fn))
        [[unlikely]] { /* an invalid declaration (or expression): silent */
        if (!have_args)
            cc::builtin_arguments_parse(c, &args);
        return cc::node_error_new(c, loc);
    }
    fn = cc::node_rvalue(c, fn);
    callee = fn;
    ft = cc::node_at(c, fn)->ty;
    if (!cc::type_is_pointer(c, ft) ||
        !cc::type_is_function(c, cc::type_at(c, ft)->base)) {
        diag::Span r = cc::node_range(c, fn);

        cc::report(
            c, "error", loc, &r, 1, nullptr, 0,
            "called object type '%s' is not a function or function pointer",
            cc::tyname(c, ft));
        if (!have_args)
            cc::builtin_arguments_parse(c, &args);
        return cc::node_error_new(c, loc);
    }
    ft = cc::type_at(c, ft)->base;
    f = cc::type_at(c, ft);
    if (!have_args)
        cc::builtin_arguments_parse(c, &args);
    f = cc::type_at(c, ft);
    while (cc::node_at(c, callee)->op == cc::AstNodeCast && !c->span[callee].e)
        callee = cc::node_at(c, callee)->a;
    for (uint32_t i = f->n;
         (f->flags & cc::AstTypeFlagVariadic) && i < args.size(); i++)
        if (cc::type_is_externref(c, cc::node_at(c, args[i])->ty)) {
            cc::report_error(c, cc::node_at(c, args[i])->loc,
                             "cannot pass expression of type '%s' to variadic "
                             "function",
                             cc::tyname(c, cc::node_at(c, args[i])->ty));
            return cc::node_error_new(c, loc);
        }
    if (!(f->flags & cc::AstTypeFlagNoPrototype)) {
        if (args.size() < f->n ||
            (args.size() > f->n && !(f->flags & cc::AstTypeFlagVariadic))) {
            for (uint32_t i = 0; i < args.size(); i++)
                if (cc::node_is_error(
                        c,
                        args.data()
                            [i])) /* clang: no count check on an invalid argument list */
                    return cc::node_error_new(c, loc);
            const char *v = nullptr;
            if (f->flags & cc::AstTypeFlagVariadic) {
                v = "at least ";
            } else {
                v = "";
            }
            uint32_t fs = cc::node_at(c, callee)->op == cc::AstNodeVariable &&
                                  c->syms[cc::node_at(c, callee)->a].kind ==
                                      cc::AstSymbolFunction
                              ? cc::node_at(c, callee)->a
                              : 0;
            uint32_t p1 = 0;
            if (fs && c->syms[fs].psyms && f->n == 1) {
                p1 = c->lists[c->syms[fs].psyms - 1];
            } else {
                p1 = 0;
            }
            diag::Span cr = cc::node_range(c, callee);

            if (p1 && !c->syms[p1].name)
                p1 = 0;
            if (args.size() < f->n) {
                if (p1)
                    cc::report(c, "error", c->previous.loc, &cr, 1, nullptr, 0,
                               "too few arguments to function call, single "
                               "argument '%.*s' was not specified",
                               cc::identifier_length(c->syms[p1].name),
                               cc::identifier_string(c->syms[p1].name));
                else
                    cc::report(
                        c, "error", c->previous.loc, &cr, 1, nullptr, 0,
                        "too few arguments to function call, %sexpected %u, "
                        "have %u",
                        v, f->n, args.size());
            } else {
                std::array<diag::Span, 2> r = {
                    cr,
                    {.b = cc::node_range(c, args[f->n]).b,
                     .e = cc::node_range(c, args[args.size() - 1]).e}};

                if (p1)
                    cc::report(c, "error", r[1].b, r.data(), 2, nullptr, 0,
                               "too many arguments to function call, expected "
                               "single argument '%.*s', have %u arguments",
                               cc::identifier_length(c->syms[p1].name),
                               cc::identifier_string(c->syms[p1].name),
                               args.size());
                else
                    cc::report(
                        c, "error", r[1].b, r.data(), 2, nullptr, 0,
                        "too many arguments to function call, expected %u, "
                        "have %u",
                        f->n, args.size());
            }
            if (fs) {
                const cc::Sym *y = &c->syms[fs];
                diag::Span pr = {.b = y->plb, .e = y->ple};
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
                           "'%.*s' declared here",
                           cc::identifier_length(y->name),
                           cc::identifier_string(y->name));
            }
            return cc::node_error_new(
                c, loc); /* clang: the arguments are not converted */
        }
    }
    {
        uint32_t fs = cc::node_at(c, callee)->op == cc::AstNodeVariable &&
                              c->syms[cc::node_at(c, callee)->a].kind ==
                                  cc::AstSymbolFunction
                          ? cc::node_at(c, callee)->a
                          : 0;

        if (fs && cc::format_check_attribute(c, fs) && args.size() <= 64 &&
            !c->unevaluated) {
            fmt = fs;
        } else {
            fmt = 0;
        }
    }
    for (uint32_t i = 0; i < args.size(); i++) {
        uint32_t a = args[i];

        f = cc::type_at(c, ft);
        if (fmt) {
            int k = cc::type_kind(c, cc::node_at(c, a)->ty);

            if (k == cc::AstTypeArray) {
                atd[i] = 0;
            } else {
                atd[i] = cc::typedef_sugar_expression(c, a);
            }
            aty[i] = cc::node_bitfield(c, a) ? 0
                     : k == cc::AstTypeArray
                         ? cc::type_pointer(
                               c, cc::type_at(c, cc::node_at(c, a)->ty)->base)
                     : k == cc::AstTypeFunction
                         ? 0
                         : cc::ast_type_unqualified(cc::node_at(c, a)->ty);
        }
        if (!(f->flags & cc::AstTypeFlagNoPrototype) && i < f->n) {
            c->cv_fn = cc::node_at(c, callee)->op == cc::AstNodeVariable &&
                               c->syms[cc::node_at(c, callee)->a].kind ==
                                   cc::AstSymbolFunction
                           ? cc::node_at(c, callee)->a
                           : 0;
            c->cv_arg = i;
            c->cv_callee = cc::node_range(c, callee).b;
            a = cc::conversion_apply_as(
                c, cc::conversion_decay(c, a),
                cc::ast_type_unqualified(c->types.params[f->aux + i]),
                cc::CcConversionContextArgument,
                loc); /* (clang: the parameter type without its top-level qualifiers) */
            c->cv_fn = 0;
        } else {
            /* default argument promotions */
            a = cc::node_rvalue(c, a);
            if (!(cc::node_at(c, a)->flags & cc::AstNodeFlagError) &&
                !cc::type_complete(c, cc::node_at(c, a)->ty)) {
                diag::Span r = cc::node_range(c, a);

                cc::report(c, "error", r.b, &r, 1, nullptr, 0,
                           "argument type '%s' is incomplete",
                           cc::tyname(c, cc::node_at(c, a)->ty));
                cc::report_forward_note(c, cc::node_at(c, a)->ty);
                a = cc::node_error_new(c, cc::node_at(c, a)->loc);
            }
            if (cc::type_kind(c, cc::node_at(c, a)->ty) == cc::AstTypeFloat)
                a = cc::cast_insert(c, a, cc::type_basic(cc::AstTypeDouble),
                                    cc::AstCastFloatToFloat);
        }
        args[i] = a;
        aflags |= cc::node_at(c, a)->flags;
    }
    if (cc::node_at(c, callee)->op == cc::AstNodeVariable &&
        c->syms[cc::node_at(c, callee)->a].kind == cc::AstSymbolFunction &&
        !c->unevaluated)
        cc::call_nonnull_check(c, cc::node_at(c, callee)->a, ft, args.data(),
                               args.size());
    if (fmt)
        cc::format_check(c, fmt, args.data(), aty.data(), atd.data(),
                         args.size());
    if (!c->o->no_builtin &&
        !cc::library_builtin_is_disabled(c->o, "strncmp", 7) &&
        args.size() == 3 && cc::node_at(c, callee)->op == cc::AstNodeVariable &&
        c->syms[cc::node_at(c, callee)->a].kind == cc::AstSymbolFunction &&
        (c->syms[cc::node_at(c, callee)->a].flags & cc::AstSymbolFlagGlobal) &&
        c->syms[cc::node_at(c, callee)->a].sc != cc::AstStorageStatic &&
        !(c->syms[cc::node_at(c, callee)->a].attrs &&
          c->attr[c->syms[cc::node_at(c, callee)->a].attrs].asmname)) {
        int nl = 0;
        const char *nm =
            cc::identifier_name(c->syms[cc::node_at(c, callee)->a].name, &nl);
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
    if (!c->o->no_builtin &&
        cc::node_at(c, callee)->op == cc::AstNodeVariable &&
        c->syms[cc::node_at(c, callee)->a].kind == cc::AstSymbolFunction) {
        const cc::Sym *y = &c->syms[cc::node_at(c, callee)->a];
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
                cc::node_at(c, result)->flags |= aflags & cc::AstNodeFlagError;
                return result;
            }
        }
    }
    if (!c->o->no_builtin && args.size() == 1 &&
        cc::node_at(c, callee)->op == cc::AstNodeVariable &&
        c->syms[cc::node_at(c, callee)->a].kind == cc::AstSymbolFunction &&
        (c->syms[cc::node_at(c, callee)->a].flags & cc::AstSymbolFlagGlobal) &&
        c->syms[cc::node_at(c, callee)->a].sc != cc::AstStorageStatic &&
        !(c->syms[cc::node_at(c, callee)->a].attrs &&
          c->attr[c->syms[cc::node_at(c, callee)->a].attrs].asmname) &&
        !cc::library_builtin_is_disabled(
            c->o,
            cc::identifier_string(c->syms[cc::node_at(c, callee)->a].name),
            static_cast<size_t>(cc::identifier_length(
                c->syms[cc::node_at(c, callee)->a].name)))) {
        /* clang: abs, labs and llabs declared with their library types are builtins (inline) */
        int nl = 0, k = cc::type_kind(c, cc::type_at(c, ft)->base);
        const char *nm =
            cc::identifier_name(c->syms[cc::node_at(c, callee)->a].name, &nl);

        if (f->n == 1 && cc::type_kind(c, c->types.params[f->aux]) == k) {
            uint32_t absolute = cc::builtin_abs_build(
                c, nm, static_cast<size_t>(nl), args[0], loc);
            if (absolute)
                return absolute;
        }
        if (k == cc::AstTypeDouble && f->n == 1 &&
            !(f->flags &
              (cc::AstTypeFlagNoPrototype | cc::AstTypeFlagVariadic)) &&
            cc::type_kind(c, c->types.params[f->aux]) == cc::AstTypeDouble &&
            c->syms[cc::node_at(c, callee)->a].sc != cc::AstStorageStatic) {
            uint32_t narrowed = cc::builtin_narrow_math_build(
                c, nm, static_cast<size_t>(nl), args[0], loc);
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
        cc::Value cv{};

        if (k == cc::AstTypeDouble && f->n == 1 &&
            cc::type_kind(c, c->types.params[f->aux]) == cc::AstTypeDouble &&
            cc::eval(c, args[0], &cv) && cv.kind == cc::CcValueFloat)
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
    if (cc::node_at(c, callee)->op == cc::AstNodeVariable) {
        const cc::Sym *fns = &c->syms[cc::node_at(c, callee)->a];
        if (fns->attrs && c->attr[fns->attrs].interrupt)
            cc::report_error(
                c, loc, "interrupt service routine cannot be called directly");
    }
    if (cc::node_at(c, callee)->op == cc::AstNodeVariable &&
        !(aflags & cc::AstNodeFlagError)) {
        const cc::Sym *y = &c->syms[cc::node_at(c, callee)->a];
        if (y->kind == cc::AstSymbolFunction && !y->body &&
            (y->flags & cc::AstSymbolFlagGlobal) &&
            !(y->flags & cc::AstSymbolFlagDefined) &&
            y->sc != cc::AstStorageStatic &&
            !(y->attrs && c->attr[y->attrs].asmname)) {
            uint32_t made = cc::x86_header_call_build(
                c, cc::identifier_string(y->name),
                static_cast<size_t>(cc::identifier_length(y->name)),
                args.data(), args.size(), loc);
            if (made)
                return made;
        }
    }
    /* a standard name means the library's function, whether or not this unit
       defines it, as clang (-fno-builtin-NAME: the program's own) */
    if (cc::node_at(c, callee)->op == cc::AstNodeVariable &&
        !(aflags & cc::AstNodeFlagError)) {
        const cc::Sym *y = &c->syms[cc::node_at(c, callee)->a];
        const char *name = cc::identifier_string(y->name);
        auto length = static_cast<size_t>(cc::identifier_length(y->name));
        bool known = !c->o->no_builtin &&
                     !cc::library_builtin_is_disabled(c->o, name, length);
        /* (clang: GNU's name of it, no strict mode's; one of another type is
           the program's) */
        if (known && length == 6 && !memcmp(name, "alloca", 6))
            known = !c->o->strict_std && cc::has_type_of_alloca(c, y->ty);

        if (cc::is_microsoft_alloca(c, y->name)) {
            name = "alloca";
            length = 6;
            known = true;
        }

        if (known && y->kind == cc::AstSymbolFunction &&
            (y->flags & cc::AstSymbolFlagGlobal) &&
            y->sc != cc::AstStorageStatic &&
            !(y->attrs && c->attr[y->attrs].asmname)) {
            uint32_t made = cc::library_forward_build(
                c, name, length,
                cc::ast_type_unqualified(cc::type_at(c, ft)->base), args.data(),
                args.size(), loc);
            if (made)
                return made;
        }
    }
    n = cc::node_new(c, cc::AstNodeCall,
                     cc::ast_type_unqualified(cc::type_at(c, ft)->base), loc);
    cc::node_at(c, n)->a = fn;
    cc::node_at(c, n)->b = cc::id_list_freeze(c, &args);
    cc::node_at(c, n)->c = args.size();
    cc::node_at(c, n)->flags |=
        aflags &
        cc::AstNodeFlagError; /* clang: a call with an invalid argument is invalid */
    return n;
}

} // namespace cc

} // extern "C++"
