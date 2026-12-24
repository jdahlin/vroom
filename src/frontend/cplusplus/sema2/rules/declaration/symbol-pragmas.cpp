/*
 * symbol-pragmas.cpp: [ext:gnu_pragmas] the pragmas that ask something of
 * the symbols of declarations written elsewhere: #pragma weak and
 * redefine_extname (GCC manual, Weak Pragmas and Symbol-Renaming Pragmas).
 *
 * [impl.clang]: a pragma applies to what its name finds in the global
 * namespace where it is written, whatever its language linkage; when that is
 * nothing, to the entity with C language linkage declared later.
 */
#include "symbol-pragmas.h"

namespace cplusplus::sema2
{

static void apply_weak(Context &context, const SymbolPragma &pragma,
                       Declaration entity)
{
    if (pragma.other) {
        context.report(pragma, DiagnosticId::PragmaWeakAliasNotSupported);
        return;
    }
    if (entity.has_internal_linkage()) {
        context.report(pragma, DiagnosticId::AttributeWeakStatic);
        return;
    }
    SymbolAttributes asked;
    asked.weak = true;
    entity.add_symbol_attributes(context, asked);
}

static void apply_external_name(Context &context, const SymbolPragma &pragma,
                                Declaration entity)
{
    if (!entity.has_c_language_linkage() || entity.has_internal_linkage()) {
        context.report_not_applied(pragma, entity.as_variable().has_value());
        return;
    }
    /* (an asm label or an earlier pragma named it already) */
    if (entity.symbol_attributes().asm_label)
        return;
    SymbolAttributes asked;
    asked.asm_label = Name(pragma.other);
    entity.add_symbol_attributes(context, asked);
}

/* what the pragma is of: "weak name = other" is of other, which name is an
   alias of */
static Name subject(const SymbolPragma &pragma)
{
    if (pragma.weak && pragma.other)
        return Name(pragma.other);
    return Name(pragma.name);
}

static void apply(Context &context, const SymbolPragma &pragma,
                  Declaration entity)
{
    if (pragma.weak)
        apply_weak(context, pragma, entity);
    else
        apply_external_name(context, pragma, entity);
}

void SymbolPragmaRules::declared(Declaration entity)
{
    bool global = entity.scope() == context.global_scope();
    size_t kept = 0;
    for (const SymbolPragma &p : context.symbol_pragmas_waiting) {
        /* (redefine_extname of another entity of its name is reported) */
        if (subject(p) == entity.name() &&
            (entity.has_c_language_linkage() || (!p.weak && global)))
            apply(context, p, entity);
        else
            context.symbol_pragmas_waiting[kept++] = p;
    }
    context.symbol_pragmas_waiting.resize(kept);
}

void SymbolPragmaRules::apply_first(size_t count)
{
    for (; context.symbol_pragmas_read < count; context.symbol_pragmas_read++) {
        SymbolPragma p = context.symbol_pragma(context.symbol_pragmas_read);
        auto found = context.global_scope().find(subject(p));
        if (!found || (!found->as_function() && !found->as_variable()))
            context.symbol_pragmas_waiting.append(p);
        else if (!p.weak || p.other || !found->is_defined())
            /* (one defined before the pragma is emitted as it was) */
            apply(context, p, *found);
    }
}

void SymbolPragmaRules::before(SyntaxRef written)
{
    if (context.symbol_pragma_count() > context.symbol_pragmas_read)
        [[unlikely]]
        apply_first(context.symbol_pragmas_before(written));
}

void SymbolPragmaRules::finish()
{
    apply_first(context.symbol_pragma_count());
    for (SymbolPragma p : context.symbol_pragmas_waiting) {
        if (!p.weak)
            continue;
        /* (of "weak name = other", other) */
        if (p.other)
            p.name = p.other;
        context.report(p, DiagnosticId::WeakIdentifierUndeclared);
    }
}

} // namespace cplusplus::sema2
