/*
 * modules.h: [module] module units, imports and exported declarations.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class ModuleRules
{
  public:
    explicit ModuleRules(Context &context) : context(context)
    {
    }
    /* [module.unit]: the purview a module-declaration begins */
    void purview(ModuleDeclaration written);
    /* [module.private.frag]/1: ... and its private module fragment */
    void private_fragment(PrivateModuleFragment written);
    /* [module.import]: a module-import-declaration */
    void import_declaration(ModuleImportDeclaration written);
    /* [module.interface]/1: an export-declaration */
    void export_declaration(ExportDeclaration written);
    /* ... what was declared after `last`, exported */
    void exported_names(Optional<Declaration> last);
    /* [module.interface]/5: a using-declarator that names `target` */
    Checked exported_target(SyntaxElement id, Declaration target);

  private:
    /* (no compiled interface is found of any) */
    void not_found(SyntaxElement written, Name module);
    Context &context;
};

} // namespace cplusplus::sema2
