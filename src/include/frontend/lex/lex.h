#ifndef VCC_LEX_H
#define VCC_LEX_H
/*
 * vcc lexer: C (gnu11) preprocessing tokens.
 *
 * A file is lexed once per build into an immutable token array; the
 * preprocessor then only walks arrays.  The lexer works in two passes over
 * the (mmap'ed, read-only) source:
 *
 *   1. NEON classification: every 64-byte block yields three 64-bit masks
 *      (identifier chars, whitespace incl. newline, newline).
 *   2. a scalar token loop that finds the end of identifier and whitespace
 *      runs with ctz on those masks, and scans comments and literals with
 *      16-byte NEON searches.  Only line splices ("\\\n") and non-ASCII take
 *      a slow path.
 *
 * Tokens are 16 bytes.  Identifiers are interned (intern.h) while lexing, so
 * the preprocessor compares identifiers by id.
 */
#include <stdbool.h>
#include <atomic>
#include <stddef.h>
#include <stdint.h>

namespace lex
{

inline constexpr int LexTokenEof = 0, LexTokenIdentifier = 1,
                     LexTokenNumber = 2, LexTokenCharacter = 3,
                     LexTokenWideCharacter = 4, LexTokenUtf8Character = 5,
                     LexTokenUtf16Character = 6, LexTokenUtf32Character = 7,
                     LexTokenString = 8, LexTokenWideString = 9,
                     LexTokenUtf8String = 10, LexTokenUtf16String = 11,
                     LexTokenUtf32String = 12, LexTokenUnknown = 13,
                     /* punctuators */
    LexTokenLeftSquare = 14, LexTokenRightSquare = 15, LexTokenLeftParen = 16,
                     LexTokenRightParen = 17, LexTokenLeftBrace = 18,
                     LexTokenRightBrace = 19, LexTokenPeriod = 20,
                     LexTokenEllipsis = 21, LexTokenAmpersand = 22,
                     LexTokenAmpersandAmpersand = 23,
                     LexTokenAmpersandEqual = 24, LexTokenStar = 25,
                     LexTokenStarEqual = 26, LexTokenPlus = 27,
                     LexTokenPlusPlus = 28, LexTokenPlusEqual = 29,
                     LexTokenMinus = 30, LexTokenArrow = 31,
                     LexTokenMinusMinus = 32, LexTokenMinusEqual = 33,
                     LexTokenTilde = 34, LexTokenExclamation = 35,
                     LexTokenExclamationEqual = 36, LexTokenSlash = 37,
                     LexTokenSlashEqual = 38, LexTokenPercent = 39,
                     LexTokenPercentEqual = 40, LexTokenLess = 41,
                     LexTokenLessLess = 42, LexTokenLessEqual = 43,
                     LexTokenLessLessEqual = 44, LexTokenGreater = 45,
                     LexTokenGreaterGreater = 46, LexTokenGreaterEqual = 47,
                     LexTokenGreaterGreaterEqual = 48, LexTokenCaret = 49,
                     LexTokenCaretEqual = 50, LexTokenPipe = 51,
                     LexTokenPipePipe = 52, LexTokenPipeEqual = 53,
                     LexTokenQuestion = 54, LexTokenColon = 55,
                     LexTokenColonColon = 56, LexTokenSemicolon = 57,
                     LexTokenEqual = 58, LexTokenEqualEqual = 59,
                     LexTokenComma = 60, LexTokenHash = 61,
                     LexTokenHashHash = 62, LexTokenKindCount = 63;

inline constexpr int LexTokenFlagLineStart =
                         1, /* first token on a (physical, unspliced) line */
    LexTokenFlagSpaceBefore = 2, /* preceded by whitespace or a comment */
    LexTokenFlagSpliced = 4, /* contains a line splice: use lex_token_spell() */
    LexTokenFlagRawString = 8, /* raw string literal */
    /* never a macro's name: the lexer sets it on none, the preprocessor on
       the tokens of text that is preprocessed already (module_text_enter);
       PpTokenFlagNoExpand's bit */
    LexTokenFlagNoExpand = 16;

/* <, <=, >, >=, == or != */
inline bool token_is_comparison(int op)
{
    return op == lex::LexTokenLess || op == lex::LexTokenLessEqual ||
           op == lex::LexTokenGreater || op == lex::LexTokenGreaterEqual ||
           op == lex::LexTokenEqualEqual || op == lex::LexTokenExclamationEqual;
}

/* what the characters of an identifier are, where the dialects differ */
struct IdentifierCharacters {
    /* U+2202, U+2207 and U+221E: C++'s and C23's, clang's extension */
    bool mathematical;
    /* \u and \U: not C89's */
    bool universal_names;
};

struct Token {
    uint32_t off; /* byte offset in the file */
    uint32_t len; /* raw length in the file (splices included) */
    uint32_t id;  /* interned id (LEX_TOKEN_IDENTIFIER), else 0 */
    uint8_t kind;
    uint8_t flags;
    uint16_t _pad;
};

struct File {
    const char *path;
    const char *src; /* readable to at least src[size + 128], zero padded */
    uint32_t size;
    uint32_t ntok;         /* tokens, excluding the final LEX_TOKEN_EOF */
    const lex::Token *tok; /* ntok + 1 entries */
    void *
        pp; /* preprocessor's per-file data (frontend/pp/file.cpp), set once with __atomic */
    char *
        fixdep; /* utils/fixdep.cpp's CONFIG_ names in src, set once with __atomic */
    uint64_t dev,
        ino; /* the file's identity (0, 0: unknown): #pragma once, as clang */
    /* which of these it has, where a dialect lexes it otherwise */
    IdentifierCharacters dialect_characters;
    /* when the file was last modified as it was read, in nanoseconds (0:
       unknown), by which bytes read again are known to be the same */
    uint64_t modified;
    /* its bytes were given back and the file is no longer what was read:
       src is blanks, with the line ends where the caller knows them
       (file_bytes_need) */
    bool text_lost;
};

/* clang's name for a token kind (as in -dump-raw-tokens) */
const char *token_name(int kind);

/*
 * Lex src[0..size) into out (room for size + 2 tokens).  src must be
 * readable and zero up to src[size + 128].  scratch must hold
 * lex_scratch_size(size) bytes.  Returns the number of tokens, the final
 * LEX_TOKEN_EOF not counted.
 */
size_t scratch_size(size_t size);
/* the widest vectors the lexer uses of those the CPU has: Widest, unless a
   test compares them (vtest host-dispatch).  Not beside a running lexer. */
enum class HostSimd : uint8_t { Scalar, Avx2, Widest };
void simd_select(HostSimd widest);
extern thread_local int
    identifiers_not_interned; /* this thread: no interning (ids 0) */
uint32_t tokenize(const char *src, size_t n, lex::Token *out, void *scratch);
/* this thread: what the last text tokenized has (File::dialect_characters) */
extern thread_local IdentifierCharacters dialect_characters;

/* [lex.charset]: the universal-character-name at `s`, the named and the
   delimited ones too (P2071R2, P2290R3): its length, 0 when there is none,
   and its character, UINT32_MAX when it names none */
struct UniversalCharacterName {
    size_t length = 0;
    uint32_t code_point = UINT32_MAX;
};
UniversalCharacterName universal_character_name(const char *s, size_t n);
/* the length of the one at `s` that an identifier has, its `first` character
   or a later one; else 0 */
size_t identifier_escape_length(const char *s, size_t n, bool first,
                                IdentifierCharacters allowed);

/* cleaned spelling (splices removed) into buf; returns its length */
size_t token_spell(const char *src, const lex::Token *t, char *buf);

/*
 * Token cache: lex the file at path once per process; NULL if it cannot be
 * read (that is cached too).  Thread safe; concurrent callers for the same
 * path wait for the first.  The result is immutable and lives forever.
 * path must be readable to path[pathlen + 7] (it is hashed by words), here
 * and in lex_file_prefetch().
 */
const lex::File *file_get(const char *path, size_t pathlen);
/* text (copied) lexed into a new uncached file named path, which must live
   as long as the file */
const lex::File *file_from_text(const char *path, const char *text,
                                size_t size);
/* f with trigraphs replaced (C phase 1), lexed into a new uncached file;
 * f itself when it has none */
const lex::File *file_trigraphs_replace(const lex::File *f, bool raw_strings);
/* C23, C++14: f with tokens that take digit separators (1'000) into their pp-numbers */
const lex::File *file_digit_separators_join(const lex::File *f,
                                            IdentifierCharacters allowed);
const lex::File *file_c89_convert(const lex::File *f);
const lex::File *file_without_digraphs(const lex::File *f);
/* f with the identifiers of a dialect that has the characters `allowed`; f
   itself when it has none where that differs.  (Before file_dollars_split,
   after what lexes the text again) */
const lex::File *file_identifier_characters(const lex::File *f,
                                            IdentifierCharacters allowed,
                                            bool digraphs);
/* assembler-with-cpp: f with '$' a token of its own, no identifier character;
 * f itself when it has none in a name or number */
const lex::File *file_dollars_split(const lex::File *f);
void cache_flush(); /* only with no lookups in flight */
/* What the cache holds of every file, its bytes and its tokens, given back
   to the system; the records of the files stay.  For a process that reads
   no file again (its one translation unit is preprocessed): a File's src
   and tok then read as zeroes until file_bytes_need and file_tokens_restore
   make them again, and so do a macro's body and parameter list
   (frontend/pp), which nothing restores. */
void cache_contents_release();
/* after a job that ended by a jump: a file it was reading can be read by
   another job (which would wait for it) */
void file_load_abandon();
extern std::atomic<bool> contents_given_back;
/* bytes that lasting files and their tokens take in this thread's memory */
size_t memory_kept();
/* f's tokens, lexed again (on any thread) when they were given back; the
   caller lets no other thread read f->tok meanwhile */
void file_tokens_restore(const lex::File *f);
/* f's bytes, read again from its path when they were given back: for
   text to show, never for a value (a line number, a column), which must
   not depend on what the file is by then.  False when the file is not the
   one that was read (gone, another size or time): src is then f->size
   blanks and f->text_lost is set. */
bool file_bytes_restore(const lex::File *f, const uint32_t *line_ends,
                        uint32_t line_end_count);
/* before f->src is read where the cache's contents may have been given
   back: after the translation unit is preprocessed.  line_ends: where the
   lines of f end, for the blank lines of a file that is lost; only the
   call that finds it lost places them, so what shows text asks with them
   first (pp::file_text_need, by which a diagnostic gets its file before it
   quotes or colours a line; the line table's own scan needs none: the
   tables are made before the bytes go). */
inline bool file_bytes_need(const lex::File *f,
                            const uint32_t *line_ends = nullptr,
                            uint32_t line_end_count = 0)
{
    if (contents_given_back.load(std::memory_order_relaxed)) [[unlikely]]
        return file_bytes_restore(f, line_ends, line_end_count);
    return true;
}
/* The cache epoch: an answer of an older epoch is checked against the file system once before it is used again. */
uint32_t vcache_epoch();
/* A new epoch: files may have changed since the last one (a build ran a generator).  Any time, lookups in flight or not.
   C's header cache (pp/header-cache-key.cpp) does not ask the epoch: a header that has not changed is replayed with what
   it included before, changed or not.  A C++ compile does not use that cache (its -E does). */
void cache_epoch_advance();
/*
 * Read-ahead hint: path will probably be needed.  I/O threads open and read
 * it, so that lex_file_get() only lexes.  Never required for correctness.
 */
void file_prefetch(const char *path, size_t pathlen);
/* off: file_prefetch does nothing, and starts no thread (a process that
   forks: a thread is not in the child); on again, as at first */
void file_prefetch_set(bool on);
/*
 * Fuzzing and tests: when set, lex_file_get() asks only this (no cache, no file
 * system).  The files it returns must stay valid while a pp uses them.
 */
extern const lex::File *(*file_get_hook)(const char *path, size_t pathlen);
int file_load_uncached(const char *path, lex::File *f); /* benchmarking only */

} // namespace lex
#endif
