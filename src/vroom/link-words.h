/*
 * link-words.h: a link job in the words of its format's linker.
 *
 * Purpose: the linkers of ld/ and platform/ take GNU ld's, ld64's, link.exe's
 * and wasm-ld's command lines.  This is the one place that writes them, until
 * the linkers take a LinkJob themselves.
 * Boundary: says all that the job says, or refuses it: what a linker would
 * leave out in silence is Unimplemented here.  Reads no file.
 */
#ifndef VCC_VROOM_LINK_WORDS_H
#define VCC_VROOM_LINK_WORDS_H

#include <string_view>

#include "common/span.h"
#include "common/vector.h"
#include "ld/ld.h"
#include "vroom/plan.h"
#include "vroom/storage.h"

namespace vroom
{

struct LinkWords {
    ld::LinkFormat format = ld::LinkFormat::Elf;
    /* each ends in a null, and so does the list */
    common::Owned<common::vector<const char *>> words;
};

/* `threads`: 0: the linker's choice.  `object_names`: by input, what the words call a CompiledInput.  The words are
   in `storage` */
[[nodiscard]] Status
link_words_make(const LinkJob &job,
                common::VspanRange<const std::string_view> object_names,
                uint32_t threads, Storage &storage, LinkWords &to,
                Diagnostics &diagnostics);

} // namespace vroom
#endif
