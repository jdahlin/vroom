/* A short loop that a 64-byte line would cut in two begins at the next line, on the finished records.
 *
 *         .p2align 4                    .p2align 4
 *     loop:                             .p2align 6,,19
 *         movb $0, (%rax,%rsi)      =>  loop:
 *         addq %rcx, %rsi                   ...
 *         cmpq $8192, %rsi
 *         jle  loop
 *
 * A processor takes the instructions of a line at a time, and one round of such a loop then takes
 * two (AMD's optimization guides for Zen say to align a small hot loop so): Shootout/sieve's inner
 * loop, 17 bytes at 0x..f0, ran at two thirds of its speed.  The nops are only there when the
 * loop would cross, which the assembler finds out (`.p2align 6,,most`: at most so many bytes).
 *
 * The length is an estimate, since instructions get theirs from the encoder.  One that is a
 * little too long costs a few nops in front of the loop, one too short leaves the loop as it was. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

/* (a longer loop takes several lines anyway, or has rounds enough to be slow for another reason) */
static constexpr uint32_t LOOP_LINE_BYTES = 40;

bool x64_record_is_loop_alignment(const CodegenContext *e, const Record *i)
{
    constexpr size_t bytes = sizeof x64_loop_alignment - 1;

    return i->opcode == X64OpRaw && i->shift != X64RawUser &&
           i->reference >= bytes &&
           !memcmp(e->raw.p + i->offset, x64_loop_alignment, bytes);
}

/* the bytes of the instructions in raw text of our own (`mulss (%rax,%rcx,4), %xmm1` 6,
   `mulss %xmm0, %xmm1` 4), 0: something else, as a directive or a label */
static uint32_t raw_bytes(const CodegenContext *e, const Record &r)
{
    constexpr uint32_t registers = 4, memory = 2;
    const char *text = e->raw.p + r.offset;
    uint32_t bytes = 0;

    if (r.shift == X64RawUser)
        return 0;
    for (uint32_t at = 0; at < r.reference; at++) {
        if (text[at] == '(')
            bytes += memory;
        if (at && text[at - 1] != '\n')
            continue;
        if (text[at] == '\n')
            continue;
        if (text[at] != '\t' || at + 1 == r.reference || text[at + 1] == '.')
            return 0;
        bytes += registers;
    }
    return bytes;
}

/* the bytes of the loop from its label, record k, to the branch back; 0: it is longer than
   LOOP_LINE_BYTES, or not simple */
static uint32_t loop_bytes(const CodegenContext *e, uint32_t k)
{
    const X64LoweringContext *x = e->x64_context;
    constexpr uint32_t instruction = 4, branch = 2;
    const uint32_t label = x->records[k].label;
    uint32_t bytes = 0;

    for (k++; k < x->record_count && bytes <= LOOP_LINE_BYTES; k++) {
        const Record &r = x->records[k];

        if (r.opcode == X64OpLabel)
            continue;
        if (r.opcode == X64OpJmp || r.opcode == X64OpJcc) {
            bytes += branch;
            if (r.label == label && bytes <= LOOP_LINE_BYTES)
                return bytes;
            continue;
        }
        if (r.opcode == X64OpRaw) {
            const uint32_t text = raw_bytes(e, r);

            if (!text)
                return 0;
            bytes += text;
            continue;
        }
        if (r.opcode == X64OpReturn || r.opcode >= X64OpCount)
            return 0;
        bytes += instruction;
        /* (a displacement with a symbol or an immediate: one byte or four) */
        if (r.immediate < INT8_MIN || r.immediate > INT8_MAX)
            bytes += 3;
    }
    return 0;
}

void x64_loops_align(CodegenContext *e)
{
    const X64LoweringContext *x = e->x64_context;

    for (uint32_t k = 0; k + 1 < x->record_count; k++) {
        Record *i = &x->records[k];

        if (x->records[k + 1].opcode != X64OpLabel ||
            !x64_record_is_loop_alignment(e, i))
            continue;
        const uint32_t bytes = loop_bytes(e, k + 1);
        if (!bytes)
            continue;
        i->offset = static_cast<int32_t>(e->raw.n);
        common::vtext_string_append(&e->raw, x64_loop_alignment);
        common::vtext_string_append(&e->raw, "\t.p2align\t6,,");
        common::vtext_unsigned_append(&e->raw, bytes);
        common::vtext_string_append(&e->raw, "\n");
        i->reference =
            static_cast<uint32_t>(e->raw.n) - static_cast<uint32_t>(i->offset);
    }
}
} // namespace codegen

} // extern "C++"
