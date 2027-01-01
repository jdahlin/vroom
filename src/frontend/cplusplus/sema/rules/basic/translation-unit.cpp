/*
 * translation-unit.cpp: [basic.link] Program and linkage.
 *
 *     translation-unit:
 *         declaration-seq_opt
 *         global-module-fragment_opt module-declaration declaration-seq_opt private-module-fragment_opt
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_expression;
import :rules_module;
import :rules_basic;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

/* [impl.clang]: with -fms-compatibility every translation unit starts with a
   declaration of ::size_t, as MSVC's */
static void predeclare_size_t(Context &context, SyntaxElement written)
{
    if (context.microsoft_compatible())
        context.declare_type_alias(context.location(written),
                                   context.name_of("size_t"),
                                   Type::fundamental(context.size_type()));
}

/* [ext:clang_objective_c]: ... and of Objective-C's typedef-names, pointers
   to the classes its runtime defines */
static void predeclare_objective_c(Context &context, SyntaxElement written)
{
    if (!context.has_objective_c())
        return;
    struct Predeclared {
        const char *type;
        const char *to;
    };
    static constexpr auto types = std::to_array<Predeclared>({
        {.type = "id", .to = "objc_object"},
        {.type = "Class", .to = "objc_class"},
        {.type = "SEL", .to = "objc_selector"},
    });
    const Location at = context.location(written);
    for (const Predeclared &p : types) {
        const Class to =
            context.declare_class(at, context.name_of(p.to), ClassKey::Struct);
        context.declare_type_alias(at, context.name_of(p.type),
                                   context.pointer_to(Type::of_class(to)));
    }
}

/* [basic.link]/1: one declaration of the translation unit's sequence; the
   syntax before the next one is not read again (Context::keeps_syntax) */
static void sequence_declaration(Context &context,
                                 DeclarationRules &declarations,
                                 syntax::Declaration d)
{
    context.analysed_declaration = d;
    context.declaration_begins = context.next_declaration();
    if (context.watch())
        (*context.watch()).analyses(context.location(d).token_number());
    declarations.declaration(d);
    context.declaration_analysed();
}

/* [impl.clang]: d declares a builtin's function (parser/builtin-definitions.cpp),
   which stands behind the declarations that name it */
static bool declares_builtin(Context &context, SyntaxElement d)
{
    return context.of_builtins(context.location(d));
}

/* ... so it is analysed before them.  (Its syntax goes with the unit's last) */
static void builtin_ahead(Context &context, DeclarationRules &declarations,
                          syntax::Declaration d)
{
    if (!declares_builtin(context, d))
        return;
    context.analysed_declaration = d;
    const DeclarationIndex first = context.next_declaration();
    context.declaration_begins = first;
    declarations.declaration(d);
    context.builtins_declared(first);
    context.analysed_declaration = SyntaxElement();
}

void analyse_leading_declarations(Context &context,
                                  const OwnedArray<NodeIndex> &parsed)
{
    if (parsed.empty())
        return;
    if (context.module_imports().unit_count() > 1)
        context.follow_module_units();
    const SyntaxElement first{SyntaxRef(parsed[0])};
    predeclare_size_t(context, first);
    predeclare_objective_c(context, first);
    DeclarationRules declarations(context);
    for (NodeIndex node : parsed)
        builtin_ahead(context, declarations, syntax::Declaration(node));
    for (NodeIndex node : parsed)
        if (!declares_builtin(context, SyntaxElement(SyntaxRef(node))))
            sequence_declaration(context, declarations,
                                 syntax::Declaration(node));
}

bool analyse_units_ahead(Context &context, const OwnedArray<NodeIndex> &parsed)
{
    if (parsed.empty())
        return false;
    context.follow_module_units();
    context.units_ahead = true;
    const SyntaxElement first{SyntaxRef(parsed[0])};
    predeclare_size_t(context, first);
    predeclare_objective_c(context, first);
    for (NodeIndex node : parsed)
        if (!ModuleRules(context).ahead(SyntaxElement(SyntaxRef(node))))
            return false;
    return true;
}

void analyse_translation_unit(Context &context, syntax::TranslationUnit written,
                              uint32_t leading)
{
    if (context.module_imports().unit_count() > 1)
        context.follow_module_units();
    if (!leading && !context.units_ahead) {
        predeclare_size_t(context, written);
        predeclare_objective_c(context, written);
    }
    analyse_module_unit(context, written, leading);
}

void analyse_module_unit(Context &context, syntax::TranslationUnit written,
                         uint32_t leading)
{
    DeclarationRules declarations(context);
    PrivateModuleFragment last = written.private_module_fragment();
    if (context.has_builtins()) {
        uint32_t read = 0;
        for (syntax::Declaration d : written.declaration_seq().declarations())
            if (read++ >= leading)
                builtin_ahead(context, declarations, d);
        if (last)
            for (syntax::Declaration d : last.declaration_seq().declarations())
                builtin_ahead(context, declarations, d);
    }
    /* [module.global.frag]/1: its declarations are attached to the global
       module; the module-declaration it needs is after it (clang's words) */
    if (GlobalModuleFragment fragment = written.global_module_fragment()) {
        if (!written.module_declaration())
            context.ill_formed(
                context.behind_precompiled(fragment.first_token(),
                                           fragment.end_token()),
                "module.global.frag",
                "missing 'module' declaration at end of global "
                "module fragment introduced here");
        for (syntax::Declaration d : fragment.declaration_seq().declarations())
            sequence_declaration(context, declarations, d);
    }
    /* [module.unit]/1: a module unit is one with a module-declaration */
    if (ModuleDeclaration module = written.module_declaration())
        ModuleRules(context).purview(module);
    /* [basic.link]/1: "A translation unit consists of a sequence of
       declarations." */
    /* (the leading ones are analysed: the sequence's first) */
    uint32_t met = 0;
    for (syntax::Declaration d : written.declaration_seq().declarations())
        if (met++ >= leading && !declares_builtin(context, d))
            sequence_declaration(context, declarations, d);
    if (last) {
        ModuleRules(context).private_fragment(last);
        for (syntax::Declaration d : last.declaration_seq().declarations())
            if (!declares_builtin(context, d))
                sequence_declaration(context, declarations, d);
    }
}

void end_of_translation_unit(Context &context)
{
    SymbolPragmaRules(context).finish();
    if (context.module_name() || context.several_module_units())
        ModuleRules(context).define_tables(context.global_scope());
    TemplateRules(context).define_used();
    (void)ConstantExpressionRules(context).check_addressed(none_value);
    ConstantExpressionRules(context).check_awaited();
    LinkageRules(context).check_used();
}

} // namespace cplusplus::sema

} // extern "C++"
