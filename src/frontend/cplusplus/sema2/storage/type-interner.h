/*
 * type-interner.h: the compound types of a translation unit
 * ([basic.compound]), one record for each structurally distinct type
 * (doc/PLAN-sema2.md, "Types").  Making a type asks the index for a
 * record of the same kind and parts first, so two types are the same
 * exactly when their records' indexes are, and comparing them costs one
 * compare whatever their depth.  Open addressing, linear probing, the
 * room doubled at 3/4 full, as NameIndex.
 */
#pragma once

#include <stdint.h>
#include <utility>

#include "../model/type.h"
#include "frontend/cplusplus/owned.h"
#include "table.h"

namespace cplusplus::sema2
{

/* [basic.compound]/1: one compound type, by its kind and the type it is
   made from */
struct CompoundTypeRecord {
    CompoundKind kind{};
    /* [temp.dep.type]/7: a dependent type, found from its parts when it
       is interned (in what was padding) */
    bool dependent = false;
    /* [dcl.fct]/1: a function type's */
    FunctionQualifiers function;
    /* [dcl.ptr]/1: a pointer's T, a reference's, an array's element */
    StoredType element;
    /* [dcl.array]/1: an array's N (0 for any other kind) */
    uint32_t bound = 0;
    friend bool operator==(const CompoundTypeRecord &,
                           const CompoundTypeRecord &) = default;
};

class TypeInterner
{
  public:
    /* the type of `record`: its existing record, or a new one */
    CompoundTypeIndex intern(CompoundTypeRecord record)
    {
        record.dependent = depends(record);
        if ((records.size() + 1) * 4 > slots.size() * 3)
            grow();
        uint32_t mask = slots.size() - 1;
        uint32_t at = hash(record) & mask;
        for (;; at = (at + 1) & mask) {
            Optional<CompoundTypeIndex> slot = slots[at];
            if (!slot)
                break;
            if (records[*slot] == record)
                return *slot;
        }
        CompoundTypeIndex made = records.append(record);
        slots[at] = made;
        return made;
    }
    const CompoundTypeRecord &operator[](CompoundTypeIndex type) const
    {
        return records[type];
    }
    /* the records made (-fcxx-analysis-statistics) */
    uint32_t size() const
    {
        return records.size();
    }
    /* the slots there is room for (-fcxx-analysis-statistics) */
    uint32_t room() const
    {
        return slots.size();
    }
    const Table<CompoundTypeIndex, CompoundTypeRecord> &table() const
    {
        return records;
    }

    /* a record's `bound` naming another record (a function type's
       parameter-type-list, its links; a pointer to member's class): the index's number, 0 for none */
    static uint32_t link_to(CompoundTypeIndex record)
    {
        return record.number;
    }
    static CompoundTypeIndex linked(uint32_t link)
    {
        return CompoundTypeIndex::at(link - 1);
    }
    /* [ext:clang_vla] a variable length array record's `bound`: its
       bound's expression, as the index's number */
    static uint32_t bound_expression(ExpressionIndex bound)
    {
        return bound.number;
    }
    static ExpressionIndex expression_of_bound(uint32_t bound)
    {
        return ExpressionIndex::at(bound - 1);
    }
    /* [dcl.type.class.deduct]: the class template of a deduced class */
    static uint32_t bound_template(DeclarationIndex of)
    {
        return of.number;
    }
    static DeclarationIndex template_of_bound(uint32_t bound)
    {
        return DeclarationIndex::at(bound - 1);
    }
    /* [temp.dep.type]/9.6: a dependent specialization's record */
    static uint32_t bound_specialization(SpecializationIndex s)
    {
        return s.number;
    }
    static SpecializationIndex specialization_of_bound(uint32_t bound)
    {
        return SpecializationIndex::at(bound - 1);
    }

    /* [temp.dep.type]/9.2: types made from `enumeration` are dependent (a
       template's enumeration whose underlying type depends) */
    void depend_on(DeclarationIndex enumeration)
    {
        dependent_enumerations.append(enumeration);
    }

  private:
    OwnedArray<DeclarationIndex> dependent_enumerations;
    /* [temp.dep.type]/7: a template parameter is dependent, and a type
       made from a dependent type is (its element, a function type's
       parameter-type-list) */
    bool depends(const CompoundTypeRecord &record) const
    {
        if (record.kind == CompoundKind::TemplateTypeParameter ||
            record.kind == CompoundKind::Dependent ||
            record.kind == CompoundKind::DependentSpecialization ||
            record.kind == CompoundKind::DependentName ||
            record.kind == CompoundKind::DependentTemplateId ||
            record.kind == CompoundKind::DependentElaborated ||
            record.kind == CompoundKind::DependentDecltype ||
            record.kind == CompoundKind::PackIndexed ||
            record.kind == CompoundKind::PackExpansion ||
            record.kind == CompoundKind::Transformation ||
            record.kind == CompoundKind::DeducedClass ||
            record.kind == CompoundKind::DependentBoundArray ||
            record.kind == CompoundKind::DependentExceptionLink ||
            record.kind == CompoundKind::DependentConstrainedPlaceholder ||
            record.kind == CompoundKind::DependentBitInt ||
            record.kind == CompoundKind::DependentVector ||
            record.kind == CompoundKind::DependentExtendedVector)
            return true;
        if (auto element = record.element.compound_record())
            if (records[*element].dependent)
                return true;
        if (record.element.form == TypeForm::Enumeration)
            for (DeclarationIndex e : dependent_enumerations)
                if (record.element.enumeration_declaration() == e)
                    return true;
        bool linked_list = record.kind == CompoundKind::ParameterTypeLink ||
                           record.kind == CompoundKind::MemberPointer ||
                           record.kind == CompoundKind::Function;
        return linked_list && record.bound != 0 &&
               records[linked(record.bound)].dependent;
    }
    static uint32_t hash(const CompoundTypeRecord &record)
    {
        StoredType element = record.element;
        uint32_t reference = 0;
        if (auto declared = element.class_declaration())
            reference = (*declared).number;
        else if (auto compound = element.compound_record())
            reference = (*compound).number;
        uint64_t key = uint64_t{reference} << 32 |
                       uint32_t{static_cast<uint8_t>(element.form)} << 16 |
                       uint32_t{static_cast<uint8_t>(element.which)} << 8 |
                       uint32_t{element.cv.const_} << 24 |
                       uint32_t{element.cv.volatile_} << 25 |
                       static_cast<uint8_t>(record.kind);
        FunctionQualifiers f = record.function;
        key ^= uint64_t{f.cv.const_} << 56 | uint64_t{f.cv.volatile_} << 57 |
               uint64_t{static_cast<uint8_t>(f.ref)} << 58 |
               uint64_t{f.variadic} << 60 | uint64_t{f.non_throwing} << 61 |
               uint64_t{f.dependent_noexcept} << 62;
        key ^= uint64_t{static_cast<uint8_t>(f.convention)} << 49;
        key ^= uint64_t{record.bound} * 0xff51afd7ed558ccdULL;
        key *= 0x9e3779b97f4a7c15ULL;
        return static_cast<uint32_t>(key >> 32);
    }
    void place(CompoundTypeIndex type)
    {
        uint32_t mask = slots.size() - 1;
        uint32_t at = hash(records[type]) & mask;
        while (slots[at])
            at = (at + 1) & mask;
        slots[at] = type;
    }
    void grow()
    {
        uint32_t room = 64;
        if (!slots.empty())
            room = slots.size() * 2;
        slots = OwnedArray<Optional<CompoundTypeIndex>>();
        slots.resize_zeroed(room);
        for (uint32_t i = 0; i < records.size(); i++)
            place(CompoundTypeIndex::at(i));
    }
    Table<CompoundTypeIndex, CompoundTypeRecord> records;
    /* none: an empty slot */
    OwnedArray<Optional<CompoundTypeIndex>> slots;
};

} // namespace cplusplus::sema2
