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

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

inline bool Function::member(const SemanticAnalysis &analysis) const
{
    return enclosing(analysis).class_scope(analysis);
}
inline bool Function::nonstatic_member(const SemanticAnalysis &analysis) const
{
    return entity(analysis).nonstatic_member;
}
inline bool Function::constructor(const SemanticAnalysis &analysis) const
{
    return entity(analysis).special == Entity::SpecialMember::Constructor;
}
inline bool Function::destructor(const SemanticAnalysis &analysis) const
{
    return entity(analysis).special == Entity::SpecialMember::Destructor;
}
inline bool Function::deleted(const SemanticAnalysis &analysis) const
{
    return entity(analysis).deleted;
}
inline bool Function::defaulted(const SemanticAnalysis &analysis) const
{
    return entity(analysis).defaulted;
}
inline bool Function::implicit(const SemanticAnalysis &analysis) const
{
    return entity(analysis).implicit;
}
inline bool Function::constexpr_function(const SemanticAnalysis &analysis) const
{
    return entity(analysis).constexpr_;
}
inline bool Function::explicit_function(const SemanticAnalysis &analysis) const
{
    return entity(analysis).explicit_;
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
inline FunctionType Function::signature(const SemanticAnalysis &analysis) const
{
    return analysis.signature(id);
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

inline Scope Function::scope(const SemanticAnalysis &analysis) const
{
    return analysis.scope_at(id);
}
} // namespace cplusplus::sema

namespace cplusplus
{

VCC_HANDLE_OF(Function, function, x.kind == Entity::Kind::Function)

inline sema::FunctionDeclaration
SemanticAnalysis::new_function(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Function, name, scope)};
}

} // namespace cplusplus

#endif
