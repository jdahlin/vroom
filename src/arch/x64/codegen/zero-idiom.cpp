/* Zero and compare-with-zero idioms, after the two-address pass (the records are what the
 * printer and the direct encoder see): `cmp $0, r` is `test r, r` (same flags but AF, and
 * three bytes shorter) and `mov $0, r` is `xor r, r` where the flags are dead (a 32-bit
 * xor zero-extends and is a dependency-breaking idiom).  What clang and gcc always do, so
 * there is no option to turn it off.
 */
#include "common/literal.h"
#include "x64-internal.h"
namespace codegen
{

constexpr auto X_ZERO_SCAN = 24;

/* a loop's alignment: text, but no instruction */
static bool x64_record_is_alignment(const CodegenContext *e, const Record *i)
{
    return i->opcode == X64OpRaw && i->shift != X64RawUser &&
           i->reference == sizeof x64_loop_alignment - 1 &&
           !memcmp(e->raw.p + i->offset, x64_loop_alignment, i->reference);
}

/* the flags are dead after record k: the next record to touch them writes them, with no read
 * before it, within X_ZERO_SCAN records; a label and a loop's alignment are passed (the path that
 * falls through is the one that counts).  A jump and a return leave the block, where the flags are
 * dead: a compare and what reads it are lowered together.  Any other branch, a read or a long scan
 * says no */
static bool x64_zero_flags_dead(const CodegenContext *e, uint32_t k)
{
    const X64LoweringContext *x = e->x64_context;

    for (uint32_t j = k + 1; j < x->record_count && j <= k + X_ZERO_SCAN; j++) {
        const Record *i = &x->records[j];
        RecordEffects f;

        if (i->opcode == X64OpLabel || x64_record_is_alignment(e, i))
            continue;
        if (i->opcode == X64OpJmp || i->opcode == X64OpReturn)
            return true;
        if (i->opcode >= X64OpCount || i->opcode == X64OpRaw ||
            i->opcode == X64OpNamed || i->opcode == X64OpEhmark)
            return false;
        f = x64_record_effects(e, i);
        if (f.flags & RecordEffectReadsFlags)
            return false;
        if (f.flags & RecordEffectWritesFlags)
            return true;
        if (f.branch != RecordBranchNone)
            return false;
    }
    return false;
}

VPRIV void x64_zero_idioms(CodegenContext *e)
{
    X64LoweringContext *x = e->x64_context;

    for (uint32_t k = 0; k < x->record_count; k++) {
        Record *i = &x->records[k];

        if (i->opcode == X64OpCmpi && i->immediate == 0 &&
            i->registers[1] < Xmm0) {
            i->opcode = X64OpTest;
        } else if (i->opcode == X64OpMovi && i->immediate == 0 &&
                   (i->size == 4 || i->size == 8) && i->registers[0] < Xmm0 &&
                   x64_zero_flags_dead(e, k)) {
            i->opcode = X64OpXor;
            i->size = 4;
            i->registers[1] = i->registers[0];
            i->registers[2] = i->registers[0];
        }
    }
}
} // namespace codegen
