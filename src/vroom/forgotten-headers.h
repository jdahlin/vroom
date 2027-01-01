/*
 * forgotten-headers.h: the headers of names that a program uses and does not include.
 *
 * Purpose: libstdc++'s headers include many others, and programs came to rely on it: index.cpp uses ostringstream
 * and never includes <sstream>.  vroom's own headers include little, and what such a program is told is the header
 * that it lacks, and not only that a name is not declared.
 * Boundary: names and text alone; which errors are about a name that was not found is compile.cpp's.
 */
#ifndef VCC_VROOM_FORGOTTEN_HEADERS_H
#define VCC_VROOM_FORGOTTEN_HEADERS_H

#include <string_view>

#include "common/span.h"
#include "common/vector.h"
#include "vroom/diagnostic.h"

namespace vroom
{

struct ForgottenHeader {
    std::string_view header; /* "sstream"; static */
    std::string_view name;   /* the first that needs it; in the text searched */
    size_t offset;           /* of it */
};

/* the headers of the names that `text` has as std::NAME, each once, behind
   those in `found` already */
void forgotten_headers_find(std::string_view text,
                            common::vector<ForgottenHeader> &found);

/* the header that declares `name`, of C++ or of C; empty: no standard one */
std::string_view standard_header_of(std::string_view name);

/* whether a header of this text only includes `files`, each of which has to be
   one of its (<__v/thread.h> in <mutex>): what it declares is there then */
bool is_read_by_parts(std::string_view text,
                      common::VspanRange<const char *const> files);

/* whether `file` is the header's: "DIR/mutex" for "mutex" */
bool is_file_of(std::string_view file, std::string_view header);

/* the identifier that begins at `start` of `text`; empty: none does */
std::string_view word_at(std::string_view text, size_t start);

} // namespace vroom
#endif
