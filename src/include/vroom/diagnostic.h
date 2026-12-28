/*
 * diagnostic.h: what an operation has to say, as records.
 *
 * Purpose: errors and warnings leave the library as data, each operation's
 * apart, so that parallel jobs never mix their output and every front end
 * prints in its own compiler's style.
 * Boundary: the library writes to no stream and knows no style, colour or
 * terminal; a front end knows no reason for a message beyond its record.
 */
#ifndef VCC_VROOM_DIAGNOSTIC_H
#define VCC_VROOM_DIAGNOSTIC_H

#include <stdint.h>
#include <string_view>

#include "common/span.h"
#include "common/vector.h"
#include "vroom/storage.h"

namespace vroom
{

enum class Severity : uint8_t { Note, Remark, Warning, Error, Fatal };

/* How an operation ended.  The status is the fact; the diagnostics explain it. */
enum class Status : uint8_t {
    Ok,
    Failed,         /* the input is wrong: at least one error says how */
    InternalError,  /* a bug of ours, reported; the session goes on */
    Crashed,        /* the worker process ended: only from an Executor */
    PrefixMismatch, /* the unit does not fit the prefix: compile it alone */
    Unimplemented   /* a part of this library that is still a stub */
};

/* Where a diagnostic points.  An empty path: at no source text (a wrong
   option, a missing library).  Lines and columns count from 1; 0 is none */
struct SourceLocation {
    std::string_view path;
    uint32_t line = 0;
    uint32_t column = 0;
};

/* One message.  `id` is the diagnostic's stable name, for -W options, SARIF
   and tests; the text is for people and may change */
struct Diagnostic {
    Severity severity = Severity::Error;
    std::string_view id;
    std::string_view message;
    SourceLocation location;
};

/* The diagnostics of one operation, in the order they were made.  Owns their
   text.  One thread at a time adds */
class Diagnostics
{
  public:
    /* copies the strings */
    void add(const Diagnostic &diagnostic);

    common::VspanRange<const Diagnostic> all() const
    {
        return records;
    }
    /* an Error or a Fatal was added */
    bool has_error() const
    {
        return error_seen;
    }

  private:
    Storage storage;
    common::Owned<common::vector<Diagnostic>> records;
    bool error_seen = false;
};

/* A stub's answer: an error that names `operation`, and the status to return.
   Every use is a part of the library left to write */
[[nodiscard]] Status unimplemented(Diagnostics &diagnostics,
                                   std::string_view operation);

} // namespace vroom
#endif
