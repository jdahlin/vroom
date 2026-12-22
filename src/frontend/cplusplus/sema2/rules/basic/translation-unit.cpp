/*
 * translation-unit.cpp: [basic.link] Program and linkage.
 *
 *     translation-unit:
 *         declaration-seq_opt
 *         global-module-fragment_opt module-declaration declaration-seq_opt private-module-fragment_opt
 */
#include "../declaration/declarations.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

void DeclarationRules::translation_unit(syntax::TranslationUnit written)
{
    /* [module.unit]/1: a module unit is one with a module-declaration */
    if (written.module_declaration()) {
        context.not_yet(written, "module.unit", "a module unit");
        return;
    }
    /* [basic.link]/1: "A translation unit consists of a sequence of
       declarations." */
    for (syntax::Declaration d : written.declaration_seq().declarations())
        declaration(d);
    /* (each may use what the other defines) */
    TemplateRules(context).define_awaited();
    TemplateRules(context).define_constructed_members();
    TemplateRules(context).define_awaited();
    TemplateRules(context).define_constructed_members();
}

} // namespace cplusplus::sema2
