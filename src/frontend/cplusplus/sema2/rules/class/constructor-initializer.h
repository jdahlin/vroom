/*
 * constructor-initializer.h: [class.base.init] a constructor's ctor-initializer.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class ConstructorInitializerRules
{
  public:
    explicit ConstructorInitializerRules(DeclarationRules &rules)
        : rules(rules), context(rules.context)
    {
    }
    /* [class.base.init]: a constructor's ctor-initializer, if written */
    /* (`at`: where the constructor is defined) */
    Checked ctor_initializer(Function constructor, CtorInitializer written,
                             Location at);
    /* [class.base.init]/2: whether a mem-initializer may designate `named`
       in a constructor of `of`: itself, or a direct or virtual base */
    static bool initializable_class(Class of, Class named);
    /* [class.base.init]/4, /13: `target` is not among the subobjects
       `initialized` already, nor another member of a union of one of them;
       asked again of a specialization's */
    static Checked initialized_once(Context &context, Location at,
                                    Declaration target,
                                    const OwnedArray<Declaration> &initialized);

  private:
    Analysed<Declaration>
    initialized_subobject(Class of, const syntax::MemInitializerParts &parts);
    Checked mem_initializer(Class of, const syntax::MemInitializerParts &parts,
                            OwnedArray<Declaration> &initialized,
                            OwnedArray<Expression> &initializers);
    Analysed<Expression>
    subobject_initializer(Type type, const syntax::MemInitializerParts &parts,
                          bool base);
    DeclarationRules &rules;
    Context &context;
};

} // namespace cplusplus::sema2
