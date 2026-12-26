/*
 * assembly-checks.h: [ext:gnu_asm_statements] what clang checks of a whole asm
 * statement, beside each operand under its constraint.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"
#include "frontend/assembly-constraint.h"

namespace cplusplus::sema2
{

class AssemblyChecks
{
  public:
    AssemblyChecks(Context &context, const AssemblyForm &form,
                   const ScratchFrame<AssemblyPart> &parts)
        : context(context), parts(parts), form(form)
    {
    }
    /* each % of the template, at `at`, names an operand or a label */
    Checked references(Location at);
    /* the clobber in `string`: a register's name, and no operand's */
    Checked clobber(SyntaxElement string);
    /* an input tied to an output is alone with it, and of its size */
    Checked ties();
    /* an input only an immediate satisfies: a constant is in its range (that
       it is one, the lowering says: it may be after inlining) */
    static Checked immediate(Context &context, Expression input,
                             const char *constraint);
    /* whether `written` has a null character among its own */
    static bool has_embedded_null(const Context &context, StringUnits written);

  private:
    uint32_t outputs() const;
    /* the operands and the labels, which the template's numbers count */
    uint32_t numbered() const;
    AssemblyPart numbered_part(uint32_t number) const;
    /* ... and once more each output that is read too */
    uint32_t read_outputs() const;
    /* what `reference` names, none if nothing */
    Optional<uint32_t>
    named(const frontend::AssemblyReference &reference) const;
    /* clang's message of the template's first fault, "" none */
    const char *fault() const;
    /* whether the template names the operand `number` */
    bool prints(uint32_t number) const;
    /* the output an input of `constraint` is tied to */
    Optional<uint32_t> tied_output(StringUnits constraint) const;
    frontend::AssemblyTied tied(uint32_t number) const;
    Checked tie(uint32_t input, uint32_t output);
    /* the register of the target the operand `part` must be in, written to
       `name`; false: none */
    bool operand_register(const AssemblyPart &part, common::Buffer *name) const;

    Context &context;
    const ScratchFrame<AssemblyPart> &parts;
    const AssemblyForm &form;
};

} // namespace cplusplus::sema2
