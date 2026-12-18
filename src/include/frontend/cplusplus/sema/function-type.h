/*
 * sema/function-type.h: the handle of a function ([dcl.fct]), complete above
 * semantic_analysis so that its records hold functions.  Included by sema.h;
 * inline definitions and the declaring handle in sema/function.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_TYPE_H

namespace cplusplus::sema
{

/* [dcl.fct]: a function, a member function or a specialization of a
   function template */
class Function : public Declared
{
  public:
    Function() = default;
    /* [basic.scope]: the scope it introduces */
    Scope scope() const;
    friend bool operator==(Function a, Function b)
    {
        return a.id == b.id;
    }
    bool member() const;
    bool nonstatic_member() const;
    /* [class.ctor], [class.dtor] */
    bool constructor() const;
    bool destructor() const;
    /* [dcl.fct.def.delete], [dcl.fct.def.default] */
    bool deleted() const;
    /* [class.mem.general]: declared by the implementation, not written */
    bool implicit() const;
    /* [dcl.fct]: its type, for the parameters and the result */
    FunctionType signature() const;
    /* [dcl.constexpr] */
    bool constexpr_function() const;
    /* [class.conv.ctor]: explicit */
    bool explicit_function() const;
    bool defaulted() const;
    /* also by a declaration not yet analysed, = delete or = default */
    bool deleted_as_declared() const;
    bool defaulted_as_declared() const;
    bool non_throwing_as_declared() const;
    /* [class.copy.ctor]: the first parameter is an rvalue reference */
    bool first_parameter_rvalue_reference() const;
    uint32_t trailing_default_arguments() const;
    /* [new.delete.placement]: the global placement operator new */
    bool reserved_placement() const;
    /* [class.friend]/6 */
    bool defined_by_friend() const;

  protected:
    using Declared::Declared;

  private:
    friend struct ConstructorSteps;
    friend class cplusplus::SemanticAnalysis;
};

} // namespace cplusplus::sema

#endif
