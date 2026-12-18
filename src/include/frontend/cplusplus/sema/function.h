/*
 * sema/function.h: [dcl.fct]: a function.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_H

namespace cplusplus::sema
{

class FunctionDeclaration : public Declaring<Function>
{
  public:
    /* [dcl.inline] */
    void declare_inline() const;
    /* [dcl.constexpr]; immediate: [dcl.consteval] */
    void declare_constexpr(bool immediate = false) const;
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
    /* [basic.stc.dynamic]: a global allocation or deallocation function */
    void declare_implicit() const;
    void declare_allocation(AllocationFunction kind) const;
    /* [except.spec]/12: no explicit noexcept-specifier, yet non-throwing */
    void declare_nothrow() const;
    /* an error in its declaration: clang recovers, the function declared */
    void declare_invalid_allocation() const;
    /* [class.static.mfct]: a member without `this` */
    void declare_static_member() const;
    /* its name bound in SCOPE, the first of that name there */
    void bind_in(Scope scope) const;
    /* the next overload of LAST's name, which it follows */
    void follow(Function last) const;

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
inline void
FunctionDeclaration::declare_allocation(AllocationFunction kind) const
{
    writer->entity_table.set(record(), &EntityDetails::allocation, kind);
}
inline void FunctionDeclaration::declare_implicit() const
{
    record().implicit = true;
}
inline void FunctionDeclaration::declare_nothrow() const
{
    record().exceptions.allows = ExceptionSpecification::Allowance::None;
}
inline void FunctionDeclaration::declare_invalid_allocation() const
{
    record().invalid_allocation = true;
}
inline void FunctionDeclaration::declare_static_member() const
{
    Entity &x = record();
    x.nonstatic_member = false;
    x.member_cv = cv_none;
    x.member_ref = RefQualifier::None;
}
inline void FunctionDeclaration::bind_in(Scope scope) const
{
    writer->entity_table.bind(scope.index(), name(), id);
}
inline void FunctionDeclaration::follow(Function last) const
{
    writer->entity_table.set(writer->entity_table[last.index()],
                             &EntityDetails::next_overload, id);
}
inline FunctionType Function::signature() const
{
    return current_analysis().signature(id);
}

inline void FunctionDeclaration::declare_inline() const
{
    record().inline_ = true;
}
inline void FunctionDeclaration::declare_constexpr(bool immediate) const
{
    record().constexpr_ = true;
    record().immediate = immediate;
}

inline Scope Function::scope() const
{
    return current_analysis().scope_at(id);
}
} // namespace cplusplus::sema

namespace cplusplus
{

VCC_HANDLE_OF(Function, function, x.kind == Entity::Kind::Function)

inline sema::FunctionDeclaration
SemanticAnalysis::declaration_of(sema::Function f)
{
    return {*this, f.index()};
}
inline sema::FunctionDeclaration
SemanticAnalysis::new_function(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Function, name, scope)};
}

} // namespace cplusplus

#endif
