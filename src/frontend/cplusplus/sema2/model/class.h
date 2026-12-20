/*
 * class.h: [class] the semantic model's classes and their non-static data
 * members (doc/PLAN-sema2.md).
 */
#pragma once

#include "declaration.h"
#include "scope.h"
#include "type.h"

namespace cplusplus::sema2
{

/* [class.access]/1: a member's access */
enum class MemberAccess : uint8_t {
    Public = 1,
    Protected = 2,
    Private = 4,
};

/* [class.pre]/1: class-key */
enum class ClassKey : uint8_t {
    Class,
    Struct,
    Union,
};

class Class : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(Class)
    Class(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* [class.mem]/1: the region of its member-specification */
    Scope members() const;
    /* [class.pre]/1: the class-key of its first declaration */
    ClassKey key() const;
    /* [class.access]: the accesses its non-static data members have, as
       MemberAccess bits */
    uint8_t data_member_access() const;
    /* [class.prop]/3: a standard-layout class (once it is complete) */
    bool is_standard_layout() const;
    /* [abi:class-types]: its size and alignment in bytes once complete;
       0 for one the model cannot lay out */
    uint64_t size() const;
    uint32_t alignment() const;
};

/* [class.mem]/3: a non-static data member */
class DataMember : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(DataMember)
    DataMember(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    Type type() const;
    /* [abi:class-types]: its offset in bytes in its class, once the class
       is complete */
    uint64_t offset() const;
    /* [dcl.stc]/8: declared mutable */
    bool is_mutable() const;
};

} // namespace cplusplus::sema2
