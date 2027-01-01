/*
 * deduced-functions.cpp: the specializations of function templates by what was
 * deduced (deduced-functions.h).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :model;

extern "C++" {

namespace cplusplus::sema
{

uint32_t DeducedFunctions::hash(const Key &key)
{
    return static_cast<uint32_t>(common::hash_combine(
        SpecializationKeys::hash(key.of, key.arguments, false, 0), key.given));
}

bool DeducedFunctions::is_of(const Record &record, const Key &key) const
{
    if (!(record.of == key.of) || record.given != key.given ||
        record.count != key.arguments.size())
        return false;
    for (uint32_t i = 0; i < record.count; i++)
        if (!(arguments[record.first + i] == key.arguments[i]))
            return false;
    return true;
}

Optional<DeclarationIndex> DeducedFunctions::find(const Key &key) const
{
    uint32_t at = index.find(
        hash(key), [&](uint32_t i) { return is_of(records[i], key); });
    if (at == common::no_index)
        return none_value;
    return records[at].made;
}

void DeducedFunctions::add(const Key &key, DeclarationIndex made)
{
    index.insert(hash(key), static_cast<uint32_t>(records.size()));
    records.append({.given = key.given,
                    .of = key.of,
                    .made = made,
                    .first = static_cast<uint32_t>(arguments.size()),
                    .count = static_cast<uint32_t>(key.arguments.size())});
    for (const TemplateArgument &argument : key.arguments)
        arguments.append(argument);
}

} // namespace cplusplus::sema

} // extern "C++"
