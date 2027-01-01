/*
 * library-headers.h: the headers of the C++ library that several sources
 * include, themselves or by a header of the program.
 *
 * Purpose: says what is worth to be analysed once for all of them
 * (library-share.h).
 * Boundary: a search of text for #include lines: one in a part that #if leaves
 * out counts, and one that a macro names does not.  So it may say one header
 * too many or too few, and nothing but time may go by it.
 */
#ifndef VCC_VROOM_LIBRARY_HEADERS_H
#define VCC_VROOM_LIBRARY_HEADERS_H

#include <string_view>

#include "common/span.h"
#include "vroom/kept.h"
#include "vroom/plan.h"
#include "vroom/storage.h"

namespace vroom
{

/* of `jobs`, which differ in the source alone, those in `which`; `library`: the
   directory of its headers.  Adds the name of each that two of them include, in
   the order of __v/all.h, which keeps a header from depending on one that a
   source does not include */
void library_headers_find(common::VspanRange<const CompileJob> jobs,
                          common::VspanRange<const uint32_t> which,
                          std::string_view library, Storage &storage,
                          List<std::string_view> &headers);

} // namespace vroom
#endif
