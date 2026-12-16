/*
 * sema/function.h: functions in semantic analysis ([dcl.fct], [class.mfct]):
 * Function, Method, Constructor, Destructor, ConversionFunction.
 * One header per category of declaration; sema.h has what is generic.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_FUNCTION_H

#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus::sema
{

/*
 * [dcl.fct]: one function, as semantic analysis sees it: a checked,
 * non-virtual handle of the context and the entity (small, passed by value;
 * records store the EntityIndex).  Every function-like entity that lowers to
 * a VIR function is a Function; member functions derive from it.
 */
class Function
{
  public:
    Function() = default;
    EntityIndex index() const
    {
        return id;
    }
    friend bool operator==(Function a, Function b)
    {
        return a.id == b.id;
    }
    QualifiedType type() const
    {
        return analysis->entity_table[id].type;
    }
    QualifiedType return_type() const
    {
        return analysis->type_table[type().unqualified()].operand;
    }
    const ExceptionSpecification &exceptions() const
    {
        return analysis->entity_table[id].exceptions;
    }
    bool defined() const
    {
        return analysis->entity_table[id].defined;
    }
    bool is_inline() const
    {
        return analysis->entity_table[id].inline_;
    }
    bool is_constexpr() const
    {
        return analysis->entity_table[id].constexpr_;
    }
    bool is_consteval() const
    {
        return analysis->entity_table[id].immediate;
    }
    bool is_deleted() const
    {
        return analysis->entity_table[id].deleted;
    }
    bool is_defaulted() const
    {
        return analysis->entity_table[id].defaulted;
    }
    bool is_implicit() const
    {
        return analysis->entity_table[id].implicit;
    }
    bool is_trivial() const
    {
        return analysis->entity_table[id].trivial;
    }
    bool is_operator() const
    {
        return analysis->entity_table[id].operator_function;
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
    bool is_explicit_object() const
    {
        return analysis->entity_table[id].explicit_object;
    }
    bool is_constructor() const
    {
        return analysis->entity_table[id].special ==
               Entity::SpecialMember::Constructor;
    }
    bool is_destructor() const
    {
        return analysis->entity_table[id].special ==
               Entity::SpecialMember::Destructor;
    }
    bool is_conversion() const
    {
        return analysis->entity_table[id].conversion_function;
    }

  protected:
    friend class cplusplus::SemanticAnalysis;
    Function(const SemanticAnalysis &context, EntityIndex fn)
        : analysis(&context), id(fn)
    {
    }
    const SemanticAnalysis *analysis{};
    EntityIndex id;
};

/*
 * [class.mfct]: a non-static member function (including constructors,
 * destructors, and conversion functions).
 */
class Method : public Function
{
  public:
    Method() = default;
    Class owner() const
    {
        return analysis->class_of(analysis->entity_table[id].enclosing);
    }
    Qualifiers cv() const
    {
        return analysis->type_table[type().unqualified()].function_cv;
    }
    RefQualifier ref_qualifier() const
    {
        return analysis->type_table[type().unqualified()].function_ref;
    }
    bool is_virtual() const
    {
        return analysis->entity_table[id].virtual_;
    }
    bool is_pure() const
    {
        return analysis->entity_table[id].pure;
    }
    bool is_final() const
    {
        return analysis->entity_table[id].final_function;
    }

  protected:
    friend class cplusplus::SemanticAnalysis;
    Method(const SemanticAnalysis &context, EntityIndex fn)
        : Function(context, fn)
    {
    }
};

/* [class.virtual]: a virtual member function. */
class VirtualMethod : public Method
{
  public:
    VirtualMethod() = default;
    uint32_t vtable_slot() const
    {
        return analysis->entity_table[id].details().vtable_slot;
    }
    bool overrides(EntityIndex base_fn) const
    {
        return analysis->overrides_function(id, base_fn);
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    VirtualMethod(const SemanticAnalysis &context, EntityIndex fn)
        : Method(context, fn)
    {
    }
};

/* [class.ctor]: a constructor of a class. */
class Constructor : public Method
{
  public:
    Constructor() = default;
    bool is_explicit() const
    {
        return analysis->entity_table[id].explicit_;
    }
    bool is_delegating() const
    {
        return analysis->entity_table[id].delegating;
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    Constructor(const SemanticAnalysis &context, EntityIndex fn)
        : Method(context, fn)
    {
    }
};

/* [class.dtor]: a destructor of a class. */
class Destructor : public Method
{
  public:
    Destructor() = default;

  private:
    friend class cplusplus::SemanticAnalysis;
    Destructor(const SemanticAnalysis &context, EntityIndex fn)
        : Method(context, fn)
    {
    }
};

/* [class.conv.fct]: a user-defined conversion function of a class. */
class ConversionFunction : public Method
{
  public:
    ConversionFunction() = default;
    bool is_explicit() const
    {
        return analysis->entity_table[id].explicit_;
    }
    QualifiedType target_type() const
    {
        return return_type();
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    ConversionFunction(const SemanticAnalysis &context, EntityIndex fn)
        : Method(context, fn)
    {
    }
};

} // namespace cplusplus::sema

namespace cplusplus
{

inline Optional<sema::Function>
SemanticAnalysis::as_function(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::Function)
        return {};
    return sema::Function(*this, e);
}

inline sema::Function SemanticAnalysis::function_of(EntityIndex e) const
{
    return sema::Function(*this, e);
}

inline Optional<sema::Method> SemanticAnalysis::as_method(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::Function ||
        !entity_table[e].nonstatic_member)
        return {};
    return sema::Method(*this, e);
}

inline sema::Method SemanticAnalysis::method_of(EntityIndex e) const
{
    return sema::Method(*this, e);
}

inline Optional<sema::VirtualMethod>
SemanticAnalysis::as_virtual_method(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::Function ||
        !entity_table[e].virtual_)
        return {};
    return sema::VirtualMethod(*this, e);
}

inline Optional<sema::Constructor>
SemanticAnalysis::as_constructor(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::Function ||
        entity_table[e].special != Entity::SpecialMember::Constructor)
        return {};
    return sema::Constructor(*this, e);
}

inline sema::Constructor SemanticAnalysis::constructor_of(EntityIndex e) const
{
    return sema::Constructor(*this, e);
}

inline Optional<sema::Destructor>
SemanticAnalysis::as_destructor(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::Function ||
        entity_table[e].special != Entity::SpecialMember::Destructor)
        return {};
    return sema::Destructor(*this, e);
}

inline Optional<sema::ConversionFunction>
SemanticAnalysis::as_conversion_function(EntityIndex e) const
{
    if (!e || entity_table[e].kind != Entity::Kind::Function ||
        !entity_table[e].conversion_function)
        return {};
    return sema::ConversionFunction(*this, e);
}

} // namespace cplusplus

#endif
