/*
 * assembly.h: [ext:gnu_asm_statements] an asm statement: its template, operands,
 * clobbers and labels (doc/PLAN-sema2.md).
 */
#pragma once

#include "expression.h"
#include "iterator.h"
#include "label.h"

namespace cplusplus::sema2
{

enum class AssemblyPartKind : uint8_t { Output, Input, Clobber, Label };

/* one operand, clobber or label */
struct AssemblyPart {
    AssemblyPartKind kind{};
    /* an operand's [name]; Name(0): none */
    Name name{0};
    /* an operand's constraint, a clobber's string */
    StringUnits constraint{};
    /* an output's lvalue; an input's value, or the lvalue it is in
       memory */
    Optional<Expression> operand = none_value;
    /* asm goto's */
    Optional<sema2::Label> label = none_value;
};

/* how the statement is written */
struct AssemblyForm {
    /* the template */
    StringUnits text{};
    bool volatile_ = false;
    bool inline_ = false;
    /* "asm ( template : ...": the template's % names an operand */
    bool extended = false;
};

class Assembly : public Handle<AssemblyIndex>
{
    SEMA2_HANDLE_OPTIONAL(Assembly)
    Assembly(const Storage &storage, AssemblyIndex record)
        : Handle<AssemblyIndex>(storage, record)
    {
    }
    AssemblyForm form() const;
    /* the outputs, then the inputs, the clobbers and the labels */
    uint32_t part_count() const;
    AssemblyPart part(uint32_t i) const;
    using Parts = Positions<Assembly, AssemblyPart, &Assembly::part,
                            &Assembly::part_count>;
    Parts parts() const
    {
        return Parts(*this);
    }
};

} // namespace cplusplus::sema2
