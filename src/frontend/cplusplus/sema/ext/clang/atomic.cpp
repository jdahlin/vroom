/*
 * atomic.cpp: [ext:clang_atomic] (clang Language Extensions, C11 _Atomic
 * in C++): C's atomic type specifier, which libc++'s
 * __atomic/support/c11.h declares std::atomic's object with.
 *
 *     simple-type-specifier:
 *         clang-atomic-type-specifier
 *
 *     clang-atomic-type-specifier:
 *         _Atomic ( type-id )
 *
 *     decl-specifier:
 *         _Atomic
 *
 * (the second C's atomic type qualifier, decl-specifier.cpp: the type the
 * other specifiers name made atomic)
 * The type has C11's atomic layout (unary-expression.cpp, atomic_layout).  An
 * atomic object of an integer, enumeration or pointer type of 1, 2, 4 or 8
 * bytes (atomic_value_type) is read where it is not the operand of &,
 * sizeof or an assignment's left operand (expression, operand_value: C's
 * atomic load), assigned and compound-assigned (assignment_of: C's atomic
 * store and read-modify-write), and the __atomic builtins take a pointer
 * to it, as do the __c11_atomic builtins, which also move a class value
 * (atomic_class_value_type).  Other atomic types, ++ and --, are not
 * analysed yet.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/* [ext:clang_atomic] _Atomic(T): clang's rules, as for C (C23 6.7.3.5/3:
   "The type name in an atomic type specifier shall not refer to an array
   type, a function type, an atomic type, or a qualified type") */
AnalysisResult SemanticAnalysis::clang_atomic_type(SyntaxRef n,
                                                   QualifiedType &type)
{
    VTRY_VALUE(value, type_id(first_element(n.elements(2))));
    Type::Kind k = type_table[value.unqualified()].kind;
    if (value.cv() || k == Type::Kind::Array || k == Type::Kind::Function ||
        k == Type::Kind::Atomic || k == Type::Kind::LvalueReference ||
        k == Type::Kind::RvalueReference)
        return ill_formed(n,
                          "_Atomic cannot be applied to an array, function, "
                          "reference, atomic or qualified type",
                          "ext.clang");
    VTRY(r2, atomic_value_check(n, value));
    type = QualifiedType::make(type_table.atomic_of(value), cv_none);
    return AnalysisResult::WellFormed;
}

/* clang: "_Atomic cannot be applied to type 'S' which is not trivially
   copyable"; an atomic _BitInt is not analysed */
AnalysisResult SemanticAnalysis::atomic_value_check(SyntaxRef n,
                                                    QualifiedType value)
{
    const struct Type &record = type_table[value.unqualified()];
    /* (clang's rules for an atomic _BitInt, by its width, are not
       analysed) */
    if (record.kind == Type::Kind::BitInt)
        return not_supported_because(n, "ext.clang",
                                     "_Atomic of a _BitInt type");
    if (record.kind != Type::Kind::ClassType)
        return AnalysisResult::WellFormed;
    bool known = true;
    bool copyable = class_trivially_copyable(record.entity, known);
    if (!known)
        return not_supported_because(
            n, "ext.clang",
            "_Atomic of a class not known to be trivially copyable");
    if (!copyable)
        return ill_formed(n,
                          "_Atomic cannot be applied to a type which is not "
                          "trivially copyable",
                          "ext.clang");
    return AnalysisResult::WellFormed;
}

/* [ext:clang_atomic] the class value type of an atomic object that the
   __c11_atomic builtins move (initialize, load, store, exchange,
   compare-exchange) with one instruction: a trivially copyable class
   (atomic_value_check) of 1, 2, 4 or 8 bytes; else 0.  Such an object is
   not read or assigned implicitly. */
TypeIndex SemanticAnalysis::atomic_class_value_type(QualifiedType t) const
{
    const struct Type &atomic = type_table[t.unqualified()];
    if (atomic.kind != Type::Kind::Atomic)
        return nullptr;
    QualifiedType value = atomic.operand;
    if (type_table[value.unqualified()].kind != Type::Kind::ClassType)
        return nullptr;
    uint64_t size = size_of_type(value);
    if (size != 1 && size != 2 && size != 4 && size != 8)
        return nullptr;
    return value.unqualified();
}

/* [ext:clang_atomic] the value types whose atomic objects analysis reads
   and writes: those the code generator does with one instruction (C's
   front end calls the others "wide", through libatomic) */
TypeIndex SemanticAnalysis::atomic_value_type(QualifiedType t) const
{
    const struct Type &atomic = type_table[t.unqualified()];
    if (atomic.kind != Type::Kind::Atomic)
        return nullptr;
    QualifiedType value = atomic.operand;
    /* (float and double too, which C's code generator loads, stores,
       exchanges and assigns as integers of their size: std::atomic<double>;
       the fetch builtins refuse them, library-builtins.cpp) */
    FundamentalType f = fundamental_of(value);
    bool floating = f == FundamentalType::Float || f == FundamentalType::Double;
    if (!is_integral(value) && !is_pointer(value) && !enumeration_of(value) &&
        !floating)
        return nullptr;
    uint64_t size = size_of_type(value);
    if (size != 1 && size != 2 && size != 4 && size != 8)
        return nullptr;
    return value.unqualified();
}

} // namespace cplusplus
