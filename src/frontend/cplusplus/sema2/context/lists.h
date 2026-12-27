/*
 * lists.h: a run of one of storage's lists made from handles (their
 * indexes appended together), for the context and its builders.
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

/* a run of a list: the elements' indexes, appended together */
template <typename Element, typename H>
inline Run<Element> list(List<Element> &elements, CheckedSpan<const H> handles)
{
    Run<Element> run{.first = elements.next(), .count = handles.size()};
    for (H handle : handles)
        elements.append(handle.index());
    return run;
}
template <typename Element, typename H>
inline Run<Element> list(List<Element> &elements,
                         const ScratchFrame<H> &handles)
{
    return list(elements, handles.span());
}

} // namespace cplusplus::sema2
