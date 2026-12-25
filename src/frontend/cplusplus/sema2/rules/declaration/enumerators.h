/*
 * enumerators.h: [dcl.enum]/5 an enumeration's enumerators and their
 * underlying type, as written and as instantiated.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class Substitution;

class EnumeratorRules
{
  public:
    explicit EnumeratorRules(Context &context) : context(context)
    {
    }
    /* [temp.inst]/3: a class template's member enumeration, instantiated */
    Checked instantiated_enumeration(Substitution &substitution,
                                     Enumeration pattern);
    Analysed<Enumeration> instantiated_head(Substitution &substitution,
                                            Enumeration pattern);
    Checked instantiated_enumerators(Substitution &substitution,
                                     Enumeration made, Enumeration pattern);
    Checked enumerator_list(EnumSpecifier written, Enumeration e);
    Analysed<FundamentalType> underlying_of(Type named, Location at);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
