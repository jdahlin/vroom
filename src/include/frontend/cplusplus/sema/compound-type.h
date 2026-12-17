/*
 * sema/compound-type.h: the handles of compound types ([basic.compound]):
 * the context and a TypeIndex, passed by value.  as_X_type(t) is none where t,
 * whatever its cv-qualifiers, is no X.  Included by sema.h above
 * semantic_analysis; inline definitions in sema/compound.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_COMPOUND_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_COMPOUND_TYPE_H

namespace cplusplus::sema
{

class Compound
{
  public:
    Compound() = default;
    TypeIndex index() const
    {
        return id;
    }

  protected:
    Compound(const SemanticAnalysis &context, TypeIndex type)
        : analysis(&context), id(type)
    {
    }
    const struct Type &record() const;
    const SemanticAnalysis *analysis{};
    TypeIndex id;
};

/* [dcl.fct] */
class FunctionType : public Compound
{
  public:
    FunctionType() = default;
    QualifiedType result() const;
    CheckedSpan<const QualifiedType> parameters() const;
    uint32_t parameter_count() const;
    bool variadic() const;
    /* [except.spec]: part of the type */
    bool non_throwing() const;
    Qualifiers cv() const;
    RefQualifier ref() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Compound::Compound;
};

/* [dcl.ptr] */
class PointerType : public Compound
{
  public:
    PointerType() = default;
    QualifiedType pointee() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Compound::Compound;
};

/* [dcl.ref] */
class ReferenceType : public Compound
{
  public:
    ReferenceType() = default;
    QualifiedType referred() const;
    bool rvalue() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Compound::Compound;
};

/* [dcl.array] */
class ArrayType : public Compound
{
  public:
    ArrayType() = default;
    QualifiedType element() const;
    /* none for an array of unknown bound */
    Optional<uint64_t> bound() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Compound::Compound;
};

/* [dcl.mptr] */
class MemberPointerType : public Compound
{
  public:
    MemberPointerType() = default;
    QualifiedType member() const;
    /* the class it is a member of; none for a dependent one */
    EntityIndex class_entity() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Compound::Compound;
};

} // namespace cplusplus::sema

#endif
