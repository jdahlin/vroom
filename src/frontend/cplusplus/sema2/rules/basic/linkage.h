/*
 * linkage.h: [basic.link] what a declaration's type says of its linkage, and
 * [basic.def.odr]/10: the entities used here that only this translation unit
 * can define.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class LinkageRules
{
  public:
    explicit LinkageRules(Context &context) : context(context)
    {
    }
    /* [basic.link]/4: a function type naming an unnamed class or
       enumeration, or a closure type no other translation unit has */
    static bool has_unnamed_type(Type returns, ParameterList parameters);
    /* a function of a type without linkage, not declared static, was first
       declared */
    void declared(Function function);
    /* [dcl.link]/5: `id` declares `earlier` again */
    Checked redeclared(SyntaxElement id, Function earlier);
    /* [dcl.link]/6: `id` first declares `name` in its namespace, a function
       or a variable: one entity with a C language linkage one of another
       namespace ... */
    Checked c_conflict(SyntaxElement id, Name name, bool function);
    /* ... `made`, which is remembered, ... */
    void c_declared(Declaration made);
    /* ... `defined` now, though defined in another namespace */
    Checked c_redefinition(SyntaxElement id, Function defined);
    /* `used` is odr-used at `at` */
    void use(Declaration used, Location at);
    /* [impl.clang] the linkage of `used`, a specialization, is asked: so is
       that of the unnamed classes its template arguments name */
    void computed(Function used);
    /* [dcl.typedef]/9: `of`, unnamed, is given a typedef-name for linkage
       purposes; [impl.clang] ill-formed once its linkage was asked */
    Checked named_by_typedef(Class of);
    /* the end of the translation unit: every one used is defined */
    void check_used();

  private:
    void undefined(Declaration entity, Location at, bool without_linkage);
    static bool lacks_definition(Declaration entity);
    static bool type_without_linkage(Declaration entity);
    static bool of_unnamed_class(Declaration entity);
    bool arguments_without_linkage(Declaration entity) const;
    Context &context;
};

} // namespace cplusplus::sema2
