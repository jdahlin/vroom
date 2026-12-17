/*
 * sema/function.h: [dcl.fct]: a function.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_H

namespace cplusplus::sema
{

/* [dcl.fct]: a function, a member function or a specialization of a
   function template */
class Function : public Declared
{
  public:
    Function() = default;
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

  private:
  protected:
    using Declared::Declared;

  private:
    friend struct ConstructorSteps;
    friend class cplusplus::SemanticAnalysis;
};

class FunctionDeclaration : public Declaring<Function>
{
  public:
    void declare_exceptions(const ExceptionSpecification &declared) const;
    /* [class.mfct.non.static]: it has `this`, qualified as written */
    void declare_nonstatic_member(Qualifiers cv = {},
                                  RefQualifier ref = RefQualifier::None) const;
    /* [class.ctor], [class.dtor] */
    void declare_special_member(Entity::SpecialMember which) const;
    /* [over.oper] */
    void declare_operator(PreprocessingOpOrPunc op) const;
    void declare_operator() const;
    void declare_explicit(bool is_explicit) const;
    /* [dcl.fct.def.delete] */
    void declare_deleted(bool is_deleted) const;
    /* [special]: declared and defined by the implementation, inline */
    void define_implicitly() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

inline bool Function::member() const
{
    return enclosing().class_scope();
}
inline bool Function::nonstatic_member() const
{
    return entity().nonstatic_member;
}
inline bool Function::constructor() const
{
    return entity().special == Entity::SpecialMember::Constructor;
}
inline bool Function::destructor() const
{
    return entity().special == Entity::SpecialMember::Destructor;
}
inline bool Function::deleted() const
{
    return entity().deleted;
}
inline bool Function::defaulted() const
{
    return entity().defaulted;
}
inline bool Function::implicit() const
{
    return entity().implicit;
}
inline bool Function::constexpr_function() const
{
    return entity().constexpr_;
}
inline bool Function::explicit_function() const
{
    return entity().explicit_;
}
inline void FunctionDeclaration::declare_exceptions(
    const ExceptionSpecification &declared) const
{
    record().exceptions = declared;
}
inline void
FunctionDeclaration::declare_nonstatic_member(Qualifiers cv,
                                              RefQualifier ref) const
{
    Entity &x = record();
    x.nonstatic_member = true;
    x.member_cv = cv;
    x.member_ref = ref;
}
inline void
FunctionDeclaration::declare_special_member(Entity::SpecialMember which) const
{
    record().special = which;
}
inline void
FunctionDeclaration::declare_operator(PreprocessingOpOrPunc op) const
{
    declare_operator();
    writer->entity_table.set(record(), &EntityDetails::implemented, op);
}
inline void FunctionDeclaration::declare_operator() const
{
    record().operator_function = true;
}
inline void FunctionDeclaration::declare_explicit(bool is_explicit) const
{
    record().explicit_ = is_explicit;
}
inline void FunctionDeclaration::declare_deleted(bool is_deleted) const
{
    record().deleted = is_deleted;
}
inline void FunctionDeclaration::define_implicitly() const
{
    Entity &x = record();
    x.inline_ = true;
    x.defined = true;
    x.implicit = true;
}
inline FunctionType Function::signature() const
{
    return analysis->signature(id);
}

} // namespace cplusplus::sema

namespace cplusplus
{

#define VCC_HANDLE_OF(Name, lower, condition)                                  \
    inline Optional<sema::Name> SemanticAnalysis::as_##lower(EntityIndex e)    \
        const                                                                  \
    {                                                                          \
        if (!e)                                                                \
            return {};                                                         \
        const Entity &x = entity_table[e];                                     \
        if (!(condition))                                                      \
            return {};                                                         \
        return sema::Name(*this, e);                                           \
    }                                                                          \
    inline sema::Name SemanticAnalysis::lower##_of(EntityIndex e) const        \
    {                                                                          \
        return as_##lower(e).value();                                          \
    }

VCC_HANDLE_OF(Function, function, x.kind == Entity::Kind::Function)
#undef VCC_HANDLE_OF

inline sema::FunctionDeclaration
SemanticAnalysis::new_function(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Function, name, scope)};
}

} // namespace cplusplus

#endif
