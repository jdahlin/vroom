/*
 * bit-fields.h: [class.bit] the width of a bit-field and what it may be of.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class BitFieldRules
{
  public:
    explicit BitFieldRules(Context &context) : context(context)
    {
    }
    Analysed<Expression>
    bit_field_width(const syntax::MemberDeclaratorParts &parts);
    Analysed<Optional<int64_t>> width_value(Location at, Expression prvalue);
    Checked unnamed_bit_field(const syntax::MemberDeclaratorParts &parts,
                              Type type, const DeclSpecifiers &flags,
                              const SymbolAttributes &asked);
    Checked check_bit_field(Location at, Name name, Type type,
                            Optional<int64_t> width);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
