#ifndef VCC_PP_H
#define VCC_PP_H
/*
 * vcc preprocessor: C (gnu11) translation phase 4, pull model.
 *
 * pp_token_next() hands out one fully macro-expanded token at a time.  Files come
 * from the token cache (lex.h) and are never copied: a file context and an
 * object-like macro body are (pointer, index) into the immutable token
 * arrays.  Only function-like expansions write tokens, into a per-TU arena
 * that is reset whenever the context stack is back at file level.
 *
 * Expansion follows clang's model exactly (it is the parity target): a
 * "disabled" bit per macro while its expansion is on the stack, a paint bit
 * (PP_TOKEN_FLAG_NO_EXPAND) on identifier tokens read while their macro was disabled, and
 * clang's argument pre-expansion, paste and whitespace rules.
 */
#include <setjmp.h>
#include <stdbool.h>
#include <stdarg.h>
#include <atomic>

#include "arch/x64/x86features.h"
#include "common/vector.h"
#include "common/attributes.h"
#include "common/path-prefix.h"
#include "diag/diag.h"
#include "frontend/lex/lex.h"

namespace pp
{

enum {
    PpTokenKindDirectiveLine = lex::
        LexTokenKindCount, /* a line to pass through: s = "pragma ...", "ident ..." */
    PpTokenKindEmbedRun, /* #embed's bytes, s[0, len): embed_runs() */
};

enum {
    /* a PpTokenKindDirectiveLine whose text is the source's own, at loc (the
       bit of LexTokenFlagRawString, which a line has no use for) */
    PpTokenFlagSourceText = 8,
    PpTokenFlagNoExpand = 16,  /* painted: never expand (C11 6.10.3.4p2) */
    PpTokenFlagNoPaste = 32,   /* a ## that came from an argument */
    PpTokenFlagFromMacro = 64, /* from a macro expansion (diagnostics) */
    PpTokenFlagEmbedEnd =
        128, /* #embed's last byte: -E prints a space after it (clang) */
};

struct Ptok {
    const char *s; /* spelling; raw (with splices) if LEX_TOKEN_FLAG_SPLICED */
    uint32_t len;
    uint32_t id;  /* interned id (LEX_TOKEN_IDENTIFIER) */
    uint32_t loc; /* TU source location (file base + offset) */
    uint8_t kind,
        flags; /* lex_token_kind / PP_TOKEN_KIND_*, LEX_TOKEN_FLAG_* | PP_TOKEN_FLAG_* */
    uint16_t
        ctr; /* pp internal: __COUNTER__ digits in the spelling (header cache) */
};

/* main: the source file ("<stdin>" with main_src) */
struct Opts : diag::Options {
    const char *
        main_src{}; /* non-NULL: the main file's bytes (stdin), main_len of them */
    size_t main_len{};
    const char *const
        *dirs{}; /* search path: -iquote dirs, then -I, -isystem, -idirafter */
    /* or NULL: where each path is added that was looked at and has no file */
    common::vector<const char *> *absent{};
    const char *const *edirs{}; /* --embed-dir: #embed's search path */
    int nedirs{};
    int ndirs{}, nquote{}; /* dirs[0..nquote) only for "" includes */
    int nsys1{}; /* dirs[nsys1 - 1..) are system directories (0: none) */
    int xc0{},
        xc1{}; /* dirs[xc0..xc1) are extern "C" system directories (clang's ExternCSystem) */
    const char
        *predef{}; /* "<built-in>": #define/#undef/#include lines, run first */
    common::VspanRange<const common::PathPrefix>
        shown_prefixes; /* -fmacro-prefix-map, for __FILE__ */
    const char *const
        *fwdirs{}; /* framework dirs: <A/b.h> -> DIR/A.framework/Headers/b.h */
    int nfwdirs{};
    int unsigned_char{};
    int asm_mode{}; /* assembler-with-cpp: unknown directives pass, # need not stringify */
    int split_dollars{}; /* '$' is no identifier character (an assembler source without -fdollars-in-identifiers) */
    int no_operator_names{}; /* C++: -fno-operator-names, `and` is an identifier */
    /* a front end reads the tokens: a replayed header's lose which of them
       touch ([lex.pptoken]'s .* and <::) */
    int no_header_cache{};
    int ms_pragma{}; /* C++ for MSVC: __pragma(...) is an operator */
    /* C++: the front end's answer to the feature query QUERY ("__has_builtin",
       ...) of OPERAND, and what of the dialect it depends on (CxxDialect) */
    long long (*cxx_feature)(const Opts *o, const char *query,
                             const char *operand){};
    unsigned cxx_dialect{};
    /* ... and x86-64's features on the command line, or null */
    const X86Features *x86_features{};
    int target{}; /* PpLinuxAarch64 .. (the enumeration below) */
    const char *
        target_triple{}; /* the target as written (x86_64-w64-mingw32): __is_target_arch and its like */
    int error_limit{};    /* -ferror-limit=: 0 default (20), -1 none */
    int macro_bt_limit{}; /* -fmacro-backtrace-limit=: 0 default (6), -1 none */
    int spell_limit{}; /* -fspell-checking-limit=: 0 default (50), -1 none; -2 -fno-spell-checking */
    int has_epoch{}; /* SOURCE_DATE_EPOCH set: __DATE__/__TIME__/__TIMESTAMP__ from epoch, UTC */
    long long epoch{};
    int trigraphs{}; /* strict -std (not c23) or -trigraphs: ??x replaced before lexing */
    int c89{}; /* -std=c89/-ansi: strict C89 lexing */
    bool
        no_gnu_library{}; /* -std=cNN, not gnuNN: GNU's library functions are no builtins */
    int no_digraphs{};        /* strict C89/C90, excluding amendment1 (C94) */
    int no_universal_names{}; /* C89, GNU's too: \u and \U name no character */
    int dump_defines{};       /* -dD: #define/#undef in the -E text */
    const char *const
        *dd_order{}; /* -dD: clang's order of its predefined macros */
    int ndd_order{};
    int comments{}; /* -C: comments in the -E text (not in directives or macro arguments) */
    int listing_fd{-1}; /* takes -H's lines; -1: errfd does */
    int missing_taken{}; /* -MG: a header that is not there is a dependency, no error */
    int show_includes{}; /* -H: each file entered, dots for its depth, to errfd */
    int show_skipped_includes{}; /* ... and the files a guard or #pragma once skips */
    int deps{}; /* -M/-MD: files skipped by guard or #pragma once are dependencies too */
    int markers{}; /* -E without -P: GNU line markers (# N "file" flags), 2 with -undef */
    unsigned predef_cmdl{},
        predef_incl{}; /* ... and its -imacros/-include part */
    unsigned
        predef_precompiled{}; /* where the #includes that stand for a precompiled header end; 0: none */
    int imacros{};
    /* predef has -imacros (#__include_macros): no header cache */ /* markers: where predef's command-line part (-D/-U) starts */
};

// NOLINTNEXTLINE(cppcoreguidelines-use-enum-class): bits of one field
enum CxxDialect : unsigned {
    CxxDialectGnu = 1,
    CxxDialectMicrosoft = 2,
    CxxDialectChar8 = 4,   /* -fchar8_t */
    CxxDialectNoChar8 = 8, /* -fno-char8_t */
    CxxDialectNoExceptions = 16,
    CxxDialectNoRtti = 32,
};

/* C++'s char8_t: from C++20 on unless an option says */
inline bool char8_type(const pp::Opts *o)
{
    if (o->cxx_dialect & (pp::CxxDialectChar8 | pp::CxxDialectNoChar8))
        return (o->cxx_dialect & pp::CxxDialectChar8) != 0;
    return o->cxx >= 20 && o->cxx < 98;
}

/* digit separators (1'000): C23 and C++14 on (98 is C++98) */
inline bool digit_separators(const pp::Opts *o)
{
    return o->c23 || (o->cxx >= 14 && o->cxx < 98);
}

/* what an identifier has in the dialect of `o` */
inline lex::IdentifierCharacters identifier_characters(const pp::Opts *o)
{
    return {.mathematical = o->c23 || o->cxx != 0,
            .universal_names = !o->no_universal_names};
}

enum {
    PpLinuxAarch64,
    PpDarwin,
    PpLinuxX8664,
    PpWin64,
    PpWasm32,
    PpWasm64,
    PpWinArm64
};
/* WebAssembly, either width (wasm32 is ILP32, wasm64 LP64; doc/PLAN-wasm.md) */
constexpr bool target_is_wasm(int target)
{
    return target == PpWasm32 || target == PpWasm64;
}
/* the x86-64 CPU, any OS: x86-64 Linux, or Windows x64 through MinGW-w64
   (PP_WIN64: x86_64-w64-mingw32, LLP64; PLAN-win64.md) */
constexpr bool target_is_x86_64(int target)
{
    return target == PpLinuxX8664 || target == PpWin64;
}
/* the arm64 CPU, any OS */
constexpr bool target_is_arm64(int target)
{
    return target == PpLinuxAarch64 || target == PpDarwin ||
           target == PpWinArm64;
}
/* Windows, either CPU: LLP64, COFF, 16-bit wchar_t (PP_WIN_ARM64:
   aarch64-pc-windows-msvc alone; doc/PLAN-win-arm64.md) */
constexpr bool target_is_windows(int target)
{
    return target == PpWin64 || target == PpWinArm64;
}

/* clang's answer to __has_builtin(name) in C for the target, by the table;
   without GNU's extensions (`gnu`) its library functions are not had */
enum class BuiltinAnswer : uint8_t { Unknown, NotHad, Had };
BuiltinAnswer reference_builtin(std::string_view name, int target, bool gnu);

/* set by the front end (a constructor): __has_builtin is 1 for a name it implements */
extern int (*builtin_known)(const char *name);

struct Context;

/* NULL if the main file cannot be read or has a fatal error (reported) */
pp::Context *pp_open(const pp::Opts *o);
/* A main file that is not there yet (-fcxx-prefix=): open with main_src ""
   and main_len 0, read to the end (what <built-in> and -include say), then
   main_enter */
struct LaterMain {
    const char *path;
    const char *text; /* the file's bytes (standard input), or NULL */
    size_t text_length;
    const char *definitions; /* lines of #define and #undef, run first */
    size_t definitions_length;
    const pp::Opts
        *search; /* the search path from here on, or NULL: the same */
};
bool main_enter(pp::Context *p, const pp::LaterMain &main);
/*
 * Files read before the main file that the unit may not include (vbuild's,
 * HeaderBoundary::watch).  prefix_track, before the first of them:
 * what each reads, defines and includes is recorded.
 */
void prefix_track(Context *p);
/* what the front end has in effect at the #include that is run now.  The
   preprocessor adds its own (macros pushed, #pragma diagnostic, whether the
   file is a system header) */
struct PrefixWithin {
    uint64_t in_effect = 0; /* equal numbers: the same */
    uint32_t tokens = 0;    /* made so far */
    /* apart, as they are nothing to many files: */
    bool c_linkage = false;
    uint64_t visibility = 0;  /* #pragma GCC visibility */
    uint64_t diagnostics = 0; /* the preprocessor's: #pragma diagnostic */
    /* the preprocessor's: where the file was found, from which its
       #include_next goes on */
    int32_t search_directory = 0;
};
/* which of them the declarations of a file go by */
struct PrefixDeclares {
    bool linkage, visibility;
};
struct PrefixAround {
    PrefixWithin (*within)(void *context);
    /* ... of the tokens made since `tokens` */
    PrefixDeclares (*declares)(void *context, uint32_t tokens);
    void *context;
};
/* from prefix_track on */
void prefix_around_set(Context *p, const PrefixAround &around);
/* a file read so far ended with something else in effect than it began, other
   than by #pragma diagnostic, which the unit has where it reaches the file */
bool prefix_unbalanced(const Context *p);
/* before main_enter: what they did is hidden until the unit includes them */
void prefix_hide(Context *p);
bool prefix_hides(const Context *p);
/* the files read so far, as spelled: those prefix_hide hid too */
void prefix_file_names(const Context *p, common::vector<const char *> *names);
/* a #pragma push_macro, not undone, is in effect here, or there are more
   #pragma diagnostic than leave room for a unit's own */
bool pragmas_in_effect(const Context *p);
/* a typedef at `loc` is in a namespace or another scope: when its #ifndef's
   macro is the one another file declares it by, the name is not that one's */
void prefix_declared_in_scope(const Context *p, uint32_t loc);
/* the name of the file `loc` is in is made part of the unit (__FILE__).  A
   file read before the unit has the path the unit reaches it by only until
   then: prefix_path_misread, null when it is so of each */
void prefix_path_read(const Context *p, uint32_t loc);
const char *prefix_path_misread(const Context *p);
/* a diagnostic at `loc`, in a system header, goes by the #pragma diagnostic
   around the file: it hides the others whatever they say */
void prefix_diagnostics_read(const Context *p, uint32_t loc);
/* the first use of a hidden macro, "" if none */
const char *prefix_hidden_macro(Context *p);
/* a macro that a shown file read otherwise than a unit reading the shown
   files itself reads it, "" if none: defined then by a file that is not
   shown, or not defined then and defined by a file shown before it */
const char *prefix_macro_read_otherwise(Context *p);
/* a hidden file is shown, the unit having included it or a file that
   includes it: told once for each, in the order the unit reaches them.
   macros_changed: the unit has by now defined a macro of a name that the
   file's text has and no hidden file defines.  path_differs: the
   unit reaches it by another path than it was read by.  within_differs: ...
   with something else in effect that the file goes by (PrefixWithin).  It
   gives how many tokens the unit has made by then */
using PrefixShown = uint32_t (*)(void *context, const char *path,
                                 bool macros_changed, bool path_differs,
                                 bool within_differs);
/* a #pragma diagnostic of such a file is in effect from here on: the text after
   "diagnostic" */
using PrefixPragmaShown = void (*)(void *context, const char *text,
                                   size_t length, uint32_t loc);
void prefix_shown_set(Context *p, PrefixShown shown, PrefixPragmaShown pragma,
                      void *context);
/* which stretch between two #include lines `loc` is in, of a file that
   prefix_hide hid; UINT64_MAX: in none */
uint64_t prefix_section_at(const Context *p, uint32_t loc);
/* where the unit reaches a prefix_section_at: greater for what it reaches
   later, the tokens it has made by then in the upper half; UINT64_MAX when
   it has not */
uint64_t prefix_order(const Context *p, uint64_t section);
/* the path of the file `loc` is in when prefix_hide hid it (shown since or
   not), NULL when it did not */
const char *prefix_file_at(const Context *p, uint32_t loc);
unsigned counter_value(const Context *p);
/* the text so far expanded __DATE__, __TIME__, __TIMESTAMP__ or
   __BASE_FILE__: it is that of this compile, at this time, of this main
   file alone */
bool names_time_or_main(const Context *p);
/* after main_enter's search path is gone: the unit's own options again */
void options_restore(pp::Context *p, const pp::Opts *o);
void pp_close(pp::Context *p);
/* fatal errors (missing #include) longjmp here instead of exiting */
void fatal_jump_set(pp::Context *p, jmp_buf *jb);
/* one more of those files, read by another front end (C++'s): path is
   copied */
void dependency_note(pp::Context *p, const char *path, int system);
/* the dependencies' first file, the main one, is path */
void dependency_main_set(pp::Context *p, const char *path);
/* the distinct files read so far, as spelled (for -MD dependency files), added to names */
void file_names(const pp::Context *p, common::vector<const char *> *names,
                int nosys);
/* the next token; LEX_TOKEN_EOF at the end (and ever after) */
void token_next(pp::Context *p, pp::Ptok *t);
/*
 * Spellings of tokens pp made (#x, a##b, __LINE__) live in an arena that
 * pp_token_next reuses once expansion is back at file level.  A consumer that
 * still holds earlier tokens when it asks for the next one (lookahead)
 * brackets that pp_token_next with pp_temporary_hold(p, 1) ... (p, 0).
 */
void temporary_hold(pp::Context *p, int on);
/* #embed gives one token, PpTokenKindEmbedRun, instead of an integer literal
   a byte with commas between them; its bytes are kept as a made spelling is
   (temporary_hold) */
void embed_runs(pp::Context *p, bool on);
/* of a file of n bytes, the first being b[0], the i-th of those 2 n - 1
   tokens; loc: the directive's */
Ptok embed_token(const uint8_t *b, uint64_t i, uint32_t loc);
/* whether s is the spelling of one of them */
bool embed_spells(const char *s);
/*
 * -E: the whole TU as clang -E -P prints it (instead of pp_token_next), with the
 * header cache (VXX_NOHC=1: off).  *out stays valid until pp_close.
 * Returns the number of errors.
 */
int text_render(pp::Context *p, const char **out, size_t *len);
/* -dM: the defined macros, sorted, as clang prints them (malloc'ed) */
int macros_dump(pp::Context *p, char **out, size_t *len);
/* header cache counters (process-wide) */
void header_cache_statistics_format(char *buf, size_t n);
/* only with Opts::failed_unit_kept: all there is of the unit is its records */
bool open_failed(const pp::Context *p);
/* errors reported so far */
int error_count(const pp::Context *p);
/* where this unit's diagnostics go (diag/diag.h) */
diag::Engine *diagnostics(pp::Context *p);
/* the unit's end: the count of its diagnostics (diag::summary_print) or,
   with -verify, how they differ from what its comments expect */
void diagnostics_finish(pp::Context *p);
const diag::Engine *diagnostics(const pp::Context *p);

/* bytes that no pp_close() gives back: the process's, and of the lexer this
   thread's.  May grow with the files that were read, never with the units */
size_t memory_kept();

/* is loc in a system header */
int location_is_in_system_header(const pp::Context *p, uint32_t loc);
/* whether both are in one file, included once */
bool locations_share_file(const pp::Context *p, uint32_t a, uint32_t b);
/* is loc in the main file (not a header, not <built-in>) */
int location_is_in_main_file(const pp::Context *p, uint32_t loc);
/* ... of a precompiled header (Opts::predef_precompiled) */
bool location_is_precompiled(const pp::Context *p, uint32_t loc);
/* where the file loc is in was included, 0 if it was not */
uint32_t location_included_from(const pp::Context *p, uint32_t loc);
/* the line table of every file entered, made now: what a location's line
   and column are read from, before the lexer gives the files' bytes back
   (lex::cache_contents_release) */
void line_tables_complete(const pp::Context *p);
/* presumed file name (as spelled: -fmacro-prefix-map is for __FILE__ alone),
   line and column of a location; 0 if it has none */
int location_describe(const pp::Context *p, uint32_t loc, const char **name,
                      uint32_t *namelen, uint32_t *line, uint32_t *col);
/*
 * For a front end with a source map of its own (C++): its messages rendered
 * by the diagnostics engine.  source_add registers a copy of text as a source
 * file and returns its location base (a location in it: base + offset);
 * source_line_mark is a #line there: from offset, physical line physical_line
 * (from 1) is line, the file named name (null: unchanged).
 */
uint32_t source_add(pp::Context *p, const char *name, const char *text,
                    size_t size);
void source_line_mark(pp::Context *p, uint32_t base, uint32_t offset,
                      uint32_t physical_line, uint32_t line, const char *name);
/* clang's location of the end of the main file: its last newline, or its end without one */
uint32_t main_file_end(const pp::Context *p);
uint32_t include_point_find(const pp::Context *p, uint32_t loc);
/* -fspell-checking-limit= as given (0: default, -1: none, -2: off) */
int option_spell_limit(const pp::Context *p);
/* -ferror-limit= as given (0: default, -1: none) */
int option_error_limit(const pp::Context *p);
/* the end of the token at loc (an identifier, number or punctuator; loc + 1 if unknown) */
uint32_t token_end_find(const pp::Context *p, uint32_t loc);
int location_char(const pp::Context *p, uint32_t loc);
int location_spells(const pp::Context *p, uint32_t loc, const char *s,
                    uint32_t n);
/* the macro (interned id) is defined now */
int macro_id_is_defined(pp::Context *p, uint32_t id);
void token_invalid_report(pp::Context *p, const char *s, uint32_t len,
                          uint32_t loc);
/* the source text from loc b to loc e (one file), NULL if unknown */
const char *source_text(const pp::Context *p, uint32_t b, uint32_t e,
                        size_t *len);

/*
 * Top-level regions (headers included from the main file, cached or being
 * recorded), for the front end's declaration cache.  Positions count the
 * tokens pp_token_next has delivered.  A region's start comes before its first
 * token, its end after its last; e identifies the cached entry (the same
 * pointer means the same tokens), NULL for a region that was not stored.
 */
struct Topev {
    const void *e;
    uint64_t pos;
    uint32_t base;    /* location base of the region */
    unsigned ctr;     /* __COUNTER__ at its start */
    uint8_t end, hit; /* hit: replayed (can be skipped) */
};
/* this TU's events so far; NULL once there were too many */
const pp::Topev *top_events(const pp::Context *p, uint32_t *n);
/* tokens delivered so far; tokens pp_top_region_skip dropped */
uint64_t token_count(const pp::Context *p);
uint64_t skipped_token_count(const pp::Context *p);
/*
 * Drop the rest of the replayed region that the last event started, whose
 * first token was the last one delivered: as if it had been delivered and
 * the delivered count stood at its start.  0 if that is not the case.
 */
int top_region_skip(pp::Context *p);

/*
 * Lazy bodies straight from the header cache.  When the token pp_token_next just
 * delivered is a '{' replayed from a cached entry, and its matching '}' is in
 * the same entry's own tokens (no child entry in between), pp_lazy_body_skip moves
 * past the '}' as if the tokens had been delivered and fills z; pp_lazy_body_token_get
 * then hands out '{' .. '}' again, later in the same TU (z is a cursor).
 * The entry is immutable and lives as long as the process.
 */
struct Lazy {
    const void *e;
    uint32_t open, close; /* own-token indices of '{' and '}' */
    uint32_t base;        /* location base of the replay */
    unsigned cbase;       /* __COUNTER__ at the entry's start */
    uint32_t ci;          /* the entry's first __COUNTER__ record after '{' */
    uint32_t k;           /* cursor: next token (pp_lazy_body_token_get) */
    uint32_t rloc;        /* the '}': location and flags */
    uint8_t rflags;
};
int lazy_body_skip(pp::Context *p, const pp::Ptok *lbrace, pp::Lazy *z);
void lazy_body_token_get(pp::Context *p, pp::Lazy *z, pp::Ptok *t);

/* the token's spelling without splices; buf must hold t->len bytes */
const char *token_spell(const pp::Ptok *t, char *buf, size_t *len);

/* VXX_TIME counters (include.cpp): include lookups, guard skips */
extern std::atomic<unsigned long> include_lookup_count,
    include_guard_skip_count;

} // namespace pp
#endif
