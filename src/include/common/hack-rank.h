/* HACK: the place a symbol or a string has in the output, when the numbers are
   as threads made them: the order one walk from the roots meets them in */
#pragma once
#include <stdint.h>
extern "C++" {
extern uint32_t *hack_symbol_ranks, *hack_string_ranks;
extern uint32_t *hack_symbols_placed;
extern uint32_t hack_symbols_ranked, hack_strings_ranked;
/* the symbol of that rank */
inline uint32_t hack_symbol_at(uint32_t place) { return place < hack_symbols_ranked ? hack_symbols_placed[place] : place; }
inline uint32_t hack_rank_symbol(uint32_t s) { return s < hack_symbols_ranked ? hack_symbol_ranks[s] : s; }
inline uint32_t hack_rank_string(uint32_t i) { return i < hack_strings_ranked ? hack_string_ranks[i] : i; }
inline uint64_t hack_rank_key(uint64_t key)
{
    if (key >> 62 == 1)
        return (uint64_t{1} << 62) | hack_rank_string(static_cast<uint32_t>(key));
    if (!(key >> 33))
        return uint64_t{hack_rank_symbol(static_cast<uint32_t>(key >> 1))} << 1 | (key & 1);
    return key;
}
}
