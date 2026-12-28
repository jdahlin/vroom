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
    /* [basic.def.odr]/13: `written`, not in a named module's purview, may be
       what several units have, the same tokens at the same place of a header:
       `repeated` when another unit had it, and this one now does too; else the
       number to give declared() what it declares by (none: no such one) */
    static constexpr uint32_t repeated = UINT32_MAX;
    Optional<uint32_t> repeats(syntax::Declaration written);
    /* [module.private.frag]/1: ... and its private module fragment */
    void private_fragment(PrivateModuleFragment written);
    /* [module.import]: a module-import-declaration */
    void import_declaration(ModuleImportDeclaration written);
    /* [impl.clang]: the virtual tables of the unit's classes, which are in its
       object, use their functions */
    void define_tables(Scope region);
    /* [module.interface]/1: an export-declaration */
    void export_declaration(ExportDeclaration written);
    /* ... what was declared after `last`, exported */
    void exported_names(Optional<Declaration> last);
    /* [module.interface]/5: a using-declarator that names `target` */
    Checked exported_target(SyntaxElement id, Declaration target);

  private:
    /* the import whose declaration `written` is; what it imports analysed */
    void import(SyntaxElement written, SyntaxElement unit, Name module);
    Optional<uint64_t> repeatable(syntax::Declaration written);
    void imported_unit(SyntaxElement unit, ModuleUnitNumber number);
    Context &context;
};

} // namespace cplusplus::sema2
