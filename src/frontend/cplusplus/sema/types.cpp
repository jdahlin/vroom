/*
 * types.cpp: the type table of a translation unit (doc/PLAN-cxx-sema.md).
 *
 * [basic.types]: a type is a fundamental type ([basic.fundamental]) or is
 * constructed from other types ([basic.compound]/1).  Each distinct type
 * has one record, found again through a hash of what it is made of, so
 * "the same type" ([basic.types]/11 and everywhere the standard compares
 * types) is an equal index.  cv-qualification is not in the record
 * (qualified_type).
 */
#include <array>
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/sema.h"
#include "common/span.h"

namespace cplusplus
{

Types::Types()
{
    records.append(Type());
    slots.resize(64);
    for (TypeIndex &slot : slots)
        slot = 0;
}

uint32_t Types::hash(const Type &t,
                     CheckedSpan<const QualifiedType> parameters) const
{
    /* the record's members as words: its padding is not part of the type */
    std::array<uint32_t, 11> key = {
        static_cast<uint32_t>(t.kind),
        static_cast<uint32_t>(t.fundamental),
        static_cast<uint32_t>(t.dependent_noexcept) << 3 |
            static_cast<uint32_t>(t.non_throwing) << 2 |
            static_cast<uint32_t>(t.variadic) << 1 |
            static_cast<uint32_t>(t.bound_known),
        t.operand.bits,
        t.entity.index(),
        static_cast<uint32_t>(t.bound),
        static_cast<uint32_t>(t.bound >> 32),
        t.parameter_count,
        static_cast<uint32_t>(t.function_cv.raw()) << 8 |
            static_cast<uint32_t>(t.function_ref),
        t.variable_bound.index(),
        t.second_entity.index()};
    uint32_t h = common::hash_string(object_bytes(key.data()), sizeof key);
    if (t.parameter_count)
        h ^= common::hash_string(object_bytes(parameters.data()),
                                 t.parameter_count * sizeof parameters[0]);
    return h;
}

bool Types::same(const Type &a, CheckedSpan<const QualifiedType> a_parameters,
                 TypeIndex b) const
{
    const Type &other = records[b];
    if (a.kind != other.kind || a.fundamental != other.fundamental ||
        a.variadic != other.variadic || a.non_throwing != other.non_throwing ||
        a.dependent_noexcept != other.dependent_noexcept ||
        a.function_cv != other.function_cv ||
        a.function_ref != other.function_ref ||
        a.bound_known != other.bound_known || !(a.operand == other.operand) ||
        a.entity != other.entity || a.second_entity != other.second_entity ||
        a.bound != other.bound || a.variable_bound != other.variable_bound ||
        a.parameter_count != other.parameter_count)
        return false;
    CheckedSpan<const QualifiedType> b_parameters = parameters(b);
    for (uint32_t i = 0; i < a.parameter_count; i++)
        if (!(a_parameters[i] == b_parameters[i]))
            return false;
    return true;
}

void Types::grow()
{
    size_t size = slots.size() * 2;
    slots.resize(size);
    for (TypeIndex &slot : slots)
        slot = 0;
    uint32_t first = 1;
    if (inherited_types)
        first = inherited_types;
    for (uint32_t n = first; n < records.size(); n++) {
        TypeIndex t{n};
        size_t i = hash(records[t], parameters(t)) & (size - 1);
        while (slots[i])
            i = (i + 1) & (size - 1);
        slots[i] = t;
    }
}

TypeIndex Types::intern(const Type &t,
                        CheckedSpan<const QualifiedType> parameters)
{
    size_t mask = slots.size() - 1;
    uint32_t hashed = hash(t, parameters);
    size_t i = hashed & mask;
    while (slots[i]) {
        if (same(t, parameters, slots[i]))
            return slots[i];
        i = (i + 1) & mask;
    }
    if (inherited) {
        const OwnedArray<TypeIndex> &base = inherited.value();
        size_t base_mask = base.size() - 1;
        for (size_t k = hashed & base_mask; base[k]; k = (k + 1) & base_mask)
            if (same(t, parameters, base[k]))
                return base[k];
    }
    Type added = t;
    added.first_parameter = parameter_lists.size();
    for (const auto &parameter : parameters)
        parameter_lists.append(parameter);
    TypeIndex index = TypeIndex{records.size()};
    records.append(added);
    slots[i] = index;
    /* at most half full */
    if ((records.size() - inherited_types) * 2 > slots.size())
        grow();
    return index;
}

TypeIndex Types::fundamental(FundamentalType which)
{
    Type t;
    t.kind = Type::Kind::Fundamental;
    t.fundamental = which;
    return intern(t, {});
}

/* [dcl.ptr]/1: "pointer to T" */
TypeIndex Types::pointer_to(QualifiedType pointee)
{
    Type t;
    t.kind = Type::Kind::Pointer;
    t.operand = pointee;
    return intern(t, {});
}

/* [dcl.ref]/1: "lvalue reference to T" */
TypeIndex Types::lvalue_reference_to(QualifiedType referred)
{
    Type t;
    t.kind = Type::Kind::LvalueReference;
    t.operand = referred;
    return intern(t, {});
}

/* [dcl.ref]/1: "rvalue reference to T" */
TypeIndex Types::rvalue_reference_to(QualifiedType referred)
{
    Type t;
    t.kind = Type::Kind::RvalueReference;
    t.operand = referred;
    return intern(t, {});
}

/* [dcl.array]/1: "array of N T" */
TypeIndex Types::array_of(QualifiedType element, uint64_t bound)
{
    Type t;
    t.kind = Type::Kind::Array;
    t.operand = element;
    t.bound_known = true;
    t.bound = bound;
    return intern(t, {});
}

/* [temp.deduct.type]/8's T[i]: an array whose bound is a non-type
   template-parameter (its entity) */
TypeIndex Types::array_of_parameter_bound(QualifiedType element,
                                          EntityIndex parameter,
                                          uint64_t expression)
{
    Type t;
    t.kind = Type::Kind::Array;
    t.operand = element;
    t.bound_known = true;
    t.entity = parameter;
    t.bound = expression;
    return intern(t, {});
}

/* [ext:clang_vla] a variable length array: the bound is a node, whose
   value no table knows */
TypeIndex Types::array_of_variable_bound(QualifiedType element,
                                         SemanticIndex node)
{
    Type t;
    t.kind = Type::Kind::Array;
    t.operand = element;
    t.bound_known = true;
    t.bound = ~static_cast<uint64_t>(0);
    t.variable_bound = node;
    return intern(t, {});
}

/* [dcl.array]/1: "array of unknown bound of T" */
TypeIndex Types::array_of_unknown_bound_of(QualifiedType element)
{
    Type t;
    t.kind = Type::Kind::Array;
    t.operand = element;
    return intern(t, {});
}

/* [dcl.fct]/1: "function of parameter-type-list returning T" */
TypeIndex Types::function(QualifiedType result,
                          CheckedSpan<const QualifiedType> parameters,
                          bool variadic, bool non_throwing,
                          Qualifiers function_cv, RefQualifier function_ref,
                          bool dependent_noexcept, EntityIndex noexcept_param)
{
    Type t;
    t.kind = Type::Kind::Function;
    t.operand = result;
    t.variadic = variadic;
    t.non_throwing = non_throwing;
    t.dependent_noexcept = dependent_noexcept;
    t.entity = noexcept_param;
    t.function_cv = function_cv;
    t.function_ref = function_ref;
    t.parameter_count = parameters.size();
    return intern(t, parameters);
}

TypeIndex Types::function_qualified(TypeIndex f, Qualifiers function_cv,
                                    RefQualifier function_ref)
{
    Type t = records[f];
    t.function_cv = function_cv;
    t.function_ref = function_ref;
    return intern(t, parameters(f));
}

TypeIndex Types::function_returning(TypeIndex f, QualifiedType result)
{
    Type t = records[f];
    t.operand = result;
    return intern(t, parameters(f));
}

TypeIndex Types::function_non_throwing(TypeIndex f, bool non_throwing)
{
    Type t = records[f];
    t.non_throwing = non_throwing;
    t.dependent_noexcept = false;
    t.entity = 0;
    return intern(t, parameters(f));
}

/* a class ([class.name]/1: "A class definition introduces a new type") or
   an enumeration ([dcl.enum]/1: "a distinct type"): one type per entity */
TypeIndex Types::of_entity(Type::Kind kind, EntityIndex entity)
{
    Type t;
    t.kind = kind;
    t.entity = entity;
    return intern(t, {});
}

/* [dcl.mptr]/1: "pointer to member of class nested-name-specifier of type T" */
TypeIndex Types::pointer_to_member(EntityIndex class_entity,
                                   QualifiedType member)
{
    Type t;
    t.kind = Type::Kind::PointerToMember;
    t.entity = class_entity;
    t.operand = member;
    return intern(t, {});
}

/* [dcl.mptr]/1 in a template's own declaration: a pointer to member of a
   class that is a dependent type ([temp.dep.type]/9), a template parameter
   or a member of one: R (C::*)(); its class is the type class_type */
TypeIndex Types::dependent_pointer_to_member(TypeIndex class_type,
                                             QualifiedType member)
{
    Type t;
    t.kind = Type::Kind::PointerToMember;
    t.bound = class_type.index();
    t.operand = member;
    return intern(t, {});
}

/* [temp.variadic]/5: "A pack expansion consists of a pattern and an
   ellipsis" */
TypeIndex Types::pack_expansion_of(QualifiedType pattern)
{
    Type t;
    t.kind = Type::Kind::PackExpansion;
    t.operand = pattern;
    return intern(t, {});
}

/* [ext:clang_bit_int] _BitInt(width), or _BitInt(N) of the parameter N */
TypeIndex Types::bit_int(uint64_t width, EntityIndex parameter,
                         bool is_unsigned)
{
    Type t;
    t.kind = Type::Kind::BitInt;
    /* (fundamental_type::unsigned_int marks unsigned _BitInt) */
    if (is_unsigned)
        t.fundamental = FundamentalType::UnsignedInt;
    t.bound = width;
    t.entity = parameter;
    return intern(t, {});
}

/* [ext:clang_ext_vector_type] element
   __attribute__((ext_vector_type(count))), or of the parameter N */
TypeIndex Types::ext_vector_of(QualifiedType element, uint64_t count,
                               EntityIndex parameter)
{
    Type t;
    t.kind = Type::Kind::ExtVector;
    t.operand = element;
    t.bound = count;
    t.entity = parameter;
    return intern(t, {});
}

/* [ext:clang_matrix_type] a matrix of rows by columns elements */
TypeIndex Types::matrix_of(QualifiedType element, uint32_t rows,
                           uint32_t columns, EntityIndex rows_parameter,
                           EntityIndex columns_parameter)
{
    Type t;
    t.kind = Type::Kind::Matrix;
    t.operand = element;
    t.bound = rows | static_cast<uint64_t>(columns) << 32;
    t.entity = rows_parameter;
    t.second_entity = columns_parameter;
    return intern(t, {});
}

/* [ext:gnu_vector_size] a vector of count elements */
TypeIndex Types::vector_of(QualifiedType element, uint64_t count)
{
    Type t;
    t.kind = Type::Kind::Vector;
    t.operand = element;
    t.bound = count;
    return intern(t, {});
}

/* [ext:clang_blocks] T (^)(...): a block pointer to a function type */
TypeIndex Types::block_pointer_to(QualifiedType function)
{
    Type t;
    t.kind = Type::Kind::BlockPointer;
    t.operand = function;
    return intern(t, {});
}

/* [ext:clang_atomic] _Atomic(T) */
TypeIndex Types::atomic_of(QualifiedType value)
{
    Type t;
    t.kind = Type::Kind::Atomic;
    t.operand = value;
    return intern(t, {});
}

/* [ext:gnu_complex] _Complex T */
TypeIndex Types::complex_of(QualifiedType value)
{
    Type t;
    t.kind = Type::Kind::Complex;
    t.operand = value;
    return intern(t, {});
}

} // namespace cplusplus
