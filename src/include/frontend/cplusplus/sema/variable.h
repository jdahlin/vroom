/*
 * sema/variable.h: [basic.pre]/6: variables and static data members.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_VARIABLE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_VARIABLE_H

namespace cplusplus::sema
{

/* [basic.pre]/6: a variable or a static data member */
class Variable : public Declared
{
  public:
    Variable() = default;
    friend bool operator==(Variable a, Variable b)
    {
        return a.id == b.id;
    }
    bool static_member() const;
    /* [basic.scope.param]: it is a function's parameter */
    bool parameter() const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* a variable; a Field once declare_nonstatic_member has made it one */
class VariableDeclaration : public Declaring<Variable>
{
  public:
    /* [dcl.inline] */
    void declare_inline() const;
    /* [dcl.constexpr]; immediate: [dcl.consteval] */
    void declare_constexpr(bool immediate = false) const;
    void declare_nonstatic_member() const;
    /* its number among the class's members ([class.mem]) */
    void declare_field_number(uint32_t number) const;
    /* [basic.stc.auto] */
    void declare_automatic() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

inline bool Variable::static_member() const
{
    return enclosing().class_scope();
}
inline bool Variable::parameter() const
{
    return !enclosing().global() &&
           analysis->entity_table[enclosing()].parameter_scope;
}
inline void VariableDeclaration::declare_nonstatic_member() const
{
    record().nonstatic_member = true;
}
inline void VariableDeclaration::declare_field_number(uint32_t number) const
{
    record().field = number;
}
inline void VariableDeclaration::declare_automatic() const
{
    record().automatic = true;
}

inline void VariableDeclaration::declare_inline() const
{
    record().inline_ = true;
}
inline void VariableDeclaration::declare_constexpr(bool immediate) const
{
    record().constexpr_ = true;
    record().immediate = immediate;
}

} // namespace cplusplus::sema

namespace cplusplus
{

VCC_HANDLE_OF(Variable, variable,
              x.kind == Entity::Kind::Variable && !x.nonstatic_member)

inline sema::VariableDeclaration
SemanticAnalysis::new_variable(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Variable, name, scope)};
}

} // namespace cplusplus

#endif
