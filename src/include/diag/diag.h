#pragma once
/*
 * The diagnostics engine: records, their text styles, JSON, SARIF and HTML, the
 * warning options and `#pragma diagnostic`.
 *
 * A location is a number.  What it stands for (a file's text, a line, the
 * macro it came from) the engine asks of a SourceMap, which the owner of the
 * locations fills in: the preprocessor, for the front ends.
 */
#include <array>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "common/attributes.h"
#include "common/message.h"
#include "common/region.h"
#include "common/span.h"
#include "common/buffer.h"
#include "diag/warning-choice.h"
#include "diag/warning-policy.h"
#include "frontend/lex/lex.h"

namespace diag
{

/* what the command line says of the diagnostics */
struct Options {
    const char *main{}; /* the source file, as given */
    const char
        *cwd{};  /* relative paths are relative to this (NULL: process cwd) */
    int errfd{}; /* diagnostics (0: stderr) */
    common::Buffer *output{}; /* takes their text in place of errfd */
    int cxx{};                /* C++ (its standard's year); 0: C */
    int c23{};                /* -std=c23/gnu23 */
    int diag_color{}; /* diagnostics: 1 colors, -1 none, 0 when errfd is a terminal */
    int diag_noflag{};        /* -fno-diagnostics-show-option: no " [-Wflag]" */
    int diag_nocaret{};       /* -fno-caret-diagnostics: no source lines */
    int diag_nolocation{};    /* -fno-show-source-location: no "FILE:1:2: " */
    int diag_nocolumn{};      /* -fno-show-column: "FILE:1: " */
    int diag_nolinenumbers{}; /* -fno-diagnostics-show-line-numbers */
    int diag_nofixits{};      /* -fno-diagnostics-fixit-info: none is drawn */
    int diag_show_id{}; /* -fdiagnostics-show-id: " [id]" after the flag */
    int diag_format{}; /* -fdiagnostics-format=: FormatText, FormatJson (a record per line), FormatSarif */
    int diag_style{}; /* -fdiagnostics-style=: StyleVcc (default), StyleClang, StyleNarrated */
    int diag_unicode{}; /* -fdiagnostics-text-art-charset=unicode: box-drawing gutter and connectors */
    int diag_parseable{}; /* -fdiagnostics-parseable-fixits: clang's fix-it:"file":{l:c-l:c}:"text" lines */
    int diag_patch{}; /* -fdiagnostics-generate-patch: the fix-its as a unified diff (GCC's) */
    int fix_apply{}; /* --fix: machine-applicable fix-its written to the files */
    const char *
        sarif_file{}; /* -fdiagnostics-add-output=sarif:file=F: SARIF there too */
    const char *
        html_file{}; /* -fdiagnostics-add-output=html:file=F: a page of the records */
    char *const *argv{}; /* the command line (SARIF's invocation) */
    int argc{};
    common::VspanRange<const WarningChoice> warnings; /* in order */
    bool warnings_off{};                              /* -w */
    bool pedantic_errors{};                           /* -pedantic-errors */
    /* -ferror-limit=: the error after so many is a fatal one that says so;
       0: no limit */
    int error_limit{};
    /* -verify: nothing is printed; the diagnostics are compared with the
       comments' directives of these prefixes (0: not verifying) */
    const char *const *verify_prefixes{};
    int verify_prefix_count{};
    unsigned verify_ignored{}; /* -verify-ignore-unexpected: 1 << 0 errors,
                                  1 warnings, 2 remarks, 3 notes */
    int *verify_problems{};    /* ... how many differences there are */
    const common::MessageSink
        *verify_messages{}; /* what takes them; null: errfd */
    /* pp::pp_open gives the unit whose main file cannot be entered too, for its
       records (pp::open_failed) */
    bool failed_unit_kept{};
    int fatal_continue{}; /* -E text: a fatal error (file not found) does not end the TU, as clang */
};

/* ---------------- where locations point ---------------- */

/* a file that locations are in */
struct SourceFile {
    const lex::File *lex_file; /* its path, its text and, for colours, tokens */
    uint32_t location_base;    /* the location of its first byte */
    uint32_t index;            /* which of the unit's files */
    uint32_t included_from;    /* the #include's location (0: none) */
    uint32_t pragma_state; /* Engine::pragma_state when the file was entered */
    bool is_system;
};

struct Record;

/* the owner of the locations answers these; `context` is Engine::source_context */
struct SourceMap {
    /* the file at or before location; false when there is none.  The location
       may be past its end */
    bool (*file)(const void *context, uint32_t location, SourceFile *file);
    /* the presumed line (#line) */
    uint32_t (*line)(const void *context, uint32_t location);
    /* the presumed file name (as spelled: no -fmacro-prefix-map), line and
       column; false when location is in no file */
    bool (*place)(const void *context, uint32_t location, const char **name,
                  uint32_t *name_length, uint32_t *line, uint32_t *column);
    bool (*is_in_system_header)(const void *context, uint32_t location);
    /* the end of the token at location */
    uint32_t (*token_end)(const void *context, uint32_t location);
    /* [begin, end) lies in a macro's name: to change the text there is to
       change the macro's body */
    bool (*is_in_macro_name)(const void *context, uint32_t begin, uint32_t end);
    /* record, new under top (or top itself), may be of a token from a macro:
       its location to the expansion's, and the notes of the way there */
    void (*expansion_notes_adjust)(void *context, Record *top, Record *record);
};

/* ---------------- records ---------------- */

inline constexpr int LevelNote = 0, LevelRemark = 1, LevelWarning = 2,
                     LevelError = 3, LevelFatal = 4;
/* FormatRecords: nothing is written, the records are read from the engine */
inline constexpr int FormatText = 0, FormatJson = 1, FormatSarif = 2,
                     FormatRecords = 3;
/* the text renderers: vcc's (labels, several lines, folded notes, help), clang's
   exactly, and one in words for screen readers (miette's "narratable") */
inline constexpr int StyleVcc = 0, StyleClang = 1, StyleNarrated = 2;
/* a suggestion's applicability (rustc): safe to apply, maybe, has placeholders */
inline constexpr int ApplicabilityUnspecified = 0, ApplicabilityMachine = 1,
                     ApplicabilityMaybe = 2, ApplicabilityPlaceholder = 3;
/* (or'ed in) the fix changes a macro's name itself, not its body: kept */
inline constexpr int ApplicabilityOfName = 0x80;

struct RecordSpan {
    uint32_t b, e;
    const char *label;
};
struct RecordFixit {
    uint32_t b, e;
    const char *s;
    uint8_t app;
};
/*
 * Every diagnostic is built as a record in the unit's arena and rendered from it
 * (text, JSON, SARIF); report_at and its like are thin wrappers.  A note
 * reported after its diagnostic becomes that diagnostic's child.  Records are
 * only built on the error path; nothing here runs for a unit without
 * diagnostics.
 *
 *   Record *d = record_begin(engine, LevelError, loc, "expected '%s'", "x");
 *   record_label_add(engine, d, b, e, "this");    // a range (label null: plain ~)
 *   record_fixit_add(engine, d, b, e, ";", ApplicabilityMachine); // replace [b, e)
 *   record_note_add(engine, d, loc2, "to match this '('");
 *   record_emit(engine, d);
 */
struct Record {
    Record *next;         /* the next record (top level), or the next child */
    Record *kids, *klast; /* notes, in order */
    const char *id;       /* clang's diagnostic name or vcc_*; NULL: none yet */
    const char *fmt;      /* the format the message came from (the id's key) */
    const char *flag;     /* warning flag without "-W", or NULL */
    const char *msg;      /* the message, without the flag */
    const char *label;    /* the primary location's label, or NULL */
    const char
        *help; /* an action that fixes it, in words ("= help: ..."), or NULL */
    const char *
        art; /* a text-art diagram under the snippet (lines, no final newline), or NULL */
    const void *
        track; /* the return address in vcc's reporting function (VCC_TRACK_DIAG) */
    const char
        *ms; /* the diagnosed token's spelling when it came from a macro */
    RecordSpan *span;
    RecordFixit *fix;
    uint32_t loc; /* primary location; UINT32_MAX: none */
    uint32_t mlen, nspan, nfix, cspan, cfix;
    uint8_t level;  /* Level* as rendered (a -Werror warning is LevelError) */
    uint8_t werror; /* a warning promoted by -Werror */
    /* the message sets two types against each other */
    uint8_t compares_types;
    /* the text has no place in the source (the assembler's): loc names the
       file, and no line of it shows */
    uint8_t no_snippet;
    uint8_t emitted;
    uint8_t
        dup; /* a header warning another TU of this build printed: not rendered */
};

/* ---------------- the engine ---------------- */

/* #pragma diagnostic: a state is a list of nodes, each one flag's mapping and
   the state it was set in (0: the command line's) */
struct PragmaNode {
    uint32_t prev{};
    Severity severity{};
    WarningGroup group;
};
struct PragmaTransition {
    uint32_t loc, st;
};

/* a unit's diagnostics.  Zeroed memory, then engine_open. */
struct Engine {
    const Options *options{};
    WarningPolicy policy; /* the options' */
    const SourceMap *source{};
    void *source_context{};
    common::Region *memory{}; /* the records' */
    int error_count{}, warning_count{};
    jmp_buf *fatal_jump{}; /* fatal errors end the unit here */
    /* the state in force, and where it changed */
    PragmaNode *pragma_nodes{};
    PragmaTransition *pragma_transitions{};
    uint32_t pragma_node_count{}, pragma_transition_count{}, pragma_state{},
        pragma_stack_depth{};
    std::array<uint32_t, 64> pragma_stack{};
    uint32_t
        pragma_enabling_count{}; /* "warning"/"error" nodes: only they turn a warning on */
    int color{};                 /* diagnostics in colour */
    uint32_t
        last_file{}; /* the file of the last diagnostic + 1 (for "In file included from") */
    Record *head{}, *tail{}; /* the unit's records */
    bool track{};    /* VCC_TRACK_DIAG: vcc's call site after each diagnostic */
    bool finished{}; /* finish ran (JSON flushed, SARIF written) */
    bool fatal_returns{};       /* (fatal_returns_set) */
    bool limit_reached{};       /* Options::error_limit's fatal error is out */
    const char *closing_note{}; /* (closing_note_set) */
    Record *
        pending_structured{}; /* -fdiagnostics-format=json: the record not yet written */
    Record *
        pending_text{}; /* vcc's text style: the record not yet rendered (its notes may follow) */
    uint32_t
        previous_location{}; /* clang's LastLoc + 1 (0: none) and LastLevel: the previous record's */
    uint8_t previous_level{};
};

void engine_open(Engine *engine, const Options *options,
                 const SourceMap *source, void *source_context,
                 common::Region *memory);

/* ---------------- reporting ---------------- */

struct Span {
    uint32_t b, e;
};
struct Fixit {
    uint32_t b, e;
    const char *s;
    uint8_t app;
}; /* app: Applicability* */
using Spans = common::VspanRange<const Span>;
using Fixits = common::VspanRange<const Fixit>;
/*
 * A report with clang's source snippet extras: ranges underlined with ~
 * (locations [b, e)), and fix-it hints (replace [b, e) with s; b == e
 * inserts) printed under the caret line.
 */
struct Info {
    const char *what;
    uint32_t loc;
    Spans r;
    Fixits fx;
    /* the diagnosed token when it came from a macro expansion (loc: the expansion's): its spelling */
    std::string_view macro_token;
};

/* a diagnostic at loc; what: "error", "warning", "note", "fatal error"
   (longjmp/exit) */
VFORMAT(4, 5)
void report_at(Engine *engine, uint32_t loc, const char *what, const char *fmt,
               ...);
void report_va(Engine *engine, uint32_t loc, const char *what, const char *fmt,
               va_list ap);
/* an error whose text has no place in the source */
void report_placeless_va(Engine *engine, const char *fmt, va_list ap);
VFORMAT(3, 4)
void report_extended(Engine *engine, const Info *d, const char *fmt, ...);
void report_extended_va(Engine *engine, const Info *d, const char *fmt,
                        va_list ap);
/* report a warning with its flag (clang's " [-Wflag]" / " [-Werror,-Wflag]"
   suffix); false if it is off */
VFORMAT(4, 5)
bool warning_report(Engine *engine, const Nature &nature, const Info *d,
                    const char *fmt, ...);

VFORMAT(4, 5)
Record *record_begin(Engine *engine, int level, uint32_t loc, const char *fmt,
                     ...);
VFORMAT(4, 0)
Record *record_begin_va(Engine *engine, int level, uint32_t loc,
                        const char *fmt, va_list ap);
/* record_begin for a finished message of any length; flag is a warning group
   (null or "": none) */
Record *record_text_begin(Engine *engine, int level, uint32_t loc,
                          const char *text, size_t length, const char *flag);
void record_label_add(Engine *engine, Record *d, uint32_t b, uint32_t e,
                      const char *label = {});
void record_fixit_add(Engine *engine, Record *d, uint32_t b, uint32_t e,
                      const char *s, int app);
VFORMAT(3, 4)
void record_help_set(Engine *engine, Record *d, const char *fmt, ...);
/* a diagram shown under the source lines in the vcc style (GCC's text art) */
void record_art_set(Engine *engine, Record *d, const char *s, size_t n);
/* 0: the style shows no diagram; 1: ASCII; 2: Unicode box drawing */
int art_style(const Engine *engine);
VFORMAT(4, 5)
Record *record_note_add(Engine *engine, Record *d, uint32_t loc,
                        const char *fmt, ...);
/* a note made as a record of its own, behind d's others */
void record_note_append(Record *d, Record *k);
/* n among top's notes right after `after` (top itself: first) */
void record_note_insert(Record *top, Record *after, Record *n);
/* the token spelling when loc is a macro expansion's (clang's caret at the invocation) */
void record_macro_set(Record *d, const char *ms, uint32_t mlen);
/* a warning's flag (" [-Wflag]"; werror: " [-Werror,-Wflag]") */
void record_flag_set(Record *d, const char *flag);
/* ... and, of an error, whether an option or a pragma made it one */
void record_nature_set(Record *d, const Nature &nature);
/* ... and that -Werror made it an error */
void record_promoted_set(Record *d);
/* render (and keep) the record; a fatal error ends the unit */
void record_emit(Engine *engine, Record *d);

/*
 * VCC_TRACK_DIAG=1 prints with each diagnostic where in vcc it was reported
 * (rustc's -Z track-diagnostics): each reporting function (cc_report_error, report,
 * report_extended, ...) leaves its return address here, and the record keeps it;
 * it is symbolized (atos) only when printed.  Nothing at the call sites:
 * a __FILE_NAME__:__LINE__ argument or a thread-local store there changed
 * the hot paths' code (+0.6 % / +1.5 % pp).
 */
extern thread_local const void *report_site_pc;
/* the next record's id when its format serves several (then NULL) */
extern thread_local const char *next_id;
/* the id of a format, for a caller that formats the message itself */
const char *format_id_find(const char *fmt);
/* level name as clang prints it ("error", "fatal error", ...) */
const char *level_name(int level);

/* ---------------- the warning options and #pragma diagnostic ---------------- */

/* a diagnostic's severity at loc by the options and the pragmas */
Severity severity_at(const Engine *engine, const Nature &nature, uint32_t loc);
/* ... by the options alone, whether there is any place where it shows */
bool warning_is_on(const Engine *engine, const Nature &nature);
/* the level one is reported at at loc: LevelWarning, LevelError, or -1: it is
   off, or in a system header, where clang shows none of these, whatever the
   options make of them */
int warning_level(const Engine *engine, const Nature &nature, uint32_t loc);
/* "push", "pop", "ignored|warning|error|fatal \"-Wflag\"": the text [q, e) after "diagnostic" */
void pragma_handle(Engine *engine, const char *q, const char *e, uint32_t loc);
/* the end of the file included at included_from (0: not included) */
void pragma_file_end(Engine *engine, uint32_t included_from);
/* any pragma changed a flag's state: per-location answers can differ */
int pragma_active(const Engine *engine);
/* the nodes that are "warning" or "error": the count, for a test inline */
const uint32_t *warning_enabled_count_reference(const Engine *engine);

/* ---------------- the end of a unit ---------------- */

/* a fatal error reported from here on returns instead of ending the job
   (`returns`), or ends it again */
void fatal_returns_set(Engine *engine, bool returns = true);
/* a record still waiting for its notes, rendered now */
void pending_text_flush(Engine *engine);
/* the end of the unit's diagnostics: the last JSON record, the SARIF log (summary_print calls it) */
void finish(Engine *engine);
/* "N errors generated." (clang's summary), if there were any */
void summary_print(Engine *engine);
/* a note of the whole unit, a static text, after the summary (in the text
   formats) */
void closing_note_set(Engine *engine, const char *text);

} // namespace diag
