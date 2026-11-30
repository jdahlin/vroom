/*
 * header-units.h: a header file's preprocessing recorded once and replayed
 * in later translation units of the process (doc/PLAN-header-units.md HU1;
 * -fcxx-header-units).  Internal to the preprocessor: header-units.cpp has
 * the recording, the cache and the replay; the hooks are in
 * include-directive.cpp, preprocessing-file.cpp, macro-replacement.cpp,
 * rescanning.cpp, if-section.cpp and the pragma files.
 *
 * A unit is what one inclusion of a header contributed at its own depth:
 * the phase-4 tokens it produced (its own text, macros replaced), the
 * #define, #undef and #include directives it executed, its #pragma once and
 * GCC system_header, its include guard, and its inputs: the macros its text
 * read that were defined before it was entered (by definition), the names
 * it read while they were not macros, __FILE__ and __INCLUDE_LEVEL__ by
 * value.  Equal inputs (and options, file and contents) give the same
 * tokens; nested headers are not part of it: their #include is replayed as
 * an #include, so each is entered, skipped or replayed as the translation
 * unit's state says.
 *
 * Locations are stored as (file, offset): the unit's own file, or another
 * file a token came from (a macro defined in another header, the
 * predefines); replay maps each to that file's place in the translation
 * unit, found by device and inode (or name, for the predefines) when the
 * token is replayed.  Identifiers are stored by spelling, in the order the
 * recording looked them up, and looked up again in that order at the same
 * points, so a replayed translation unit numbers its identifiers as
 * preprocessing the file would.
 *
 * Anything a replay could not reproduce makes the inclusion not a unit, and
 * it is preprocessed as before: a diagnostic issued (even one ignored), a
 * pragma other than once and GCC system_header, _Pragma, #line or a line
 * marker, #error, #warning, #ident, #embed, __has_include, __COUNTER__,
 * __BASE_FILE__, __TIMESTAMP__, a token from a scratch file (pasted or
 * stringized), a macro invocation that reads past the end of the file.
 */
#ifndef VCC_CPLUSPLUS_HEADER_UNITS_H
#define VCC_CPLUSPLUS_HEADER_UNITS_H

#include "frontend/cplusplus/cplusplus.h"

namespace cplusplus
{

struct unit_string {
    uint32_t offset = 0, length = 0;
};

/* a file the unit's locations are in */
struct unit_file {
    unit_string name;
    uint64_t device = 0, inode = 0;
    uint32_t size = 0;
    uint64_t hash = 0; /* of the text, for files not identified by inode */
    bool own = false;
    bool identified = false;
    bool scratch = false; /* made by a scratch event of the unit */
};

constexpr uint16_t unit_no_file = 0xffff;

/* a token: location and expansion are offsets in file and expansion_file;
   an identifier's number is the unit's (plus one) */
struct unit_token {
    preprocessing_token token;
    uint16_t file = 0, expansion_file = unit_no_file;
    /* read from the file, not made by a macro (next()'s rule for a macro
       replaced by nothing before it) */
    bool from_file = false;
};

enum class unit_event_kind : uint8_t {
    define,
    undef,
    include,
    system_header,
    once,
    scratch, /* index: the scratch text in scratches[] (its file in file) */
    push_macro,
    pop_macro,
    pragma,  /* index: pragmas[]: executed again */
    pending, /* index: bit 0 start of line, bit 1 white space: the pending
                flags the unit's own text set (a macro replaced by nothing,
                _Pragma), for a nested header that comes before a token */
};

/* another #pragma or _Pragma: its tokens (elements[first, first+count)),
   where it was and its end, executed again by replay */
struct unit_pragma {
    uint32_t first = 0, count = 0;
    uint16_t at_file = 0, end_file = 0;
    uint32_t at_offset = 0, end_offset = 0;
};

struct unit_event {
    /* before the token of this index, after the events before it */
    uint32_t at = 0;
    unit_event_kind kind = unit_event_kind::define;
    uint32_t index = 0; /* macros[], an identifier, includes[] */
};

/* a piece of scratch space phase 4 made (a pasted or stringized token,
   _Pragma's text), and the unit's file that stands for it */
struct unit_scratch {
    unit_string text;
    uint16_t file = 0;
};

struct unit_macro {
    macro_definition definition; /* name an identifier of the unit;
                                    location an offset in file; elements
                                    and parameters index the unit's */
    uint16_t file = 0;
};

struct unit_element {
    unit_token token;
    int32_t parameter = -1;
};

/* an #include as written (the header-name without its delimiters): a
   quoted name is looked for next to the including file, whose name may
   differ in another translation unit, so the search is done again */
struct unit_include {
    unit_string header;
    bool angled = false;
    directive_kind kind = directive_kind::include;
    uint16_t at_file = 0;
    uint32_t at_offset = 0;
    /* the first token read after it was the file's, at a line's start */
    bool next_neutral = false;
};

enum class unit_input_kind : uint8_t { defined, undefined, file, level };

struct unit_input {
    uint32_t name = 0; /* the unit's identifier */
    unit_input_kind kind = unit_input_kind::undefined;
    uint64_t value = 0; /* definition hash, name hash, depth */
};

/* when the recording first looked an identifier up: replay looks it up at
   the same point */
struct unit_identifier {
    unit_string spelling;
    uint32_t first_token = 0, first_event = 0;
};

struct header_unit {
    /* the key */
    uint64_t device = 0, inode = 0, size = 0, mtime = 0, options = 0;
    /* the leading search directories the unit's lookups depended on, and
       their hash (frontend/pp's header cache does the same: a -I added at
       the end does not split the cache) */
    uint32_t search_depth = 0;
    uint64_t search_hash = 0;
    bool ready = false;

    owned_buffer strings;
    owned_array<unit_identifier> identifiers;
    owned_array<unit_file> files;
    owned_array<unit_token> tokens;
    owned_array<unit_event> events;
    owned_array<unit_macro> macros;
    owned_array<unit_element> elements;
    owned_array<uint32_t> parameters;
    owned_array<unit_include> includes;
    owned_array<unit_scratch> scratches;
    owned_array<unit_pragma> pragmas;
    owned_array<unit_input> inputs;
    /* identifiers read where a macro of that name would have been replaced
       or tested, while there was none: they must not be macros */
    owned_array<uint32_t> not_macros;
    bool guarded = false;
    uint32_t guard_name = 0;
    bool end_pending = false, end_start_of_line = false,
         end_white_space = false;
    /* the first token read was the file's, at a line's start; or a nested
       #include came before any token was read (a pending flag goes on to
       that header, as without the unit) */
    bool entry_neutral = false;

    /* while recording: the translation unit's identifier and file numbers
       to the unit's, plus one */
    owned_array<uint32_t> local_identifier;
    owned_array<uint16_t> local_file;
    owned_array<uint8_t> not_macro_seen;

    /* its parsed chunks (parse/parsed-units.h), added by any translation
       unit that parsed one of its top-level declarations; behind the
       registry's lock */
    /* phase 7's tokens of the unit's tokens, converted once: by unit token
       index, converted_ok[k] when tokens[k] has one (a string literal,
       concatenated with the next, and a conversion that diagnosed have
       none); a literal's value in converted_values (value_index - 1) */
    owned_array<token> converted;
    owned_array<uint8_t> converted_ok;
    owned_array<literal_value> converted_values;
    /* by start offset, 64 lists (parse/parsed-units.h: next), read without
       a lock as the tree is */
    struct parsed_chunk *chunk_lists[64] = {};
};

/* ---- the decision tree (doc/PLAN-header-units.md: precompiled headers
   as decision trees): per header file and options, a trie over the tests
   of the variants' inputs, in the order they were read.  A node tests one
   input, an edge is one value of it, a leaf is a variant whose every test
   lies on the path to it.  Variants of one header read the same inputs in
   the same order until a value parts them, so the tests they share are
   evaluated once. */
enum class unit_test_kind : uint8_t {
    search,    /* the search path's first `param` directories: their hash */
    macro,     /* a macro's definition and place, 0 when it is none */
    file,      /* __FILE__ here: the name's hash */
    level,     /* __INCLUDE_LEVEL__ here */
    not_macro, /* 1 if the name is a macro (the leaf needs 0) */
};

/* The tree is read without a lock by every translation unit's #include
   and written under the registry's lock: every list in it is a singly
   linked list that only grows at its head, an entry complete before it is
   published (a release store of the head, acquire loads by readers), and
   a node's test is set before its has_test flag. */
struct unit_tree_edge {
    uint64_t value;
    struct unit_tree_node *child;
    unit_tree_edge *next;
};

struct unit_leaf {
    header_unit *unit;
    unit_leaf *next;
};

struct unit_tree_node {
    uint8_t has_test = 0; /* atomic: the test below is set */
    unit_test_kind kind = unit_test_kind::macro;
    owned_buffer name; /* the macro's or name's spelling */
    uint32_t param = 0;
    unit_tree_edge *edges = nullptr;
    unit_leaf *leaves = nullptr;
    /* units whose next input is not this node's test (it never happens
       for variants of one file read alike, but is not assumed): tested in
       full */
    unit_leaf *partial = nullptr;
};

/* the tree of one header file under one options key */
struct unit_tree_root {
    uint64_t device, inode, size, mtime, options;
    unit_tree_node *node;
    unit_tree_root *next;
};

} // namespace cplusplus

#endif
