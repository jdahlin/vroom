/*
 * deduced-functions.h: the specialization a function template was found to
 * have for the arguments a call deduced and specified ([temp.deduct]/5), before
 * the defaults of the other parameters: what a later call that deduces
 * the same has, with its defaults and constraints not asked again.
 */
#pragma once

#include "storage.h"

namespace cplusplus::sema
{

class DeducedFunctions
{
  public:
    struct Key {
        DeclarationIndex of;
        /* of each parameter of the template: whether it has an argument, and
           whether that was specified, a pair of bits each */
        uint64_t given = 0;
        CheckedSpan<const TemplateArgument> arguments;
    };
    Optional<DeclarationIndex> find(const Key &key) const;
    void add(const Key &key, DeclarationIndex made);

  private:
    struct Record {
        uint64_t given = 0;
        DeclarationIndex of;
        DeclarationIndex made;
        uint32_t first = 0;
        uint32_t count = 0;
    };
    bool is_of(const Record &record, const Key &key) const;
    static uint32_t hash(const Key &key);
    OwnedArray<Record> records;
    OwnedArray<TemplateArgument> arguments;
    HashIndex index;
};

} // namespace cplusplus::sema
