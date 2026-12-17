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

VCC_HANDLE_OF(Variable, variable,
              x.kind == Entity::Kind::Variable && !x.nonstatic_member)
#undef VCC_HANDLE_OF

inline sema::VariableDeclaration
SemanticAnalysis::new_variable(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Variable, name, scope)};
}

} // namespace cplusplus

#endif
