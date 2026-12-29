/*
 * message.h: how a layer says something about its input.
 *
 * Purpose: one form for the messages of the parts that have no diagnostic
 * engine (diag/diag.h): the linkers, the assembler, Rust's front end, and what
 * ends a job (common/fail.h).  A caller that gives a MessageSink gets each as
 * it is made; without one a layer writes text, as its program always did.
 * Boundary: no style and no stream.
 * Lifetime: what a Message points to is gone when `take` returns.
 */
#ifndef VCC_COMMON_MESSAGE_H
#define VCC_COMMON_MESSAGE_H

#include "common/attributes.h"

#include <stdarg.h>
#include <stdint.h>
#include <optional>
#include <string_view>

namespace common
{

enum class MessageLevel : uint8_t { Note, Remark, Warning, Error, Fatal };

/* A Note belongs to the message before it.  Lines count from 1; 0: none */
struct Message {
    MessageLevel level = MessageLevel::Error;
    std::string_view id;   /* its stable name; empty: it has none */
    std::string_view text; /* lines after the first explain it */
    std::string_view path; /* empty: it is about no file */
    uint32_t line = 0;
    uint32_t column = 0;
    std::optional<std::string_view> source_line; /* that line's text */
};

/* `take` is called from the threads that do the work, one at a time for each
   linker, front end or assembler */
struct MessageSink {
    void *context = nullptr;
    void (*take)(void *context, const Message &message) = nullptr;
};

/* `message` with the text that `format` makes, to `sink` */
VFORMAT(3, 0)
void message_give(const MessageSink &sink, Message message, const char *format,
                  va_list arguments);

} // namespace common
#endif
