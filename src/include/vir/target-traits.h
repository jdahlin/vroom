/*
 * What the shared passes know of a target: facts and costs, by what they are and not by whose.  A pass
 * asks target_traits(f) and never which target it is (`vtest --check layering`), so a new target,
 * or a new answer for one, is a row here.
 */
#pragma once
#include <array>
#include <cstdint>
#include <utility>

#include "vir/vir.h"

namespace vir
{

/* integer and float registers */
using RegisterCounts = std::array<uint32_t, 2>;

struct TargetTraits {
    /* an access addresses base + index * (1, 2, 4 or 8) + a 32-bit offset */
    bool scaled_addresses = false;
    /* an access addresses a register and an index, or a register and an offset: not all three */
    bool offset_or_index = false;
    /* a 32-bit signed constant is an operand of every integer operation; else 12 bits, of some */
    bool wide_immediates = false;
    /* a value made in another block is read again from its register: keeping an integer costs less
       than making it */
    bool keeps_integers = false;
    /* a value known to be wide enough is its own extension (a 4-byte operation clears the rest) */
    bool narrow_results_are_wide = false;
    /* two doubles are joined and stored as fast as one by one */
    bool joins_doubles = false;
    /* a choice each round is no slower than the branch that is mostly not taken */
    bool chained_selects = false;
    /* a value that a loop carries and joins x to on a condition: the x is selected, or 0, not the value */
    bool selects_operands = false;
    /* (x > y) - (x < y) is shorter than a choice of 1, 0 and -1 */
    bool orders_by_difference = false;
    /* a bit of an integer turns a float's sign for less than a choice of the float and its negative */
    bool signs_by_bits = false;
    /* an integer may be made an address: it is no other thing than a pointer */
    bool pointers_are_integers = true;
    /* the sign of a NaN goes through a conversion of floats */
    bool keeps_nan_signs = true;
    /* a choice between two floats is an instruction */
    bool selects_floats = false;
    /* the cheap instructions of a branch's arm that are done whether it is taken or not, for a select */
    uint32_t arm_instructions = 2;
    /* one load of an arm is among them, of bytes that can be read anyhow */
    bool selects_loads = false;
    /* C's fmin and fmax are instructions (arm64's fminnm and fmaxnm) */
    bool number_extremes = false;
    /* a float rounded to an integral number, in any mode, is an instruction */
    bool rounds_floats = false;
    /* loads, stores and moves leave the flags of a compare alone, and no instruction on memory sets them */
    bool compares_at_branch = false;
    /* a compare may depend on another's answer: two conditions decide one choice */
    bool chains_compares = false;
    uint32_t pointer_bytes = 8;
    /* a copy up to this size is its fields, when that lets the object go */
    int64_t split_copy_bytes = 32;
    /* the constants that a loop may hold in registers, and a loop with others inside it in general
       ones; the floats among them where it has a call */
    uint32_t loop_constants = 12, nest_constants = 8,
             loop_floats_over_calls = 4;
    /* a small constant that is no immediate is an instruction each time it is read */
    bool small_constants_cost = true;
    /* a symbol's address is two instructions each time it is read */
    bool symbols_cost_two = false;
    /* the values that a loop may hold in registers, without a call in it and with one */
    RegisterCounts loop_values = {24, 26}, loop_values_over_calls = {9, 7};

    /* lanes: the widest vector, 0 for one that the option says; ... */
    uint32_t vector_bytes_max = 16;
    /* 8-byte integers are compared as lanes */
    bool compares_long_lanes = true;
    /* ... and shifted right with the sign coming in */
    bool shifts_long_lanes_signed = true;
    /* any bytes of two vectors are one Vshuffle */
    bool shuffles_bytes = false;
    /* the fields of records are taken apart in lanes */
    bool record_lanes = false;
    /* lanes taken out one by one in order are worth it for a maximum */
    bool ordered_lanes_pay = false;
    /* a scalar float is the low lane of a vector register to every instruction (not SSE's, some of which
       read or keep the rest) */
    bool scalars_are_lanes = false;
    /* any of four integers in a vector is moved to or from a register by one instruction */
    bool integer_lanes = false;
    /* the costs that slp has are this target's */
    bool slp = false;
};

inline constexpr TargetTraits x64_traits = {.scaled_addresses = true,
                                            .wide_immediates = true,
                                            .keeps_integers = true,
                                            .narrow_results_are_wide = true,
                                            .joins_doubles = true,
                                            .chained_selects = true,
                                            .orders_by_difference = true,
                                            .signs_by_bits = true,
                                            .split_copy_bytes = 16,
                                            .loop_constants = 6,
                                            .nest_constants = 4,
                                            .loop_floats_over_calls = 0,
                                            .small_constants_cost = false,
                                            .loop_values = {11, 12},
                                            .loop_values_over_calls = {5, 0},
                                            .vector_bytes_max = 64,
                                            .compares_long_lanes = false,
                                            .shifts_long_lanes_signed = false,
                                            .shuffles_bytes = true,
                                            .record_lanes = true,
                                            .ordered_lanes_pay = true,
                                            .slp = true};

inline constexpr TargetTraits a64_traits = {.offset_or_index = true,
                                            .selects_operands = true,
                                            .selects_floats = true,
                                            .arm_instructions = 4,
                                            .selects_loads = true,
                                            .number_extremes = true,
                                            .rounds_floats = true,
                                            .compares_at_branch = true,
                                            .chains_compares = true,
                                            .symbols_cost_two = true,
                                            .shuffles_bytes = true,
                                            .record_lanes = true,
                                            .scalars_are_lanes = true,
                                            .integer_lanes = true,
                                            .slp = true};

/* by vir::Target */
inline constexpr std::array<TargetTraits, vir::target_count> all_target_traits =
    {{{},
      x64_traits,
      a64_traits,
      a64_traits,
      a64_traits,
      {.pointers_are_integers = false,
       .keeps_nan_signs = false,
       .pointer_bytes = 4,
       .loop_constants = 6,
       .nest_constants = 4,
       .loop_floats_over_calls = 0,
       .small_constants_cost = false},
      {.pointers_are_integers = false,
       .keeps_nan_signs = false,
       .loop_constants = 6,
       .nest_constants = 4,
       .loop_floats_over_calls = 0,
       .small_constants_cost = false}}};

/* (a target added in the middle moves the rows behind it) */
static_assert(all_target_traits[std::to_underlying(vir::Target::A64Windows)]
                      .pointer_bytes == 8 &&
              all_target_traits[std::to_underlying(vir::Target::Wasm32)]
                      .pointer_bytes == 4);

inline constexpr const TargetTraits &target_traits(const vir::Function *f)
{
    return all_target_traits[std::to_underlying(f->target)];
}

} // namespace vir
