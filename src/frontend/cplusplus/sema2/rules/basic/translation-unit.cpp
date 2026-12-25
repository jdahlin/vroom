/*
 * translation-unit.cpp: [basic.link] Program and linkage.
 *
 *     translation-unit:
 *         declaration-seq_opt
 *         global-module-fragment_opt module-declaration declaration-seq_opt private-module-fragment_opt
 */
#include "../declaration/symbol-pragmas.h"
#include "../expression/constant-expression.h"
#include "../module/modules.h"
#include "linkage.h"
#include "translation-unit.h"
#include "../declaration/declarations.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

static void top_level(Context &context, DeclarationRules &declarations,
                      syntax::Declaration written)
{
    declarations.declaration(written);
    SymbolPragmaRules(context).top_level_ended();
}

void analyse_translation_unit(Context &context, syntax::TranslationUnit written)
{
    DeclarationRules declarations(context);
    /* [module.global.frag]/1: its declarations are attached to the global
       module; the module-declaration it needs is after it (clang's words) */
    if (GlobalModuleFragment fragment = written.global_module_fragment()) {
        if (!written.module_declaration())
            context.ill_formed(fragment, "module.global.frag",
                               "missing 'module' declaration at end of global "
                               "module fragment introduced here");
        for (syntax::Declaration d : fragment.declaration_seq().declarations())
            top_level(context, declarations, d);
    }
    /* [module.unit]/1: a module unit is one with a module-declaration */
    if (ModuleDeclaration module = written.module_declaration())
        ModuleRules(context).purview(module);
    /* [basic.link]/1: "A translation unit consists of a sequence of
       declarations." */
    for (syntax::Declaration d : written.declaration_seq().declarations())
        top_level(context, declarations, d);
    if (PrivateModuleFragment fragment = written.private_module_fragment()) {
        ModuleRules(context).private_fragment(fragment);
        for (syntax::Declaration d : fragment.declaration_seq().declarations())
            top_level(context, declarations, d);
    }
}

void end_of_translation_unit(Context &context)
{
    SymbolPragmaRules(context).finish();
    TemplateRules(context).define_used();
    ConstantExpressionRules(context).check_addressed(none_value);
    ConstantExpressionRules(context).check_awaited();
    LinkageRules(context).check_used();
}

} // namespace cplusplus::sema2
