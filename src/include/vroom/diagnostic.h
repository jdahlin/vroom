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

#include <initializer_list>
#include <stdint.h>
#include <optional>
#include <string_view>

#include "common/span.h"
#include "common/vector.h"
#include "vroom/storage.h"

namespace vroom
{

enum class Severity : uint8_t { Note, Remark, Warning, Error, Fatal };

/* How an operation ended.  The status is the fact; the diagnostics explain it.
   Only Ok and Failed follow from the input alone, and may be cached */
enum class Status : uint8_t {
    Ok,
    Failed,        /* the input is wrong: at least one error says how */
    SystemFailed,  /* the surroundings: unreadable file, full disk, memory */
    Cancelled,     /* the caller's StopFlag */
    InternalError, /* a bug of ours, reported; see Session::usable */
    Unimplemented  /* a part of this library that is still a stub */
};

/* Where a diagnostic points.  An empty path: at no source text (a wrong
   option, a missing library).  Lines and columns count from 1; 0 is none */
struct SourceLocation {
    std::string_view path;
    uint32_t line = 0;
    uint32_t column = 0;
    /* where that is in the text itself, which #line does not change: the text's
       number in Diagnostics::sources, from 1 (0: none is known), and the byte */
    uint32_t source = 0;
    uint32_t offset = 0;
};

/* a text that places are in: a file as it was read, once for each time that it
   was included */
struct DiagnosticSource {
    std::string_view path; /* what opens it */
    std::string_view text; /* a NUL is behind it */
    bool is_system = false;
    bool is_lost = false; /* it changed since: the text is blanks */
    SourceLocation included_from;
};

/* From `begin` up to, not including, line `end_line`, column `end_column` */
struct SourceRange {
    SourceLocation begin;
    uint32_t end_line = 0;
    uint32_t end_column = 0;
    uint32_t end_offset = 0; /* in begin's source; it may be another's */
};

/* A part of the source that the message is about */
struct DiagnosticRange {
    SourceRange range;
    std::string_view label; /* empty: marked without words */
};

/* whether an edit is right without a look at it */
enum class Applicability : uint8_t { Unknown, Certain, Maybe, HasPlaceholders };

/* An edit that would repair it: the range's text becomes `replacement` */
struct DiagnosticFix {
    SourceRange range;
    std::string_view replacement;
    Applicability applicability = Applicability::Unknown;
};

/* One message, with all that is needed to show it: who prints reads no source
   file, which may be a given one or have changed */
struct Diagnostic {
    Severity severity = Severity::Error;
    std::string_view id;          /* its stable name, for SARIF and tests */
    std::string_view message;     /* for people; may change */
    std::string_view group;       /* the warning's: "unused-variable" */
    bool raised_to_error = false; /* a warning by itself (-Werror) */
    SourceLocation location;
    /* the #include that its file came from, then where that file did */
    common::VspanRange<const SourceLocation> included_from;
    std::optional<std::string_view> source_line; /* the location's, if known */
    common::VspanRange<const DiagnosticRange> ranges;
    common::VspanRange<const DiagnosticFix> fixes;
    std::string_view help;    /* what to do about it, in words */
    std::string_view drawing; /* lines that show it, for a fixed-width font */
    std::string_view label;   /* what to say at the location itself */
    bool compares_types = false; /* its two quoted types are to be compared */
    /* it has no location because it is about the source as a whole, not
       because the command is wrong */
    bool is_of_source = false;
    common::VspanRange<const Diagnostic> notes; /* what explains it, in order */
};

/* The diagnostics of one operation, in the source's order whatever threads
   made them.  Owns all they point to.  One thread at a time adds */
class Diagnostics
{
  public:
    /* copies the strings, ranges, fixes and notes */
    void add(const Diagnostic &diagnostic);
    /* those from the `first` on go in front of the others, whose cause they
       are */
    void move_to_front(uint32_t first);

    common::VspanRange<const Diagnostic> all() const
    {
        return records;
    }
    /* the text of the next number (SourceLocation::source), which is returned.
       Its strings are copied */
    uint32_t source_add(const DiagnosticSource &source);
    /* a note on the source as a whole, for behind the totals; "": none */
    void closing_note_set(std::string_view text)
    {
        closing = storage.text_copy(text);
    }
    std::string_view closing_note() const
    {
        return closing;
    }
    common::VspanRange<const DiagnosticSource> sources() const
    {
        return texts;
    }
    /* an Error or a Fatal was added */
    bool has_error() const
    {
        return error_seen;
    }

  private:
    Diagnostic copy_of(const Diagnostic &diagnostic);
    SourceRange copy_of(const SourceRange &range);

    Storage storage;
    common::Owned<common::vector<Diagnostic>> records;
    common::Owned<common::vector<DiagnosticSource>> texts;
    std::string_view closing;
    bool error_seen = false;
};

/* Adds an error of these parts, as one text, and returns `status` */
Status refuse(Diagnostics &diagnostics, Status status, std::string_view id,
              std::initializer_list<std::string_view> message);

/* A stub's answer: an error that names `operation`, and the status to return.
   Every use is a part of the library left to write */
[[nodiscard]] Status unimplemented(Diagnostics &diagnostics,
                                   std::string_view operation);

/* What an operation made, or why it did not: `value` is whole when `status` is
   Ok and empty otherwise.  Ok can have warnings */
template <class T> struct Result {
    Status status = Status::Failed;
    Diagnostics diagnostics;
    T value{};
};

} // namespace vroom
#endif
