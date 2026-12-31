/*
 * type-interner.h: the compound types of a translation unit
 * ([basic.compound]), one record for each structurally distinct type
 * (doc/PLAN-sema.md, "Types").  Making a type asks the index for a
 * record of the same kind and parts first, so two types are the same
 * exactly when their records' indexes are, and comparing them costs one
 * compare whatever their depth.
 */
#pragma once

#include "table.h"

namespace cplusplus::sema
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
    /* [dcl.array]/1: an Array's N (a WideArray's: wide_bound()) */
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
        const auto hashed = hash(record);
        /* (records are append-only: a thread's own note of one needs no lock) */
        Noted *const noted = hack_me ? &notes()[static_cast<uint32_t>(hashed) % notes_size] : nullptr;
        if (noted && noted->at && noted->record == record)
            return CompoundTypeIndex::at(noted->at - 1);
        HackTypeLock hack;
        auto [at, added] =
            slots.try_emplace(hashed, records.size(), [&](uint32_t i) {
                return records[CompoundTypeIndex::at(i)] == record;
            });
        if (added)
            records.append(record);
        if (noted)
            *noted = {.record = record, .at = at + 1};
        return CompoundTypeIndex::at(at);
    }
    const CompoundTypeRecord &operator[](CompoundTypeIndex type) const
    {
        return records[type];
    }
    /* a WideArray's `bound`: the place of its N (few programs have one) */
    void hack_reserve()
    {
        records.hack_reserve(records.size() + (1u << 20));
        wide_bounds.reserve(4096);
    }
    uint32_t wide_bound(uint64_t n)
    {
        HackTypeLock hack;
        uint32_t at = 0;
        while (at < wide_bounds.size() && wide_bounds[at] != n)
            at++;
        if (at == wide_bounds.size())
            wide_bounds.append(n);
        return at;
    }
    uint64_t wide_bound_at(uint32_t at) const
    {
        return wide_bounds[at];
    }
    /* the records made (-fcxx-analysis-statistics) */
    uint32_t size() const
    {
        return records.size();
    }
    /* the slots there is room for (-fcxx-analysis-statistics) */
    uint32_t room() const
    {
        return slots.bucket_count();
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
    struct Noted {
        CompoundTypeRecord record;
        uint32_t at = 0;
    };
    static constexpr uint32_t notes_size = 8192;
    std::array<OwnedArray<Noted>, hack_most> noted_by;
    Noted *notes()
    {
        OwnedArray<Noted> &mine = noted_by[static_cast<uint32_t>(hack_me)];
        if (mine.empty())
            mine.resize_zeroed(notes_size);
        return mine.data();
    }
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
        else if (element.form == TypeForm::Fundamental)
            reference = element.which_low;
        uint64_t key = uint64_t{reference} << 32 |
                       uint32_t{static_cast<uint8_t>(element.form)} << 16 |
                       uint32_t{static_cast<uint8_t>(element.which_low)} << 8 |
                       uint32_t{element.cv.const_} << 24 |
                       uint32_t{element.cv.volatile_} << 25 |
                       static_cast<uint8_t>(record.kind);
        FunctionQualifiers f = record.function;
        key ^= uint64_t{f.cv.const_} << 56 | uint64_t{f.cv.volatile_} << 57 |
               uint64_t{static_cast<uint8_t>(f.ref)} << 58 |
               uint64_t{f.variadic} << 60 | uint64_t{f.non_throwing} << 61 |
               uint64_t{f.dependent_noexcept} << 62;
        key ^= uint64_t{static_cast<uint8_t>(f.convention)} << 49;
        return static_cast<uint32_t>(
            common::hash_combine(common::hash_combine(0, record.bound), key));
    }
    Table<CompoundTypeIndex, CompoundTypeRecord> records;
    HashIndex slots;
    OwnedArray<uint64_t> wide_bounds;
};

} // namespace cplusplus::sema
