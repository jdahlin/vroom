/*
 * index.h: the position of a record in one of sema's tables, a type of its
 * own for each table (doc/PLAN-sema.md, "How the code reads"): a
 * declaration's index is no scope's, and no integer is either.  Only a table
 * makes one (Table::append); the model's handles carry them.
 */
#pragma once

namespace cplusplus::sema
{

/* the tables whose records are made in runs (a list's elements, a
   function's parameters): only their indexes have `after` */
template <typename Tag> inline constexpr bool made_in_runs = false;

template <typename I, typename Record> class Table;
template <typename I> class Handle;
class DeclarationDetail;
class TypeInterner;
struct TemplateArgument;
class ConstantAddress;

template <typename Tag> class Index
{
  public:
    /* (a field that a record sets before it is read) */
    constexpr Index() = default;
    /* the record offset places after it, in a run of records made together
       (a list's elements, a function's parameters) */
    constexpr Index after(uint32_t offset) const
        requires made_in_runs<Tag>
    {
        uint32_t from = position();
        check_element(offset <= UINT32_MAX - 1 - from);
        return at(from + offset);
    }
    /* the record offset places before it, in the same run */
    constexpr Index before(uint32_t offset) const
        requires made_in_runs<Tag>
    {
        uint32_t from = position();
        check_element(offset <= from);
        return at(from - offset);
    }
    friend constexpr bool operator==(Index, Index) = default;
    /* what a hash takes of it: equal indexes give equal numbers */
    constexpr uint32_t hashed() const
    {
        return number;
    }
    /* made before `other` (an index is given in order) */
    constexpr bool precedes(Index other) const
    {
        return number < other.number;
    }

  private:
    /* a position is made and read by storage alone: its table and a
       declaration's detail (storage.h) */
    template <typename I, typename Record> friend class Table;
    friend class DeclarationDetail;
    friend class TypeInterner;
    friend class SpecializationKeys;
    friend struct TemplateArgument;
    friend struct MemberPointerValue;
    friend class ConstantAddress;
    friend class SourceLocationRules;
    template <typename T> friend class cplusplus::Optional;
    template <typename I> friend class Handle;
    /* the record at position of its table; the last position is none's
       (the number would wrap to 0) */
    static constexpr Index at(uint32_t position)
    {
        check_element(position != UINT32_MAX);
        Index made;
        made.number = position + 1;
        return made;
    }
    constexpr uint32_t position() const
    {
        check_element(number != 0);
        return number - 1;
    }
    /* position(), of none the last number there is, which is past the end of
       every table: one check of a table's says both */
    constexpr uint32_t row() const
    {
        return number - 1;
    }
  public: /* HACK */
    static constexpr Index numbered(uint32_t number)
    {
        Index made;
        made.number = number;
        return made;
    }
    /* the position plus one: 0 is none, so an Optional needs no flag */
    uint32_t number = 0;
};

/* the tables the model's handles and records point into */
using DeclarationIndex = Index<struct DeclarationTag>;
using ScopeIndex = Index<struct ScopeTag>;
using ExpressionIndex = Index<struct ExpressionTag>;
using StatementIndex = Index<struct StatementTag>;
using LabelIndex = Index<struct LabelTag>;
using AssemblyIndex = Index<struct AssemblyTag>;
struct AssemblyPartTag;
using AssemblyPartIndex = Index<AssemblyPartTag>;
struct ParameterTag;
using ParameterIndex = Index<ParameterTag>;
struct BaseTag;
using BaseIndex = Index<BaseTag>;
using FriendIndex = Index<struct FriendTag>;
using DependentFriendIndex = Index<struct DependentFriendTag>;
using UnnamedBitFieldIndex = Index<struct UnnamedBitFieldTag>;
using UsingDirectiveIndex = Index<struct UsingDirectiveTag>;
struct DependentBaseTag;
struct RedeclaredBaseTag;
struct RedeclaredBaseTag;
using DependentBaseIndex = Index<DependentBaseTag>;
using RedeclaredBaseIndex = Index<RedeclaredBaseTag>;
struct TemplateParameterTag;
using TemplateParameterIndex = Index<TemplateParameterTag>;
struct ObligationTag;
using ObligationIndex = Index<ObligationTag>;
using FunctionRecordIndex = Index<struct FunctionRecordTag>;
using RareFunctionIndex = Index<struct RareFunctionTag>;
using VariableRecordIndex = Index<struct VariableRecordTag>;
using NamespaceRecordIndex = Index<struct NamespaceRecordTag>;
using ClassRecordIndex = Index<struct ClassRecordTag>;
using EnumerationRecordIndex = Index<struct EnumerationRecordTag>;
using EnumeratorRecordIndex = Index<struct EnumeratorRecordTag>;
using PropertyRecordIndex = Index<struct PropertyRecordTag>;
using SymbolAttributesIndex = Index<struct SymbolAttributesTag>;
using ExceptionSpecificationIndex = Index<struct ExceptionSpecificationTag>;
using EnableIfIndex = Index<struct EnableIfTag>;
using TypeTraitIndex = Index<struct TypeTraitTag>;
using TemplateRecordIndex = Index<struct TemplateRecordTag>;
using SpecializationIndex = Index<struct SpecializationTag>;
using ClosureIndex = Index<struct ClosureTag>;
using CaptureIndex = Index<struct CaptureTag>;
using ClosurePackIndex = Index<struct ClosurePackTag>;
using ClosureLevelIndex = Index<struct ClosureLevelTag>;
using CompoundTypeIndex = Index<struct CompoundTypeTag>;

/* a list's elements, indexes of Element's table, kept in a table of their
   own; a record holds its run of them */
template <typename Element> struct ListTag;
template <typename Element> using ListIndex = Index<ListTag<Element>>;
template <typename Element>
inline constexpr bool made_in_runs<ListTag<Element>> = true;
template <> inline constexpr bool made_in_runs<ParameterTag> = true;
template <> inline constexpr bool made_in_runs<BaseTag> = true;
template <> inline constexpr bool made_in_runs<AssemblyPartTag> = true;
template <> inline constexpr bool made_in_runs<DependentBaseTag> = true;
template <> inline constexpr bool made_in_runs<TemplateParameterTag> = true;
template <> inline constexpr bool made_in_runs<ObligationTag> = true;
template <typename Element> struct Run {
    ListIndex<Element> first;
    uint32_t count = 0;
};

/* two records together, as a unordered_map's key */
template <typename A, typename B> struct IndexPair {
    A first;
    B second;
    constexpr IndexPair() = default;
    constexpr IndexPair(A a, B b) : first(a), second(b)
    {
    }
    friend constexpr bool operator==(IndexPair, IndexPair) = default;
    constexpr uint64_t hashed() const
    {
        return uint64_t{first.hashed()} << 32 | second.hashed();
    }
};

} // namespace cplusplus::sema

namespace cplusplus
{

/* an index or none, in its own four bytes */
template <typename Tag> class Optional<sema::Index<Tag>>
{
    using IndexType = sema::Index<Tag>;

  public:
    constexpr Optional() = default;
    constexpr Optional(NoneT)
    {
    }
    constexpr Optional(IndexType v) : stored(v)
    {
    }
    explicit constexpr operator bool() const
    {
        return stored.number != 0;
    }
    constexpr bool has_value() const
    {
        return stored.number != 0;
    }
    constexpr IndexType value() const
    {
        check_present(has_value());
        return stored;
    }
    constexpr IndexType operator*() const
    {
        return value();
    }
    friend constexpr bool operator==(Optional, Optional) = default;

  private:
    IndexType stored;
};

} // namespace cplusplus
