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
static void call_nonnull_check(Context *c, uint32_t fs, AstQualifiedType ft,
                               const uint32_t *args, uint32_t n)
{
    const Sym *y = &c->syms[fs];
    uint32_t all = y->attrs ? c->attr[y->attrs].nonnull : 0;
    uint32_t call_end =
        c->previous.loc; /* ')': where clang points for a plain nonnull */
    const Ctype *f = type_at(c, ft);

    if (!all && !y->psyms)
        return;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p = y->psyms && i < f->n ? c->lists[y->psyms - 1 + i] : 0;
        bool pn = p && (c->syms[p].flags & AstSymbolFlagNonnull),
             idx = i < 31 && (all >> (i + 1) & 1);
        bool any = (all & 1) && i < f->n &&
                   type_is_pointer(c, c->types.params[f->aux + i]);
        Value cv{};

        if (!pn && !idx && !any)
            continue;
        if (!type_is_pointer(c, node_at(c, args[i])->ty) ||
            !constant_eval(c, args[i], &cv) || cv.kind != ValueKind::Integer ||
            cv.i)
            continue;
        {
            diag::Span r = node_range(c, args[i]);

            if (report_runtime_is_quiet(
                    c)) /* (clang: DiagRuntimeBehavior, at the body's end) */
                continue;
            report_runtime_defer(
                c, diag::warning_of("nonnull"), pn || idx ? r.b : call_end,
                common::vspan(&r, 1), {},
                "null passed to a callee that requires a non-null argument");
        }
    }
}

VNOINLINE uint32_t call(Context *c, uint32_t fn, uint32_t loc)
{
    IdList args{};
    uint32_t n = 0, fmt = 0;
    std::array<AstQualifiedType, 64> aty;
    std::array<uint32_t, 64> atd;
    bool have_args = false;
    unsigned aflags = 0; /* the arguments' NF_* together */

    if (node_at(c, fn)->op == AstNodeKind::Variable &&
        (c->syms[node_at(c, fn)->a].flags & AstSymbolFlagOverload) &&
        c->syms[node_at(c, fn)->a].kind == AstSymbolKind::Function) {

        builtin_arguments_parse(c, &args);
        have_args = true;
        uint32_t s = overload_pick(c, node_at(c, fn)->a, &args, loc);
        node_at(c, fn)->a = s;
        node_at(c, fn)->ty = c->syms[s].ty;
        if (c->syms[s].flags & AstSymbolFlagDeprecated) [[unlikely]]
            deprecated_use_report(c, node_at(c, fn)->loc, c->syms[s].name,
                                  &c->attr[c->syms[s].attrs], c->syms[s].loc);
        if (!c->unevaluated)
            c->syms[s].flags |= AstSymbolFlagUsed;
        c->syms[s].flags |= AstSymbolFlagReferenced;
    }
    if (node_is_error(c, fn))
        [[unlikely]] { /* an invalid declaration (or expression): silent */
        if (!have_args)
            builtin_arguments_parse(c, &args);
        return node_error_new(c, loc);
    }
    fn = node_rvalue(c, fn);
    uint32_t callee = fn;
    AstQualifiedType ft = node_at(c, fn)->ty;
    if (!type_is_pointer(c, ft) || !type_is_function(c, type_at(c, ft)->base)) {
        diag::Span r = node_range(c, fn);

        report(c, "error", loc, common::vspan(&r, 1), {},
               "called object type '%s' is not a function or function pointer",
               tyname(c, ft));
        if (!have_args)
            builtin_arguments_parse(c, &args);
        return node_error_new(c, loc);
    }
    ft = type_at(c, ft)->base;
    const Ctype *f = type_at(c, ft);
    if (!have_args)
        builtin_arguments_parse(c, &args);
    f = type_at(c, ft);
    while (node_at(c, callee)->op == AstNodeKind::Cast && !c->span[callee].e)
        callee = node_at(c, callee)->a;
    for (uint32_t i = f->n; (f->flags & AstTypeFlagVariadic) && i < args.size();
         i++)
        if (type_is_externref(c, node_at(c, args[i])->ty)) {
            report_error(c, node_at(c, args[i])->loc,
                         "cannot pass expression of type '%s' to variadic "
                         "function",
                         tyname(c, node_at(c, args[i])->ty));
            return node_error_new(c, loc);
        }
    if (!(f->flags & AstTypeFlagNoPrototype)) {
        if (args.size() < f->n ||
            (args.size() > f->n && !(f->flags & AstTypeFlagVariadic))) {
            for (uint32_t i = 0; i < args.size(); i++)
                if (node_is_error(
                        c,
                        args.data()
                            [i])) /* clang: no count check on an invalid argument list */
                    return node_error_new(c, loc);
            const char *v = f->flags & AstTypeFlagVariadic ? "at least " : "";
            uint32_t fs = node_at(c, callee)->op == AstNodeKind::Variable &&
                                  c->syms[node_at(c, callee)->a].kind ==
                                      AstSymbolKind::Function
                              ? node_at(c, callee)->a
                              : 0;
            uint32_t p1 = fs && c->syms[fs].psyms && f->n == 1
                              ? c->lists[c->syms[fs].psyms - 1]
                              : 0;
            diag::Span cr = node_range(c, callee);

            if (p1 && !c->syms[p1].name)
                p1 = 0;
            if (args.size() < f->n) {
                if (p1)
                    report(c, "error", c->previous.loc, common::vspan(&cr, 1),
                           {},
                           "too few arguments to function call, single "
                           "argument '%.*s' was not specified",
                           identifier_length(c->syms[p1].name),
                           identifier_string(c->syms[p1].name));
                else
                    report(c, "error", c->previous.loc, common::vspan(&cr, 1),
                           {},
                           "too few arguments to function call, %sexpected %u, "
                           "have %u",
                           v, f->n, args.size());
            } else {
                std::array<diag::Span, 2> r = {
                    cr,
                    {.b = node_range(c, args[f->n]).b,
                     .e = node_range(c, args[args.size() - 1]).e}};

                if (p1)
                    report(c, "error", r[1].b, r, {},
                           "too many arguments to function call, expected "
                           "single argument '%.*s', have %u arguments",
                           identifier_length(c->syms[p1].name),
                           identifier_string(c->syms[p1].name), args.size());
                else
                    report(c, "error", r[1].b, r, {},
                           "too many arguments to function call, expected %u, "
                           "have %u",
                           f->n, args.size());
            }
            if (fs) {
                const Sym *y = &c->syms[fs];
                diag::Span pr = {.b = y->plb, .e = y->ple};
                size_t len = 0;
                const char *t{};
                if (y->ple > y->plb)
                    t = pp::source_text(c->p, y->plb, y->ple, &len);

                if (t) {
                    while (len && (t[len - 1] == ' ' || t[len - 1] == '\t' ||
                                   t[len - 1] == '\n'))
                        len--;
                    pr.e = pr.b + static_cast<uint32_t>(len);
                }
                report(c, "note", y->loc, common::vspan(&pr, t && len ? 1 : 0),
                       {}, "'%.*s' declared here", identifier_length(y->name),
                       identifier_string(y->name));
            }
            return node_error_new(
                c, loc); /* clang: the arguments are not converted */
        }
    }
    {
        uint32_t fs = node_at(c, callee)->op == AstNodeKind::Variable &&
                              c->syms[node_at(c, callee)->a].kind ==
                                  AstSymbolKind::Function
                          ? node_at(c, callee)->a
                          : 0;

        if (fs && format_check_attribute(c, fs) && args.size() <= 64 &&
            !c->unevaluated) {
            fmt = fs;
        } else {
            fmt = 0;
        }
    }
    for (uint32_t i = 0; i < args.size(); i++) {
        uint32_t a = args[i];

        f = type_at(c, ft);
        if (fmt) {
            AstTypeKind k = type_kind(c, node_at(c, a)->ty);

            if (k == AstTypeKind::Array) {
                atd[i] = 0;
            } else {
                atd[i] = typedef_sugar_expression(c, a);
            }
            aty[i] = node_bitfield(c, a) ? 0
                     : k == AstTypeKind::Array
                         ? type_pointer(c, type_at(c, node_at(c, a)->ty)->base)
                     : k == AstTypeKind::Function
                         ? 0
                         : ast_type_unqualified(node_at(c, a)->ty);
        }
        if (!(f->flags & AstTypeFlagNoPrototype) && i < f->n) {
            c->cv_fn = node_at(c, callee)->op == AstNodeKind::Variable &&
                               c->syms[node_at(c, callee)->a].kind ==
                                   AstSymbolKind::Function
                           ? node_at(c, callee)->a
                           : 0;
            c->cv_arg = i;
            c->cv_callee = node_range(c, callee).b;
            a = conversion_apply_as(
                c, conversion_decay(c, a),
                ast_type_unqualified(c->types.params[f->aux + i]),
                ConversionContext::Argument,
                loc); /* (clang: the parameter type without its top-level qualifiers) */
            c->cv_fn = 0;
        } else {
            /* default argument promotions */
            a = node_rvalue(c, a);
            if (!(node_at(c, a)->flags & AstNodeFlagError) &&
                !type_complete(c, node_at(c, a)->ty)) {
                diag::Span r = node_range(c, a);

                report(c, "error", r.b, common::vspan(&r, 1), {},
                       "argument type '%s' is incomplete",
                       tyname(c, node_at(c, a)->ty));
                report_forward_note(c, node_at(c, a)->ty);
                a = node_error_new(c, node_at(c, a)->loc);
            }
            if (type_kind(c, node_at(c, a)->ty) == AstTypeKind::Float)
                a = cast_insert(c, a, type_basic(AstTypeKind::Double),
                                AstCastKind::FloatToFloat);
        }
        args[i] = a;
        aflags |= node_at(c, a)->flags;
    }
    if (node_at(c, callee)->op == AstNodeKind::Variable &&
        c->syms[node_at(c, callee)->a].kind == AstSymbolKind::Function &&
        !c->unevaluated)
        call_nonnull_check(c, node_at(c, callee)->a, ft, args.data(),
                           args.size());
    if (fmt)
        format_check(c, fmt, args.data(), aty.data(), atd.data(), args.size());
    if (!c->o->no_builtin && !library_builtin_is_disabled(c->o, "strncmp", 7) &&
        args.size() == 3 && node_at(c, callee)->op == AstNodeKind::Variable &&
        c->syms[node_at(c, callee)->a].kind == AstSymbolKind::Function &&
        (c->syms[node_at(c, callee)->a].flags & AstSymbolFlagGlobal) &&
        c->syms[node_at(c, callee)->a].sc != AstStorageClass::Static &&
        !(c->syms[node_at(c, callee)->a].attrs &&
          c->attr[c->syms[node_at(c, callee)->a].attrs].asmname)) {
        int nl = 0;
        const char *nm =
            identifier_name(c->syms[node_at(c, callee)->a].name, &nl);
        if (nl == 7 && !memcmp(nm, "strncmp", 7) && f->n == 3 &&
            !(f->flags & (AstTypeFlagNoPrototype | AstTypeFlagVariadic)) &&
            type_is_compatible(c, ft,
                               builtin_signature_function_type(c, "iSSz"))) {
            uint32_t folded = builtin_strncmp_zero_fold(c, &args, loc);
            if (folded)
                return folded;
        }
    }
    if (!c->o->no_builtin && node_at(c, callee)->op == AstNodeKind::Variable &&
        c->syms[node_at(c, callee)->a].kind == AstSymbolKind::Function) {
        const Sym *y = &c->syms[node_at(c, callee)->a];
        if ((y->flags & AstSymbolFlagGlobal) &&
            y->sc != AstStorageClass::Static &&
            !(y->attrs && c->attr[y->attrs].asmname) && !c->in_musttail &&
            !library_builtin_is_disabled(
                c->o, identifier_string(y->name),
                static_cast<size_t>(identifier_length(y->name)))) {
            uint32_t result = builtin_fp_sign_build(
                c, identifier_string(y->name),
                static_cast<size_t>(identifier_length(y->name)), ft, &args,
                loc);
            if (!result)
                result = builtin_fast_math_build(
                    c, identifier_string(y->name),
                    static_cast<size_t>(identifier_length(y->name)), ft, &args,
                    loc);
            if (result) {
                node_at(c, result)->flags |= aflags & AstNodeFlagError;
                return result;
            }
        }
    }
    if (!c->o->no_builtin && args.size() == 1 &&
        node_at(c, callee)->op == AstNodeKind::Variable &&
        c->syms[node_at(c, callee)->a].kind == AstSymbolKind::Function &&
        (c->syms[node_at(c, callee)->a].flags & AstSymbolFlagGlobal) &&
        c->syms[node_at(c, callee)->a].sc != AstStorageClass::Static &&
        !(c->syms[node_at(c, callee)->a].attrs &&
          c->attr[c->syms[node_at(c, callee)->a].attrs].asmname) &&
        !library_builtin_is_disabled(
            c->o, identifier_string(c->syms[node_at(c, callee)->a].name),
            static_cast<size_t>(
                identifier_length(c->syms[node_at(c, callee)->a].name)))) {
        /* clang: abs, labs and llabs declared with their library types are builtins (inline) */
        int nl = 0;
        const AstTypeKind k = type_kind(c, type_at(c, ft)->base);
        const char *nm =
            identifier_name(c->syms[node_at(c, callee)->a].name, &nl);

        if (f->n == 1 && type_kind(c, c->types.params[f->aux]) == k) {
            uint32_t absolute =
                builtin_abs_build(c, nm, static_cast<size_t>(nl), args[0], loc);
            if (absolute)
                return absolute;
        }
        if (k == AstTypeKind::Double && f->n == 1 &&
            !(f->flags & (AstTypeFlagNoPrototype | AstTypeFlagVariadic)) &&
            type_kind(c, c->types.params[f->aux]) == AstTypeKind::Double &&
            c->syms[node_at(c, callee)->a].sc != AstStorageClass::Static) {
            uint32_t narrowed = builtin_narrow_math_build(
                c, nm, static_cast<size_t>(nl), args[0], loc);
            if (narrowed)
                return narrowed;
        }
        /* clang folds the libm functions on a constant (double f(double)) */
        struct Row {
            const char *s;
            double (*f)(double);
        };
        static constexpr auto mf = std::to_array<Row>({
            {.s = "sin", .f = sin},
            {.s = "cos", .f = cos},
            {.s = "tan", .f = tan},
            {.s = "exp", .f = exp},
            {.s = "log", .f = log},
            {.s = "sqrt", .f = sqrt},
            {.s = "fabs", .f = fabs},
            {.s = "floor", .f = floor},
            {.s = "ceil", .f = ceil},
            {.s = "log10", .f = log10},
            {.s = "atan", .f = atan},
        });
        Value cv{};

        if (k == AstTypeKind::Double && f->n == 1 &&
            type_kind(c, c->types.params[f->aux]) == AstTypeKind::Double &&
            eval(c, args[0], &cv) && cv.kind == ValueKind::Float)
            for (size_t q = 0; q < std::size(mf); q++)
                if (static_cast<size_t>(nl) == strlen(mf[q].s) &&
                    !memcmp(nm, mf[q].s, static_cast<size_t>(nl))) {
                    double r = mf[q].f(cv.f);

                    if (r == r && (q != 5 || cv.f >= 0) &&
                        (q != 4 && q != 9 ? 1 : cv.f > 0))
                        return node_float_new(
                            c, r, type_basic(AstTypeKind::Double), loc);
                }
    }
    if (node_at(c, callee)->op == AstNodeKind::Variable) {
        const Sym *fns = &c->syms[node_at(c, callee)->a];
        if (fns->attrs && c->attr[fns->attrs].interrupt)
            report_error(c, loc,
                         "interrupt service routine cannot be called directly");
    }
    if (node_at(c, callee)->op == AstNodeKind::Variable &&
        !(aflags & AstNodeFlagError)) {
        const Sym *y = &c->syms[node_at(c, callee)->a];
        if (y->kind == AstSymbolKind::Function && !y->body &&
            (y->flags & AstSymbolFlagGlobal) &&
            !(y->flags & AstSymbolFlagDefined) &&
            y->sc != AstStorageClass::Static &&
            !(y->attrs && c->attr[y->attrs].asmname)) {
            uint32_t made = x86_header_call_build(
                c, identifier_string(y->name),
                static_cast<size_t>(identifier_length(y->name)), args.data(),
                args.size(), loc);
            if (made)
                return made;
        }
    }
    /* a standard name means the library's function, whether or not this unit
       defines it, as clang (-fno-builtin-NAME: the program's own) */
    if (node_at(c, callee)->op == AstNodeKind::Variable &&
        !(aflags & AstNodeFlagError)) {
        const Sym *y = &c->syms[node_at(c, callee)->a];
        const char *name = identifier_string(y->name);
        auto length = static_cast<size_t>(identifier_length(y->name));
        bool known = !c->o->no_builtin &&
                     !library_builtin_is_disabled(c->o, name, length);
        /* (clang: GNU's name of it, no strict mode's; one of another type is
           the program's) */
        if (known && length == 6 && !memcmp(name, "alloca", 6))
            known = !c->o->strict_std && has_type_of_alloca(c, y->ty);

        if (is_microsoft_alloca(c, y->name)) {
            name = "alloca";
            length = 6;
            known = true;
        }

        if (known && y->kind == AstSymbolKind::Function &&
            (y->flags & AstSymbolFlagGlobal) &&
            y->sc != AstStorageClass::Static &&
            !(y->attrs && c->attr[y->attrs].asmname)) {
            uint32_t made = library_forward_build(
                c, name, length, ast_type_unqualified(type_at(c, ft)->base),
                args.data(), args.size(), loc);
            if (made)
                return made;
        }
    }
    n = node_new(c, AstNodeKind::Call,
                 ast_type_unqualified(type_at(c, ft)->base), loc);
    node_at(c, n)->a = fn;
    node_at(c, n)->b = id_list_freeze(c, &args);
    node_at(c, n)->c = args.size();
    node_at(c, n)->flags |=
        aflags &
        AstNodeFlagError; /* clang: a call with an invalid argument is invalid */
    return n;
}

} // namespace cc

} // extern "C++"
