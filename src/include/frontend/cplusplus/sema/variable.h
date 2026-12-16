/*
 * sema/variable.h: variables and non-static data members ([basic.pre]/6,
 * [class.mem]): Variable, Field.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_VARIABLE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_VARIABLE_H

#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus::sema
{

/* [basic.pre]/6: one variable (object or reference), as sema sees it. */
class Variable
{
  public:
    Variable() = default;
    EntityIndex index() const
    {
        return id;
    }
    friend bool operator==(Variable a, Variable b)
    {
        return a.id == b.id;
    }
    QualifiedType type() const
    {
        return analysis->entity_table[id].type;
    }
    bool defined() const
    {
        return analysis->entity_table[id].defined;
    }
    bool is_constexpr() const
    {
        return analysis->entity_table[id].constexpr_;
    }
    bool is_inline() const
    {
        return analysis->entity_table[id].inline_;
    }
    bool is_member() const
    {
        EntityIndex enc = analysis->entity_table[id].enclosing;
        return enc &&
               analysis->entity_table[enc].kind == Entity::Kind::ClassType;
    }
    bool is_nonstatic_member() const
    {
        return analysis->entity_table[id].nonstatic_member;
    }
    bool is_mutable() const
    {
        return analysis->entity_table[id].mutable_member;
    }
    bool is_bit_field() const
    {
        return analysis->entity_table[id].bit_field;
    }
    bool is_no_unique_address() const
    {
        return analysis->entity_table[id].no_unique_address;
    }
    SyntaxRef default_initializer() const
    {
        return analysis->entity_table[id].details().default_initializer;
    }

  protected:
    friend class cplusplus::SemanticAnalysis;
    Variable(const SemanticAnalysis &context, EntityIndex var)
        : analysis(&context), id(var)
    {
    }
    const SemanticAnalysis *analysis{};
    EntityIndex id;
};

/* [class.mem]: a non-static data member of a class. */
class Field : public Variable
{
  public:
    Field() = default;
    Class owner() const
    {
        return analysis->class_of(analysis->entity_table[id].enclosing);
    }
    uint64_t offset() const
    {
        return analysis->entity_table[id].details().offset;
    }
    uint64_t bit_offset() const
    {
        return analysis->entity_table[id].details().bit_offset;
    }
    uint16_t bit_width() const
    {
        return analysis->entity_table[id].details().bit_width;
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    Field(const SemanticAnalysis &context, EntityIndex field)
        : Variable(context, field)
    {
    }
};

} // namespace cplusplus::sema

namespace cplusplus
{

inline Optional<sema::Variable>
SemanticAnalysis::as_variable(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::Variable)
        return {};
    return sema::Variable(*this, e);
}

inline sema::Variable SemanticAnalysis::variable_of(EntityIndex e) const
{
    return sema::Variable(*this, e);
}

inline Optional<sema::Field> SemanticAnalysis::as_field(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::Variable ||
        !entity_table[e].nonstatic_member)
        return {};
    return sema::Field(*this, e);
}

inline sema::Field SemanticAnalysis::field_of(EntityIndex e) const
{
    return sema::Field(*this, e);
}

} // namespace cplusplus

#endif
