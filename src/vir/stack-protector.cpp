/*
 * stack-protector: whether a function gets a canary (LLVM's SSPLayoutAnalysis::requiresStackProtector).
 *
 *   Buffers   it has an array of eight characters or more, by itself or in an object, or calls alloca
 *   Strong    ... or any array, or an object whose address is used but to load and store it
 *   All       every function
 *
 * A front end says what an object is (`buffer` and `array` of its slot); the question is asked once the function is
 * optimized, so an object that became values does not count, and one that was inlined does.
 */
#include "vir-internal.h"
#include "vir/alias.h"
#include "vir/stack-protector.h"

namespace vir
{

bool needs_canary(const vir::Function *f, vir::StackProtector level)
{
    if (level == StackProtector::None || level == StackProtector::All)
        return level == StackProtector::All;
    uint32_t wanted = VirSlotFlagBuffer;
    const uint8_t *escaped = nullptr;
    if (level == StackProtector::Strong) {
        wanted |= VirSlotFlagArray;
        escaped = vir::alias::slots_escaping(f);
    }
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn in = f->insns[i];
        if (in.op == vir::Op::Alloca)
            return true;
        vir::OperandIterator it =
            vir::operand_iterator(const_cast<vir::Function *>(f), &in, false);
        while (const uint32_t *p = vir::operand_iterator_next(&it)) {
            const vir::Insn &address = f->insns[*p];
            if (address.op != vir::Op::Slotaddr)
                continue;
            /* (an argument in memory is the caller's) */
            const uint32_t flags = f->slot[address.a].flags;
            if (!(flags & VirSlotFlagParam) &&
                (flags & wanted || (escaped && escaped[address.a])))
                return true;
        }
    }
    return false;
}

} // namespace vir
