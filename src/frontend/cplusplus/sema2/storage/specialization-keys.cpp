/*
 * specialization-keys.cpp: the specializations by template and arguments
 * (specialization-keys.h).
 */
#include "specialization-keys.h"
#include <string.h>

namespace cplusplus::sema2
{
namespace
{

/* (a word mixed into the hash: FNV-1a over its bytes' worth) */
uint32_t mixed(uint32_t hash, uint32_t word)
{
    hash ^= word;
    hash *= 0x01000193U;
    hash ^= hash >> 15;
    return hash;
}

} // namespace

uint32_t SpecializationKeys::argument_hash(uint32_t seed,
                                           const TemplateArgument &argument)
{
    uint32_t reference = 0;
    static_assert(sizeof argument.type.reference == sizeof reference);
    /* (both members of the union are one index: either reads its bits) */
    memcpy(&reference, &argument.type.reference, sizeof reference);
    seed = mixed(seed, static_cast<uint32_t>(argument.kind) |
                           static_cast<uint32_t>(argument.type.form) << 8 |
                           static_cast<uint32_t>(argument.type.which) << 16 |
                           uint32_t{argument.type.cv.const_} << 30 |
                           uint32_t{argument.type.cv.volatile_} << 31);
    seed = mixed(seed, reference);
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

/* the buckets, twice as many as records at most: grown and rehashed when
   the records reach half of them */
void SpecializationKeys::grow(Storage &storage)
{
    uint32_t buckets = storage.specialization_keys.size();
    if (storage.specializations.size() * 2 < buckets)
        return;
    uint32_t size = 64;
    if (buckets)
        size = buckets * 2;
    storage.specialization_keys.resize(size);
    for (uint32_t i = 0; i < size; i++)
        storage.specialization_keys[i] = none_value;
    for (uint32_t i = 0; i < storage.specializations.size(); i++) {
        SpecializationIndex s = SpecializationIndex::at(i);
        Storage::SpecializationRecord &r = storage.specializations[s];
        Optional<SpecializationIndex> &first =
            storage.specialization_keys[r.hash & (size - 1)];
        r.next = first;
        first = s;
    }
}

uint32_t SpecializationKeys::hash(DeclarationIndex of,
                                  CheckedSpan<const TemplateArgument> arguments,
                                  bool written, uint16_t defaulted)
{
    uint32_t made = mixed(0x811c9dc5U, of.number);
    made = mixed(made, uint32_t{written} | uint32_t{defaulted} << 1);
    for (const TemplateArgument &argument : arguments)
        made = argument_hash(made, argument);
    return made;
}

Optional<SpecializationIndex>
SpecializationKeys::find(const Storage &storage, DeclarationIndex of,
                         CheckedSpan<const TemplateArgument> arguments,
                         bool written, uint16_t defaulted)
{
    uint32_t buckets = storage.specialization_keys.size();
    if (!buckets)
        return none_value;
    uint32_t key = hash(of, arguments, written, defaulted);
    for (Optional<SpecializationIndex> s =
             storage.specialization_keys[key & (buckets - 1)];
         s; s = storage.specializations[*s].next) {
        const Storage::SpecializationRecord &r = storage.specializations[*s];
        if (r.hash == key && r.of == of && r.written == written &&
            r.default_arguments == defaulted &&
            same_arguments(storage, r, arguments))
            return *s;
    }
    return none_value;
}

SpecializationIndex
SpecializationKeys::add(Storage &storage, DeclarationIndex of,
                        CheckedSpan<const TemplateArgument> arguments,
                        DeclarationIndex made, bool written, uint16_t defaulted)
{
    uint32_t key = hash(of, arguments, written, defaulted);
    /* (`arguments` are never the table's own: it grows here) */
    Run<TemplateArgument> run{.first = storage.template_arguments.next(),
                              .count = arguments.size()};
    for (const TemplateArgument &argument : arguments)
        storage.template_arguments.append(argument);
    SpecializationIndex s =
        storage.specializations.append({.of = of,
                                        .arguments = run,
                                        .made = made,
                                        .written = written,
                                        .default_arguments = defaulted,
                                        .hash = key});
    grow(storage);
    uint32_t buckets = storage.specialization_keys.size();
    Optional<SpecializationIndex> &first =
        storage.specialization_keys[key & (buckets - 1)];
    /* (grow may have put it in its bucket already) */
    if (!(first == s)) {
        storage.specializations[s].next = first;
        first = s;
    }
    return s;
}

} // namespace cplusplus::sema2
