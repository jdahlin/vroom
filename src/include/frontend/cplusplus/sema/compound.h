/*
 * sema/compound.h: the inline definitions of sema/compound-type.h.  Included
 * by sema.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_COMPOUND_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_COMPOUND_H

#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

inline const struct Type &Compound::record() const
{
    return analysis->type_table[id];
}
inline QualifiedType FunctionType::result() const
{
    return record().operand;
}
inline CheckedSpan<const QualifiedType> FunctionType::parameters() const
{
    return analysis->type_table.parameters(id);
}
inline uint32_t FunctionType::parameter_count() const
{
    return record().parameter_count;
}
inline FunctionType Function::signature() const
{
    return analysis->signature(id);
}
inline bool FunctionType::variadic() const
{
    return record().variadic;
}
inline bool FunctionType::non_throwing() const
{
    return record().non_throwing;
}
inline Qualifiers FunctionType::cv() const
{
    return record().function_cv;
}
inline RefQualifier FunctionType::ref() const
{
    return record().function_ref;
}
inline QualifiedType PointerType::pointee() const
{
    return record().operand;
}
inline QualifiedType ReferenceType::referred() const
{
    return record().operand;
}
inline bool ReferenceType::rvalue() const
{
    return record().kind == Type::Kind::RvalueReference;
}
inline QualifiedType ArrayType::element() const
{
    return record().operand;
}
inline Optional<uint64_t> ArrayType::bound() const
{
    if (!record().bound_known)
        return {};
    return record().bound;
}
inline QualifiedType MemberPointerType::member() const
{
    return record().operand;
}
inline EntityIndex MemberPointerType::class_entity() const
{
    return record().entity;
}

} // namespace cplusplus::sema

namespace cplusplus
{

#define VCC_TYPE_HANDLE(Name, lower, condition)                                \
    inline Optional<sema::Name> SemanticAnalysis::as_##lower(QualifiedType t)  \
        const                                                                  \
    {                                                                          \
        const Type::Kind kind = type_table[t.unqualified()].kind;              \
        if (!(condition))                                                      \
            return {};                                                         \
        return sema::Name(*this, t.unqualified());                             \
    }

VCC_TYPE_HANDLE(FunctionType, function_type, kind == Type::Kind::Function)
VCC_TYPE_HANDLE(PointerType, pointer_type, kind == Type::Kind::Pointer)
VCC_TYPE_HANDLE(ReferenceType, reference_type,
                kind == Type::Kind::LvalueReference ||
                    kind == Type::Kind::RvalueReference)
VCC_TYPE_HANDLE(ArrayType, array_type, kind == Type::Kind::Array)
VCC_TYPE_HANDLE(MemberPointerType, member_pointer_type,
                kind == Type::Kind::PointerToMember)
#undef VCC_TYPE_HANDLE

} // namespace cplusplus

#endif
