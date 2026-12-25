/*
 * constant-address.h: a pointer's or a reference's value in constant
 * evaluation (doc/PLAN-sema2-constexpr.md, "Memory"): what it designates
 * and the byte offset in it, in 64 bits, so that a pointer is a scalar as
 * any other and an object's bytes hold it in place of the target's address.
 */
#pragma once

#include "../model/index.h"

namespace cplusplus::sema2
{

class ConstantAddress
{
  public:
    enum class Base : uint8_t {
        /* the null pointer value ([basic.compound]/3.4) */
        Null,
        /* an object of the evaluation, by its serial number: one that has
           ended is found out ([basic.life]) */
        Object,
        /* a variable outside it */
        Variable,
        /* [lex.string]/13: a string-literal's object, by its expression */
        StringLiteral,
        Function,
        /* [class.temporary]/6: a temporary whose lifetime a kept object
           extends, by its kept block */
        Temporary,
        /* (no pointer: the virtual table pointer of an object whose most
           derived class is this one, the offset the subobject's in it) */
        VirtualTable,
        /* [ext:gnu_labels_as_values]: the block a label begins */
        Label,
        /* [expr.typeid]: the std::type_info object of a type, by its
           number (ConstantMemory::type_info_number) */
        TypeInfo,
    };
    constexpr ConstantAddress() = default;
    static constexpr ConstantAddress from_value(uint64_t value)
    {
        ConstantAddress made;
        made.bits = value;
        return made;
    }
    static ConstantAddress of_object(uint32_t serial)
    {
        return {Base::Object, serial};
    }
    /* [impl.clang] a pointer to no object that is a number, by the index
       the evaluation keeps it at (Null's, but not null) */
    static ConstantAddress of_number(uint32_t index)
    {
        return {Base::Null, index + 1};
    }
    static ConstantAddress of_temporary(uint32_t block)
    {
        return {Base::Temporary, block};
    }
    static ConstantAddress of_variable(DeclarationIndex variable)
    {
        return {Base::Variable, variable.position()};
    }
    /* one of more than size_limit bytes, without a union: its offsets take
       the union path's place */
    static ConstantAddress of_large_variable(DeclarationIndex variable)
    {
        return {large_variable, variable.position()};
    }
    static ConstantAddress of_function(DeclarationIndex function)
    {
        return {Base::Function, function.position()};
    }
    static ConstantAddress of_string(ExpressionIndex literal)
    {
        return {Base::StringLiteral, literal.position()};
    }
    static ConstantAddress of_label(LabelIndex label)
    {
        return {Base::Label, label.position()};
    }
    static ConstantAddress of_type_info(uint32_t number)
    {
        return {Base::TypeInfo, number};
    }
    static ConstantAddress of_virtual_table(DeclarationIndex most_derived,
                                            uint32_t offset)
    {
        return ConstantAddress(Base::VirtualTable, most_derived.position())
            .moved(offset);
    }
    constexpr uint64_t value() const
    {
        return bits;
    }
    constexpr Base base() const
    {
        if (is_large())
            return Base::Variable;
        return static_cast<Base>(bits >> 60);
    }
    constexpr bool is_null() const
    {
        return bits == 0;
    }
    constexpr uint32_t offset() const
    {
        return static_cast<uint32_t>(bits) & offset_bits_of();
    }
    /* [class.union]/2: which union members it was reached through, their
       positions added up: two members of one type are at one offset */
    constexpr uint32_t union_path() const
    {
        if (is_large())
            return 0;
        return static_cast<uint32_t>(bits) >> offset_bits;
    }
    constexpr ConstantAddress through_union(uint32_t position) const
    {
        ConstantAddress made;
        made.bits = (bits & ~uint64_t{path_mask}) |
                    ((bits + (uint64_t{position} << offset_bits)) & path_mask);
        return made;
    }
    /* [basic.compound]/3.2: "a pointer past the end of an object": the
       element it would point to is no object, so the one before it, which
       ends at its offset, says of which array it is */
    constexpr bool is_past_end() const
    {
        return (bits & past_end_bit) != 0;
    }
    /* an Object's serial, a Temporary's block */
    constexpr uint32_t number() const
    {
        return static_cast<uint32_t>(bits >> 32) & index_mask;
    }
    /* a Variable's, a Function's, a VirtualTable's class's */
    DeclarationIndex declaration() const
    {
        return DeclarationIndex::at(number());
    }
    LabelIndex label() const
    {
        return LabelIndex::at(number());
    }
    ExpressionIndex string() const
    {
        return ExpressionIndex::at(number());
    }
    /* the subobject `bytes` into the one it designates */
    constexpr ConstantAddress moved(uint32_t bytes) const
    {
        return at_offset(offset() + bytes, false);
    }
    constexpr ConstantAddress at_offset(uint32_t offset, bool past_end) const
    {
        ConstantAddress made;
        uint32_t mask = offset_bits_of();
        made.bits = (bits & ~(past_end_bit | mask)) | (offset & mask);
        if (past_end)
            made.bits |= past_end_bit;
        return made;
    }
    /* the same place in another object (whose own place is its start) */
    constexpr ConstantAddress in(ConstantAddress object) const
    {
        ConstantAddress made = object;
        made.bits |= bits & (past_end_bit | UINT32_MAX);
        return made;
    }
    constexpr bool same_object(ConstantAddress other) const
    {
        return ((bits ^ other.bits) & ~(past_end_bit | UINT32_MAX)) == 0 &&
               same_evaluation(other);
    }
    /* "represent the same address" ([basic.compound]/3) */
    constexpr bool same_place(ConstantAddress other) const
    {
        uint32_t path = ~offset_bits_of();
        return ((bits ^ other.bits) & ~(past_end_bit | path)) == 0 &&
               same_evaluation(other);
    }
    /* [lex.string]/9: "whether successive evaluations of a string-literal
       yield the same or a different object is unspecified": a
       StringLiteral's union_path counts them */
    constexpr bool same_evaluation(ConstantAddress other) const
    {
        return base() != Base::StringLiteral ||
               union_path() == other.union_path();
    }
    /* (serials and positions past this are not kept) */
    static constexpr uint32_t index_mask = (1U << 27) - 1;
    /* an object of more bytes has no addresses here, but for a variable */
    static constexpr uint32_t size_limit = 1U << 26;

  private:
    static constexpr unsigned offset_bits = 27;
    static constexpr uint32_t offset_mask = (1U << offset_bits) - 1;
    static constexpr uint32_t path_mask = ~offset_mask;
    static constexpr uint64_t past_end_bit = uint64_t{1} << 59;
    static constexpr auto large_variable = static_cast<Base>(15);
    constexpr bool is_large() const
    {
        return bits >> 60 == static_cast<uint8_t>(large_variable);
    }
    constexpr uint32_t offset_bits_of() const
    {
        if (is_large())
            return UINT32_MAX;
        return offset_mask;
    }
    ConstantAddress(Base base, uint32_t index)
        : bits(uint64_t{static_cast<uint8_t>(base)} << 60 | uint64_t{index}
                                                                << 32)
    {
        check_element(index <= index_mask);
    }
    uint64_t bits = 0;
};

} // namespace cplusplus::sema2
