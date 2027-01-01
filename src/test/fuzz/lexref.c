/*
 * The reference lexer for fuzz-lex: lex.c built with VLEX_SCALAR, so every
 * token goes through its scalar handler and the NEON window path (masks,
 * branch-free token loop) is never taken.  Public symbols get a _ref suffix
 * so it links next to the real lex.c.
 */
#define VLEX_SCALAR 1
#define tokenize vlex_ref
#define file_get vlex_get_ref
#define file_from_text vlex_from_text_ref
#define file_get_hook vlex_get_hook_ref
#define cache_flush vlex_cache_flush_ref
#define vcache_epoch vcache_epoch_ref
#define cache_epoch_advance vlex_cache_epoch_advance_ref
#define file_trigraphs_replace vlex_trigraphs_ref
#define file_digit_separators_join vlex_digitsep_ref
#define file_c89_convert vlex_c89_ref
#define file_without_digraphs vlex_nodigraphs_ref
#define file_dollars_split vlex_dollars_ref
#define file_load_uncached vlex_load_uncached_ref
#define identifiers_not_interned vlex_no_intern_ref
#define file_prefetch vlex_prefetch_ref
#define file_prefetch_set vlex_prefetch_set_ref
#define scratch_size vlex_scratch_size_ref
#define simd_select vlex_simd_select_ref
#define token_spell vlex_spell_ref
#define token_name vtok_name_ref
#define universal_character_name vlex_universal_character_name_ref
#define identifier_escape_length vlex_identifier_escape_length_ref
#define file_identifier_characters vlex_identifier_characters_ref
#define dialect_characters vlex_dialect_characters_ref
#define cache_contents_release vlex_contents_release_ref
#define contents_given_back vlex_contents_given_back_ref
#define memory_kept vlex_memory_kept_ref
#define file_load_abandon vlex_file_load_abandon_ref
#define file_bytes_restore vlex_bytes_restore_ref
#define file_tokens_restore vlex_tokens_restore_ref
#include "../../frontend/lex/lex.cpp"
