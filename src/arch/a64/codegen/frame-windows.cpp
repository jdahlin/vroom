/*
 * frame-windows.cpp: the arm64 prologue and epilogue on Windows, as text with
 * the .seh_* directives its unwind information is made from.
 *
 * Every instruction has one unwind code ("ARM64 exception handling", Microsoft
 * Learn: the unwinder undoes the prologue's instructions one by one), so
 * the frame is the one func.cpp lays out, made in the order the codes can
 * say:
 *
 *     sub  sp, sp, #64             a variadic function's register words
 *     stp  x29, x30, [sp, #-16]!
 *     sub  sp, sp, #SAVES
 *     stp  x19, x20, [sp, #...]    ...
 *     add  x29, sp, #SAVES         x29 is at the frame record
 *     .seh_endprologue
 *     sub  sp, sp, #...            locals and outgoing arguments, which x29
 *                                  makes unnecessary to describe
 *
 * A function without calls that only saves registers has no frame record: one
 * sub and the saves.  Windows commits a stack a page at a time through a guard
 * page, so a frame of a page or more touches each in turn.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include "common/fail.h"
#include "common/literal.h"
#include "frame-windows.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

namespace
{
constexpr int64_t page = 4096;

/* sp += sign * bytes, bytes < 1 << 24 */
void stack_adjust_append(common::Buffer *b, const char *op, int64_t bytes)
{
    if (bytes >> 12)
        common::buffer_format_append(b, "\t%s\tsp, sp, #%d, lsl #12\n", op,
                                     static_cast<int>(bytes >> 12));
    if (bytes & 4095)
        common::buffer_format_append(b, "\t%s\tsp, sp, #%d\n", op,
                                     static_cast<int>(bytes & 4095));
}

/* the saves (or restores) at [sp, #base] and up, with their unwind codes; the
   epilogue's are the prologue's from the last to the first */
void saves_append(common::Buffer *b, const A64WindowsFrame &frame, int64_t base,
                  bool load)
{
    const char *pair = "stp", *single = "str";
    if (load) {
        pair = "ldp";
        single = "ldr";
    }
    auto vectors = [&](int p) {
        auto at = static_cast<int>(base) + 2 * frame.vector_bytes * p;
        int r = frame.first_vector + 2 * p;
        if (frame.vector_bytes == 8) {
            common::buffer_format_append(b,
                                         "\t%s\td%d, d%d, [sp, #%d]\n"
                                         "\t.seh_save_fregp\td%d, %d\n",
                                         pair, r, r + 1, at, r, at);
            return;
        }
        /* (whole vector registers, which only the function itself promises:
           no code restores them) */
        common::buffer_format_append(
            b, "\t%s\tq%d, q%d, [sp, #%d]\n\t.seh_nop\n", pair, r, r + 1, at);
    };
    auto general = [&](int k) {
        const int r = frame.saved[k];
        auto at = static_cast<int>(base) +
                  2 * frame.vector_bytes * frame.vector_pairs + 8 * k;
        bool kept = r >= 19 && r <= 28;
        if (k + 1 < frame.saved_count && frame.saved[k + 1] == r + 1) {
            common::buffer_format_append(b, "\t%s\tx%d, x%d, [sp, #%d]\n", pair,
                                         r, r + 1, at);
            if (kept && r + 1 <= 28)
                common::buffer_format_append(b, "\t.seh_save_regp\tx%d, %d\n",
                                             r, at);
            else
                common::vtext_string_append(b, "\t.seh_nop\n");
            return;
        }
        common::buffer_format_append(b, "\t%s\tx%d, [sp, #%d]\n", single, r,
                                     at);
        if (kept)
            common::buffer_format_append(b, "\t.seh_save_reg\tx%d, %d\n", r,
                                         at);
        else
            common::vtext_string_append(b, "\t.seh_nop\n");
    };
    /* (where each save starts: a pair is two registers) */
    std::array<int, 24> starts;
    int count = 0;
    for (int k = 0; k < frame.saved_count; k++) {
        starts[static_cast<size_t>(count++)] = k;
        if (k + 1 < frame.saved_count &&
            frame.saved[k + 1] == frame.saved[k] + 1)
            k++;
    }
    if (!load) {
        for (int k = 0; k < count; k++)
            general(starts[static_cast<size_t>(k)]);
        for (int p = 0; p < frame.vector_pairs; p++)
            vectors(p);
        return;
    }
    for (int p = frame.vector_pairs; p-- > 0;)
        vectors(p);
    for (int k = count; k-- > 0;)
        general(starts[static_cast<size_t>(k)]);
}

/* sp -= the locals and outgoing arguments, below the described frame */
void locals_append(common::Buffer *b, const A64WindowsFrame &frame)
{
    int64_t bytes = frame.local_bytes;
    if (bytes + (frame.alignment - 16) >= page) {
        /* (what realigning adds is touched too) */
        common::buffer_format_append(b, "\tmov\tx16, #%d\n",
                                     static_cast<int>(bytes / page));
        common::vtext_string_append(b, "1:\tsub\tsp, sp, #1, lsl #12\n"
                                       "\tldr\txzr, [sp]\n"
                                       "\tsub\tx16, x16, #1\n"
                                       "\tcbnz\tx16, 1b\n");
        bytes %= page;
    }
    stack_adjust_append(b, "sub", bytes);
    if (frame.alignment > 16)
        common::buffer_format_append(b,
                                     "\tmov\tx16, sp\n"
                                     "\tand\tsp, x16, #%lld\n",
                                     -static_cast<long long>(frame.alignment));
}
} // namespace

void a64_windows_prologue_append(common::Buffer *b,
                                 const A64WindowsFrame &frame)
{
    if (frame.is_stack_pointer_leaf) {
        common::buffer_format_append(
            b, "\tsub\tsp, sp, #%d\n\t.seh_stackalloc\t%d\n",
            static_cast<int>(frame.frame_size),
            static_cast<int>(frame.frame_size));
        saves_append(b, frame, frame.frame_size - frame.save_bytes, false);
        common::vtext_string_append(b, "\t.seh_endprologue\n");
        return;
    }
    if (frame.variadic_bytes)
        common::buffer_format_append(
            b, "\tsub\tsp, sp, #%d\n\t.seh_stackalloc\t%d\n",
            frame.variadic_bytes, frame.variadic_bytes);
    common::vtext_string_append(
        b, "\tstp\tx29, x30, [sp, #-16]!\n\t.seh_save_fplr_x\t16\n");
    if (frame.save_bytes) {
        common::buffer_format_append(
            b, "\tsub\tsp, sp, #%d\n\t.seh_stackalloc\t%d\n", frame.save_bytes,
            frame.save_bytes);
        saves_append(b, frame, 0, false);
        common::buffer_format_append(b,
                                     "\tadd\tx29, sp, #%d\n\t.seh_add_fp\t%d\n",
                                     frame.save_bytes, frame.save_bytes);
    } else {
        common::vtext_string_append(b, "\tmov\tx29, sp\n\t.seh_set_fp\n");
    }
    common::vtext_string_append(b, "\t.seh_endprologue\n");
    locals_append(b, frame);
}

void a64_windows_epilogue_append(common::Buffer *b,
                                 const A64WindowsFrame &frame)
{
    common::vtext_string_append(b, "\t.seh_startepilogue\n");
    if (frame.is_stack_pointer_leaf) {
        saves_append(b, frame, frame.frame_size - frame.save_bytes, true);
        common::buffer_format_append(b,
                                     "\tadd\tsp, sp, #%d\n"
                                     "\t.seh_stackalloc\t%d\n"
                                     "\t.seh_endepilogue\n",
                                     static_cast<int>(frame.frame_size),
                                     static_cast<int>(frame.frame_size));
        return;
    }
    if (frame.save_bytes) {
        common::buffer_format_append(b,
                                     "\tsub\tsp, x29, #%d\n\t.seh_add_fp\t%d\n",
                                     frame.save_bytes, frame.save_bytes);
        saves_append(b, frame, 0, true);
        common::buffer_format_append(
            b, "\tadd\tsp, sp, #%d\n\t.seh_stackalloc\t%d\n", frame.save_bytes,
            frame.save_bytes);
    } else if (frame.moves_stack_pointer) {
        common::vtext_string_append(b, "\tmov\tsp, x29\n\t.seh_set_fp\n");
    }
    common::vtext_string_append(
        b, "\tldp\tx29, x30, [sp], #16\n\t.seh_save_fplr_x\t16\n");
    if (frame.variadic_bytes)
        common::buffer_format_append(
            b, "\tadd\tsp, sp, #%d\n\t.seh_stackalloc\t%d\n",
            frame.variadic_bytes, frame.variadic_bytes);
    common::vtext_string_append(b, "\t.seh_endepilogue\n");
}

} // namespace codegen

} // extern "C++"
