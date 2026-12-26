/*
 * functions.h: [dcl.fct] the function a declarator declares, again or for
 * the first time, at namespace or at block scope.
 */
#pragma once

#include "declarations.h"

namespace cplusplus::sema2
{

class FunctionRules
{
  public:
    /* `deferred`: DeclaratorPlace::deferred, of a declaration in a class */
    explicit FunctionRules(DeclarationRules &rules,
                           Optional<DeferredMembers &> deferred = {})
        : rules(rules), context(rules.context), deferred(deferred)
    {
    }
    /* ... its steps */
    struct WrittenFunction;
    /* [dcl.fct]/8, [basic.link]/11: a redeclaration's is the earlier's */
    /* (`nothrow`: the later declaration has GNU's attribute) */
    Checked same_exception_specification(SyntaxElement id, Function earlier,
                                         ParameterList later,
                                         bool nothrow = false);
    static bool has_dependent_type(Function function);
    /* [temp.inst]/1: the block-scope declaration of a function in a
       template's specialization, `pattern` the template's */
    Analysed<Function>
    instantiated_block_function(Function pattern, Type returns,
                                const FunctionParameters &made);
    /* [dcl.attr.noreturn]/1: the noreturn attribute of a declaration of
       `function`, among `leading` and its declarator's, is its first
       declaration's too */
    Checked noreturn_declared(const DeclaratorMeaning &meaning,
                              SyntaxElement leading, Function function,
                              bool first);
    /* ... whose definition may be an imported function's only when it is
       inline */
    Checked import_defined(const DeclaratorMeaning &meaning, Function defined);
    DeclaratorMeaning through_function_type(const DeclaratorMeaning &meaning);
    Checked function_declarator(const DeclaratorMeaning &meaning,
                                const syntax::InitDeclaratorParts &parts,
                                const DeclSpecifiers &specifiers);
    /* [dcl.fct]: the function a function declarator declares, new or
       redeclared */
    Analysed<Function> function_declaration(const DeclaratorMeaning &meaning,
                                            Type returns,
                                            const DeclSpecifiers &specifiers);
    /* [namespace.memdef]/3: the function of `name` and `parameters` that
       `target` has, a friend's not yet declared there too
       (block-declaration.cpp) */
    Optional<Function> earlier_function(Scope target, Name name,
                                        ParameterList parameters);
    /* [over.load]/2.1, [dcl.constexpr]/1, [except.spec]: a friend or
       block-scope declaration of `earlier` agrees with it */
    Checked redeclares(SyntaxElement id, Function earlier, Type returns,
                       ParameterList parameters, ConstexprKind constexpr_);

  private:
    bool declared_here(Function function) const;
    Analysed<Function> function_entity(const DeclaratorMeaning &meaning,
                                       Type returns,
                                       const DeclSpecifiers &specifiers);
    Checked no_object_qualifiers(const DeclaratorMeaning &meaning,
                                 Type returns);
    Analysed<bool> declares_main(const WrittenFunction &written);
    Analysed<Optional<Function>> same_function(const WrittenFunction &written,
                                               Declaration previous,
                                               LookupEntry entry);
    Checked redeclared_function(const WrittenFunction &written,
                                Function earlier);
    Checked revealed_friend(const WrittenFunction &written, Function hidden);
    Analysed<Function> first_declared_function(const WrittenFunction &written,
                                               bool is_main);
    /* `declared`, new, when it is the builtin's */
    Checked alloca_declared(const DeclaratorMeaning &meaning,
                            Function declared);
    /* [basic.link]/6: the member of the innermost enclosing namespace a
       block-scope declaration names (block-declaration.cpp) */
    Analysed<Function> block_function(const DeclaratorMeaning &meaning,
                                      Type returns,
                                      const DeclSpecifiers &specifiers);
    DeclarationRules &rules;
    Context &context;
    const Optional<DeferredMembers &> deferred;
};

} // namespace cplusplus::sema2
