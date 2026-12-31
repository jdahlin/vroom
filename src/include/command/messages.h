/*
 * messages.h: diagnostics as text, for every front end.
 *
 * Purpose: one look, clang's, in the formats and styles that a Presentation
 * chooses.  A front end whose programs are read by others (rustc's JSON) puts
 * this text in its own.
 * Boundary: it changes no diagnostic and chooses no stream.
 */
#ifndef VCC_COMMAND_MESSAGES_H
#define VCC_COMMAND_MESSAGES_H

#include <stdint.h>
#include <string_view>

#include "command/presentation.h"
#include "common/buffer.h"
#include "common/span.h"
#include "vroom/diagnostic.h"

namespace command
{

/* what the messages are written on, as the program found it */
struct Surface {
    std::string_view program; /* what a message of no file is from */
    bool color = false;
};

/* of whom the messages are: a source's compile */
struct MessageOrigin {
    std::string_view directory; /* of the files that are written */
    std::string_view source;    /* as the command names it */
    common::VspanRange<const std::string_view> words; /* the command's */
    bool cxx_keywords = false;                        /* to color */
    bool c23_keywords = false;
};

/* A command's own messages, and those of its link, added to `text` as clang
   writes them: a line each, with the program's name where there is no place */
void messages_print(const vroom::Diagnostics &diagnostics,
                    const Surface &surface, common::Buffer &text);

/* A compile's, in the format and style that `presentation` has.  Writes the
   files that it asks for, and with fixes_applied changes the sources */
void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       const MessageOrigin &origin,
                       const Presentation &presentation, const Surface &surface,
                       common::Buffer &text);

/* the same of a part of them: `shown` are some of `diagnostics` */
void diagnostics_print(const vroom::Diagnostics &diagnostics,
                       common::VspanRange<const vroom::Diagnostic> shown,
                       const MessageOrigin &origin,
                       const Presentation &presentation, const Surface &surface,
                       common::Buffer &text);

/* "1 warning and 2 errors generated.", which clang says of each source */
struct Totals {
    uint32_t warnings = 0, errors = 0;
};
void totals_add(const vroom::Diagnostics &diagnostics, Totals &totals);
void totals_print(const Totals &totals, common::Buffer &text);

} // namespace command
#endif
