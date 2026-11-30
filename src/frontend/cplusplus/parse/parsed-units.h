/*
 * parsed-units.h: a header's top-level declarations parsed once and
 * replayed in later translation units (doc/PLAN-header-units.md, parsed
 * leaves; with -fcxx-header-units).
 *
 * A parsed chunk is one top-level declaration whose tokens all lie in one
 * header unit's own text (preprocessor/header-units.h), parsed at the
 * translation unit's top level with the parser at rest, without a
 * diagnostic.  It holds what the declaration left: its nodes and child
 * lists (node and token indices relative to where it started), what it
 * added to the parser's pending children, `split_tokens` and
 * `template_names_as_types`, the tokens it named (`name_token`), and every
 * call the parse made to declared_names, in order, with its arguments and
 * answers: a names_log.  Scopes in the log are the scope a call before
 * returned (value numbers), or the global namespace; names are the unit's
 * spellings.
 *
 * Replay, where the next token starts a chunk of the unit being replayed:
 * the tokens are made as without it (the preprocessor replays the unit),
 * the log's calls are made again in order and every answer compared with
 * the recorded one (the names the parse depended on: a lookup that finds
 * another kind now means the parse could differ); on a difference the
 * declarations are rolled back and the declaration is parsed.  Then the
 * nodes are appended, relocated by the node and token offsets.
 */
#ifndef VCC_CPLUSPLUS_PARSED_UNITS_H
#define VCC_CPLUSPLUS_PARSED_UNITS_H

#include "frontend/cplusplus/parse.h"

namespace cplusplus
{

enum class names_op : uint8_t {
    enter_namespace,
    enter,
    reenter,
    leave,
    current,
    declare,
    declare_in,
    declare_template_parameter,
    declaring_scope,
    declares_here,
    declared_as_member_template,
    declared_as_member_variable_template,
    declared_only_as_member_type_template,
    assume_member_template,
    encloses_current,
    nearest_namespace_or_block,
    within_template,
    within_class_template_member,
    kind_of,
    add_base,
    set_dependent_base,
    has_dependent_base,
    snapshot,
    set_complete,
    define_class,
    declare_namespace_alias,
    use_namespace,
    lookup_unqualified,
    lookup_elaborated,
    lookup_unqualified_nested,
    lookup_qualified_nested,
    lookup_qualified,
    journal_mark,
    rollback,
    push_template_parameters,
    pop_template_parameters,
};

/* one call: scopes a, b as references (0: the global namespace or none,
   k + 1: the k-th scope a call returned), name as the chunk's (0: none,
   k + 1: spellings[k]) */
struct names_entry {
    names_op op;
    uint8_t small = 0; /* a kind, or a bool argument */
    uint8_t flag = 0;  /* a second bool argument */
    uint8_t outs = 0;  /* bit 0: an out scope was asked, bit 1: dependent */
    uint8_t out_dependent = 0;
    uint32_t name = 0;
    uint32_t a = 0, b = 0;
    uint32_t result = 0;  /* a bool or kind answer */
    uint32_t journal = 0; /* journal_mark, rollback: relative to the start */
    /* declared_names::complete_contexts when the call was made: the parser
       sets it itself, and lookups read it ([class.mem]/6) */
    uint32_t complete_contexts = 0;
};

struct chunk_string {
    uint32_t offset, length;
};

struct names_log {
    preprocessor *pp = nullptr;
    owned_array<names_entry> entries;
    /* while recording: a scope's value number plus one */
    owned_array<uint32_t> value_of;
    uint32_t values = 0;
    size_t journal_at_start = 0;
    bool valid = true;
    /* the names, by spelling: the translation unit's identifier plus one
       to the chunk's name plus one */
    owned_array<uint32_t> local_of;
    owned_buffer strings;
    owned_array<chunk_string> spellings;
    /* token_stream::name_token while recording: (token, name) */
    owned_array<uint32_t> named_tokens;

    uint32_t name_ref(uint32_t name);
    uint32_t scope_ref(scope_index s);
    void produce(scope_index s);
};

struct parsed_chunk {
    /* the positions of the declaration's first and last tokens among its
       header unit's tokens (exact: the declarations one macro expansion
       makes share a source location, SK_MAKE_BITFIELD_OPS's operators),
       and how many tokens it has */
    uint32_t start_offset = 0, last_offset = 0, token_count = 0;
    owned_array<syntax_node> nodes;
    owned_array<syntax_child> children;
    owned_array<syntax_child> pending;
    owned_array<uint32_t> splits, template_names;
    owned_array<names_entry> log;
    uint32_t values = 0;
    owned_buffer strings;
    owned_array<chunk_string> spellings;
    owned_array<uint32_t> named_tokens; /* pairs: token, name */
    parsed_chunk *next = nullptr;       /* the unit's list (header-units.h) */
};

/* the chunks of a unit, kept with it in the process-wide registry
   (preprocessor/header-units.cpp): made, added once complete, and the
   ones that start at an offset of the unit's file */
/* a header unit token's cached conversion (preprocessor/header-units.cpp):
   appended to the stream if there is one; kept while the unit is
   recorded */
parsed_chunk &unit_chunk_make();
/* counters for cplusplus_header_unit_stats: 0 recorded, 1 replayed, 2 a
   replay's names answered otherwise, 3 not a chunk */
void unit_chunk_count(unsigned what, uint64_t tokens);
void unit_chunk_add(header_unit *unit, parsed_chunk *chunk);
void unit_chunks_at(header_unit *unit, uint32_t offset,
                    owned_array<parsed_chunk *> &out);

} // namespace cplusplus

#endif
