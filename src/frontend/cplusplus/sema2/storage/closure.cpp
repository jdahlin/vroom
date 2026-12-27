/*
 * closure.cpp: the queries of a closure type's record (model/closure.h).
 */
#include "storage.h"
#include "../model/closure.h"

namespace cplusplus::sema2
{

Class Closure::type() const
{
    return *Declaration(*home, home->closures[at].type).as_class();
}

Optional<Declaration> Closure::call_operator() const
{
    return handle<Declaration>(*home, home->closures[at].call_operator);
}

Optional<Function> Closure::call_function() const
{
    auto called = call_operator();
    if (!called)
        return none_value;
    if (auto generic = called->as_template())
        return generic->pattern()->as_function();
    return called->as_function();
}

bool Closure::is_generic() const
{
    auto called = call_operator();
    return called && called->as_template();
}

bool Closure::has_lambda_capture() const
{
    return home->closures[at].lambda_capture;
}

Optional<Class> Closure::initializer_class() const
{
    return handle<Class>(*home, home->closures[at].initializer_class);
}

bool Closure::is_written_constexpr() const
{
    return home->closures[at].constexpr_;
}

CaptureDefault Closure::capture_default() const
{
    return home->closures[at].capture_default;
}

Optional<CaptureIndex> Closure::first_capture() const
{
    return home->closures[at].first;
}

Capture Closure::capture(CaptureIndex which) const
{
    const CaptureRecord &record = home->captures[which];
    return {.kind = {.entity = handle<Declaration>(*home, record.entity),
                     .by_copy = record.by_copy,
                     .object = record.object,
                     .declared = record.declared,
                     .pack = record.pack,
                     .expansion = record.expansion,
                     .from = record.from},
            .member = *Declaration(*home, record.member).as_data_member(),
            .initializer = Expression(*home, record.initializer)};
}

Optional<CaptureIndex> Closure::next_capture(CaptureIndex which) const
{
    return home->captures[which].next;
}

Optional<ClosurePackIndex> Closure::first_pack() const
{
    return home->closures[at].packs;
}

ClosurePack Closure::pack(ClosurePackIndex which) const
{
    const ClosurePackRecord &record = home->closure_packs[which];
    return {.parameter = record.parameter,
            .variable = handle<Declaration>(*home, record.variable)};
}

Optional<ClosurePackIndex> Closure::next_pack(ClosurePackIndex which) const
{
    return home->closure_packs[which].next;
}

Optional<Declaration> Closure::context() const
{
    return handle<Declaration>(*home, home->closures[at].context);
}

uint32_t Closure::default_argument_of() const
{
    return home->closures[at].default_argument_of;
}

Optional<Closure> Closure::previous() const
{
    Optional<ClosureIndex> before = home->closures[at].previous;
    while (before && home->closures[*before].implied)
        before = home->closures[*before].previous;
    return handle<Closure>(*home, before);
}

bool Closure::is_unit_local() const
{
    return home->closures[at].unit_local;
}

bool Closure::is_implied() const
{
    return home->closures[at].implied;
}

Optional<uint32_t> Closure::element() const
{
    return home->closures[at].element;
}

Optional<ClosureLevelIndex> Closure::first_level() const
{
    return home->closures[at].levels;
}

Optional<ClosureLevelIndex> Closure::next_level(ClosureLevelIndex which) const
{
    return home->closure_levels[which].next;
}

Specialization Closure::arguments(ClosureLevelIndex which) const
{
    return {*home, home->closure_levels[which].arguments};
}

uint16_t Closure::depth(ClosureLevelIndex which) const
{
    return home->closure_levels[which].depth;
}

bool Closure::is_known() const
{
    return home->closures[at].pattern_levels == 0u;
}

uint32_t Closure::pattern_levels() const
{
    if (auto left = home->closures[at].pattern_levels)
        return *left;
    return first_levels(Declaration(type()).scope().template_levels());
}

Optional<Closure> Closure::pattern() const
{
    return handle<Closure>(*home, home->closures[at].pattern);
}

} // namespace cplusplus::sema2
