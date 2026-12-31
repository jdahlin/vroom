/*
 * specialization-keys.cpp: the specializations by template and arguments
 * (specialization-keys.h).
 */
module;

#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :model;

extern "C++" {

namespace cplusplus::sema
{
namespace
{

uint32_t mixed(uint32_t hash, uint64_t word)
{
    return static_cast<uint32_t>(common::hash_combine(hash, word));
}

} // namespace

uint32_t SpecializationKeys::argument_hash(uint32_t seed,
                                           const TemplateArgument &argument)
{
    uint32_t reference = 0;
    static_assert(sizeof argument.type.reference == sizeof reference);
    /* (the members of the union are one number: each reads its bits) */
    memcpy(&reference, &argument.type.reference, sizeof reference);
    seed = mixed(seed,
                 common::pair_key(
                     static_cast<uint32_t>(argument.kind) |
                         static_cast<uint32_t>(argument.type.form) << 8 |
                         static_cast<uint32_t>(argument.type.which_low) << 16 |
                         uint32_t{argument.type.cv.const_} << 30 |
                         uint32_t{argument.type.cv.volatile_} << 31,
                     reference));
    seed = mixed(seed, argument.low);
    seed = mixed(seed, argument.high);
    if (argument.dependent)
        seed = mixed(seed, (*argument.dependent).number);
    return seed;
}

namespace
{

bool same_arguments(const Storage &storage,
                    const Storage::SpecializationRecord &r,
                    CheckedSpan<const TemplateArgument> arguments)
{
    if (r.arguments.count != arguments.size())
        return false;
    for (uint32_t i = 0; i < arguments.size(); i++)
        if (!(storage.template_arguments[r.arguments.first.after(i)] ==
              arguments[i]))
            return false;
    return true;
}

} // namespace

uint32_t SpecializationKeys::hash(DeclarationIndex of,
                                  CheckedSpan<const TemplateArgument> arguments,
                                  bool written, uint16_t defaulted)
{
    uint32_t made =
        mixed(0, common::pair_key(of.number, uint32_t{written} |
                                                 uint32_t{defaulted} << 1));
    for (const TemplateArgument &argument : arguments)
        made = argument_hash(made, argument);
    return made;
}

Optional<SpecializationIndex>
SpecializationKeys::find(const Storage &storage, DeclarationIndex of,
                         CheckedSpan<const TemplateArgument> arguments,
                         bool written, uint16_t defaulted)
{
    uint32_t at = storage.specialization_keys.find(
        hash(of, arguments, written, defaulted), [&](uint32_t i) {
            const Storage::SpecializationRecord &r =
                storage.specializations[SpecializationIndex::at(i)];
            return r.of == of && r.written == written &&
                   r.default_arguments == defaulted &&
                   same_arguments(storage, r, arguments);
        });
    if (at != common::no_index)
        return SpecializationIndex::at(at);
    return none_value;
}

SpecializationIndex
SpecializationKeys::add(Storage &storage, DeclarationIndex of,
                        CheckedSpan<const TemplateArgument> arguments,
                        DeclarationIndex made, bool written, uint16_t defaulted)
{
    uint32_t key = hash(of, arguments, written, defaulted);
    HackLock hack;
    if (hack_sema) /* (another thread's, since this one looked) */
        if (auto known = find(storage, of, arguments, written, defaulted)) {
            if (!written)
                hack_give_up("a specialization made twice");
            return *known;
        }
    /* (`arguments` are never the table's own: it grows here) */
    Run<TemplateArgument> run{.first = storage.template_arguments.next(),
                              .count = arguments.size()};
    for (const TemplateArgument &argument : arguments)
        storage.template_arguments.append(argument);
    const SpecializationIndex made_at = storage.specializations.append(
        {.of = of, .arguments = run, .made = made, .written = written, .default_arguments = defaulted});
    storage.specialization_keys.insert(key, made_at.position());
    return made_at;
}

} // namespace cplusplus::sema

} // extern "C++"
