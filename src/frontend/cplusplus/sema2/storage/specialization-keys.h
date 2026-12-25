/*
 * specialization-keys.h: the specializations of storage by template and
 * arguments ([temp.spec]/4: "a template-id ... that refers to the same
 * specialization": template-argument-equivalent arguments, [temp.type]),
 * found in constant time: a hash of the template and its arguments picks
 * a bucket, whose records are compared.  A written dependent template-id
 * ([temp.dep.type]/9.6) is a key of its own kind.
 */
#pragma once

#include "storage.h"

namespace cplusplus::sema2
{

class SpecializationKeys
{
  public:
    /* the record of `of` for `arguments`, if one was made */
    static Optional<SpecializationIndex>
    find(const Storage &storage, DeclarationIndex of,
         CheckedSpan<const TemplateArgument> arguments, bool written,
         uint16_t defaulted = 0);
    /* ... recorded: its arguments appended to their table */
    static SpecializationIndex
    add(Storage &storage, DeclarationIndex of,
        CheckedSpan<const TemplateArgument> arguments, DeclarationIndex made,
        bool written, uint16_t defaulted = 0);

  private:
    static uint32_t hash(DeclarationIndex of,
                         CheckedSpan<const TemplateArgument> arguments,
                         bool written, uint16_t defaulted);
    static uint32_t argument_hash(uint32_t seed,
                                  const TemplateArgument &argument);
    static void grow(Storage &storage);
};

} // namespace cplusplus::sema2
