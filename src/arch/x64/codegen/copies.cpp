/* Block-local full-width GPR copies. The shared kernel does the forward
 * search; x86 owns register effects, legal operands and width restrictions.
 * Effects are decoded only along candidate scans. A copy must reach an
 * explicit overwrite in the same block; no allocation or liveness is needed.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include "common/fail.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

#define X_COPY_BIT(r) (UINT64_C(1) << (r))
#define X_COPY_DELETED UINT8_C(0xff)

/* Only ordinary explicit GPR reads are rewritable. In particular, CL shifts,
 * div/mul, calls, REP, inline asm and atomics keep their fixed registers.
 * Tied/partial reads of a destination are rejected below even for these ops.
 */
static unsigned x64_copy_fields(const Record *i)
{
    switch (i->opcode) {
    case X64OpMov: {
        if (i->registers[0] < Xmm0 && i->registers[1] < Xmm0) {
            return 1u << 1;
        }
        return 0;
    }
    case X64OpLdx:
        return (1u << 1) | (1u << 3);
    case X64OpTestm:
        return (1u << 1) | (1u << 3);
    case X64OpStx:
        return (1u << 1) | (1u << 2) | (1u << 3);
    case X64OpStxi:
        return (1u << 1) | (1u << 3);
    case X64OpLd:
    case X64OpLea:
    case X64OpAddi:
    case X64OpSubi:
    case X64OpAndi:
    case X64OpOri:
    case X64OpXori:
    case X64OpImuli:
    case X64OpShli:
    case X64OpShri:
    case X64OpSari:
    case X64OpRoli:
    case X64OpNeg:
    case X64OpNot:
    case X64OpBt:
    case X64OpCmpi:
    case X64OpTest:
    case X64OpTesti:
    case X64OpBsf:
    case X64OpBsr:
    case X64OpPopcnt:
    case X64OpTzcnt:
    case X64OpLzcnt:
    case X64OpBlsr:
    case X64OpBlsi:
    case X64OpBlsmsk:
    case X64OpBswap:
        return 1u << 1;
    case X64OpExt: /* (a high byte register, %ah..%bh, has no other name) */
        if (i->shift)
            return 0;
        return 1u << 1;
    case X64OpSt:
    case X64OpAdd:
    case X64OpSub:
    case X64OpAnd:
    case X64OpAndn:
    case X64OpOr:
    case X64OpXor:
    case X64OpImul:
    case X64OpAdc:
    case X64OpSbb:
    case X64OpCmp:
    case X64OpCmov:
        return (1u << 1) | (1u << 2);
    default:
        return 0;
    }
}

static bool x64_copy_rewrite(void *ctx, uint32_t j, uint8_t from, uint8_t to,
                             bool apply)
{
    auto *e = static_cast<CodegenContext *>(ctx);
    Record *i = &e->x64_context->records[j];
    unsigned fields = x64_copy_fields(i);
    if (!fields)
        return false;
    /* A partial write or tied result may read bits not represented by an
	 * independent operand. Do not redirect that register's identity.
	 */
    if (x64_record_effects(e, i).defines & X_COPY_BIT(from))
        return false;
    bool found = false;
    for (unsigned f = 1; f <= 3; f++) {
        if ((fields & (1u << f)) && i->registers[f] == from) {
            found = true;
            if (apply)
                i->registers[f] = to;
        }
    }
    if (apply && (x64_record_effects(e, i).used & X_COPY_BIT(from)))
        VBUG("x64 copies: a record still reads the copy that is taken away");
    return found;
}

static bool x64_copy_inspect(void *ctx, uint32_t j, uint64_t *read,
                             uint64_t *write)
{
    auto *e = static_cast<CodegenContext *>(ctx);
    RecordEffects f = x64_record_effects(e, &e->x64_context->records[j]);
    if (f.branch != RecordBranchNone ||
        (f.flags &
         (RecordEffectLabel | RecordEffectBarrier | RecordEffectCall)))
        return false;
    *read = f.used;
    *write = f.defines;
    return true;
}

/* Called from the existing two-address walk. No extra whole-function walk
 * or compaction is needed; the caller omits a successfully forwarded copy. */
bool x64_copy_forward_at(CodegenContext *e, uint32_t k)
{
    X64LoweringContext *x = e->x64_context;
    const Record *i = &x->records[k];
    /* Return copies usually precede an epilogue jump. Reject these without
	 * decoding effects or setting up a transaction. Labels also end a block. */
    if (k + 1 >= x->record_count || x->records[k + 1].opcode == X64OpJmp ||
        x->records[k + 1].opcode == X64OpLabel)
        return false;
    if (k + 1 >= x->record_count || i->opcode != X64OpMov || i->size != 8 ||
        i->registers[0] >= Xmm0 || i->registers[1] >= Xmm0 ||
        i->registers[0] == i->registers[1] ||
        !(X64_TEMPORARIES & (1u << i->registers[0])) ||
        i->registers[1] == Rsp || i->registers[1] == Rbp ||
        i->registers[1] == R11 || i->registers[1] == R12)
        return false;
    RecordCopyScan scan = {
        .records = x->records,
        .stride = sizeof(Record),
        .op_offset = offsetof(Record, opcode),
        .deleted_op = X_COPY_DELETED,
        .inspect = x64_copy_inspect,
        .rewrite = x64_copy_rewrite,
        .ctx = e,
    };
    return record_copy_forward(&scan, k, x->record_count - 1, i->registers[0],
                               i->registers[1]);
}

namespace
{
/* how far a load is looked past for its reader, and the reader for the next write
   of the loaded register (-O0's loads sit a few records before their reader) */
static constexpr uint32_t load_operand_window = 16;

/* Which operand of record r reads register `from` (1 or 2), when r is an operation that x86
   can give a memory operand of the same width: add (lea without a scale), sub, and, or, xor
   or imul; 0 otherwise.  *other is r's other operand. */
unsigned load_operand_reader(const Record *r, uint8_t from, unsigned size,
                             uint8_t *other)
{
    bool commutative = true;

    switch (r->opcode) {
    case X64OpLeascale:
        if (r->shift)
            return 0;
        break;
    case X64OpSub:
    case X64OpSbb:
        commutative = false;
        break;
    case X64OpAdc:
    case X64OpAdd:
    case X64OpAnd:
    case X64OpOr:
    case X64OpXor:
    case X64OpImul:
        break;
    default:
        return 0;
    }
    if (r->size != size || r->registers[1] == r->registers[2] ||
        r->registers[1] == X64RegisterNone ||
        r->registers[2] == X64RegisterNone)
        return 0;
    if (r->registers[2] == from) {
        *other = r->registers[1];
        return 2;
    }
    if (commutative && r->registers[1] == from) {
        *other = r->registers[2];
        return 1;
    }
    return 0;
}

/* After record j: the register bits of `dead` are written before anything reads them, and
   when `flags` is set, so are the flags (within the window, in the same block).  With
   `dies` (the lowering's X64LoadDiesAtReader) the register needs no write: no record may read
   it before the block ends or the window does.  Flags are never live into another block: a
   compare and the branch or cmov that reads it are lowered together. */
bool load_operand_dead_after(CodegenContext *e, uint32_t j, uint64_t dead,
                             bool flags, bool dies)
{
    X64LoweringContext *x = e->x64_context;

    for (uint32_t q = j + 1;
         q < x->record_count && q <= j + load_operand_window; q++) {
        if (x64_indexed_load_is_folded(&x->records[q]))
            continue;
        RecordEffects f = x64_record_effects(e, &x->records[q]);

        /* (text, of which nothing is known but that it reads no value that has died) */
        if (dies && (f.flags & RecordEffectBarrier))
            return !flags;
        if ((f.used & dead) || (flags && (f.flags & RecordEffectReadsFlags)))
            return false;
        if (f.flags & RecordEffectBarrier)
            return false;
        if (f.branch != RecordBranchNone ||
            (f.flags & (RecordEffectLabel | RecordEffectCall)))
            return dies || !dead;
        dead &= ~f.defines;
        if (f.flags & RecordEffectWritesFlags)
            flags = false;
        if (!dead && !flags)
            return true;
    }
    return dies && !flags;
}
} // namespace

/* A function's address loaded for one call: the call reads it itself (callq *16(%rax), every
 * virtual call), a computed goto (jmpq *(%rax,%rcx,8), an interpreter's dispatch), a tail call too where the epilogue leaves the address registers alone.  Only a
 * load the VIR lowering marked, as below.  The arguments' moves stand between: none may write
 * memory or an address register.  A mark of the exception table is no instruction.  Not where the
 * calls go through a thunk (-mretpoline-external-thunk). */
bool x64_load_call_fold_at(CodegenContext *e, uint32_t k)
{
    X64LoweringContext *x = e->x64_context;
    const Record load = x->records[k];
    const bool indexed = load.opcode == X64OpLdx;
    const uint8_t r = load.registers[0];

    if (load.size != 8 || load.condition || r >= Xmm0 ||
        (e->unit->options->xcf & 4))
        return false;
    if (indexed && load.registers[2] != X64IndexedLoadDiesAtReader)
        return false;
    if (!indexed && load.shift != X64LoadDiesAtReader)
        return false;
    uint64_t address = 0;
    if (load.registers[1] < Xmm0)
        address |= X_COPY_BIT(load.registers[1]);
    if (load.registers[1] == X64RegisterFrame)
        address |= X_COPY_BIT(Rsp);
    if (indexed)
        address |= X_COPY_BIT(load.registers[3]);

    for (uint32_t j = k + 1;
         j < x->record_count && j <= k + load_operand_window; j++) {
        Record *reader = &x->records[j];

        if (reader->opcode == X64OpEhmark || x64_indexed_load_is_folded(reader))
            continue;
        const bool call = reader->opcode == X64OpCallr && !reader->shift;
        const bool jump =
            reader->opcode == X64OpTailcall && reader->condition == 1;
        const bool computed = reader->opcode == X64OpJmpr;
        if ((call || jump || computed) && reader->registers[1] == r) {
            uint64_t left_alone = X64_TEMPORARIES;
            if (x->preserves_none)
                left_alone |= X64_PRESERVE_NONE_WRITTEN;
            if (jump && (address & ~left_alone))
                return false;
            *reader = load;
            reader->opcode = X64OpCallm;
            reader->registers[0] = reader->registers[2] = X64RegisterNone;
            if (computed)
                reader->opcode = X64OpJmpm;
            if (jump) {
                reader->opcode = X64OpTailcall;
                reader->condition = 2;
            }
            if (!indexed) {
                reader->registers[3] = X64RegisterNone;
                reader->shift = 0;
            }
            return true;
        }
        const RecordEffects f = x64_record_effects(e, reader);
        if (f.branch != RecordBranchNone ||
            (f.flags & (RecordEffectLabel | RecordEffectBarrier |
                        RecordEffectCall | RecordEffectStore)) ||
            ((f.used | f.defines) & X_COPY_BIT(r)) || (f.defines & address))
            return false;
    }
    return false;
}

/* A load into a general register whose only reader, later in the block, is an add, sub, and,
 * or, xor, imul or compare of its width (with a constant too), or its move to an xmm register: that reader reads the
 * memory itself
 * (addl -8(%rbp), %eax; subl (%rsi), %edi), as clang does.  Only a load the VIR lowering marked
 * (X64LoadDiesAtReader, X64IndexedLoadDiesAtReader: not volatile, not atomic, its value read
 * once); nothing between it and its reader may write memory, call, branch or write its address
 * registers, a frame slot's reader comes before any other read, and the register must be dead
 * after the reader.  A lea becomes an add, which writes the flags: those must be written again
 * first too. */
bool x64_load_operand_fold_at(CodegenContext *e, uint32_t k)
{
    X64LoweringContext *x = e->x64_context;
    const Record *load = &x->records[k];
    uint8_t r = load->registers[0];

    /* (an xmm load: its reader an addsd, subsd, mulsd or divsd of the slot's width, as
       clang's mulsd -96(%rbp), %xmm0: mandel-text) */
    bool xmm = r >= Xmm0 && r <= Xmm15;
    bool indexed = load->opcode == X64OpLdx;
    if (x64_indexed_load_is_folded(load))
        return false;
    if (indexed) {
        /* an integer load through base + index * scale + displacement: any base register, which
           no record before the reader may write */
        if (load->registers[2] != X64IndexedLoadDiesAtReader || xmm ||
            r == R11 || load->condition || load->reference ||
            (load->registers[1] >= 32 &&
             load->registers[1] != X64RegisterFrame) ||
            load->registers[3] >= 32 || (load->size != 4 && load->size != 8))
            return false;
    } else if ((load->shift != X64LoadDiesAtReader &&
                load->shift != X64LoadReloads &&
                load->shift != X64LoadReloadDies) ||
               (r >= Xmm0 && !xmm) || r == R11 || load->condition ||
               (load->registers[1] != X64RegisterFrame &&
                load->registers[1] != Rip && load->registers[1] >= 16) ||
               (load->reference && load->registers[1] != Rip) ||
               (load->size != 4 && load->size != 8)) {
        return false;
    }
    const bool reload = !indexed && load->shift != X64LoadDiesAtReader;
    const bool dies = indexed || load->shift != X64LoadReloads;
    uint64_t bit = X_COPY_BIT(r);
    uint64_t frame = X_COPY_BIT(Rbp) | X_COPY_BIT(Rsp);
    uint64_t address = 0;
    /* (through any other register: nothing before the reader may write that one) */
    const bool slot = !indexed && (load->registers[1] == Rbp ||
                                   load->registers[1] == X64RegisterFrame);

    if (load->registers[1] == X64RegisterFrame)
        address = X_COPY_BIT(Rsp);
    if (!slot && load->registers[1] != X64RegisterFrame)
        address = X_COPY_BIT(load->registers[1]);
    if (indexed)
        address |= X_COPY_BIT(load->registers[3]);

    for (uint32_t j = k + 1;
         j < x->record_count && j <= k + load_operand_window; j++) {
        Record *reader = &x->records[j];

        if (x64_indexed_load_is_folded(reader))
            continue;
        RecordEffects f = x64_record_effects(e, reader);

        if (f.branch != RecordBranchNone ||
            (f.flags & (RecordEffectLabel | RecordEffectBarrier |
                        RecordEffectCall | RecordEffectStore)) ||
            (slot &&
             (f.defines &
              frame))) /* (the frame registers are another load's own business: its address registers, tested below) */
            return false;
        /* (another read of memory before the reader: the slot would be read after it) */
        if ((f.flags & RecordEffectLoad) && !(f.used & bit) && slot && !reload)
            return false; /* (another load moves past loads: nothing writes memory between) */
        if (!(f.used & bit)) {
            if (f.defines & (bit | address))
                return false;
            continue;
        }
        uint8_t other = 0;
        if (xmm) {
            if (indexed)
                return false;
            if (reader->opcode < X64OpFadd || reader->opcode > X64OpFdiv ||
                reader->size != load->size ||
                reader->registers[1] == reader->registers[2])
                return false;
            if (reader->registers[2] == r) {
                other = reader->registers[1];
            } else if (reader->registers[1] == r &&
                       (reader->opcode == X64OpFadd ||
                        reader->opcode == X64OpFmul)) {
                other = reader->registers[2];
            } else {
                /* (or r is only the result, which counts as read for its upper lanes) */
                return false;
            }
            if (reader->registers[0] != r &&
                !load_operand_dead_after(e, j, bit, false, dies))
                return false;
            uint8_t op = reader->opcode, result = reader->registers[0];
            *reader = *load;
            reader->opcode = X64OpAlum;
            reader->condition = op;
            reader->registers[0] = result;
            reader->registers[2] = other;
            reader->registers[3] = X64RegisterNone;
            reader->shift = 0;
            return true;
        }
        /* a move to an xmm register: movd (%rsi), %xmm0 (the rest of the register is zero) */
        if (reader->opcode == X64OpMov && reader->registers[1] == r &&
            reader->registers[0] >= Xmm0 && reader->registers[0] <= Xmm15 &&
            (reader->size == load->size || load->size == 4)) {
            const uint8_t result = reader->registers[0];
            if (!load_operand_dead_after(e, j, bit, false, dies))
                return false;
            *reader = *load;
            reader->registers[0] = result;
            if (indexed)
                reader->registers[2] = X64RegisterNone;
            else
                reader->shift = 0;
            return true;
        }
        /* a compare of the slot's width: cmpl -8(%rbp), %eax (X64OpCmpm: condition 1, the
           register first, when the slot was the right operand) */
        if (reader->opcode == X64OpCmp && reader->size == load->size &&
            reader->registers[1] != reader->registers[2] &&
            reader->registers[1] != X64RegisterNone &&
            reader->registers[2] != X64RegisterNone) {
            bool right = reader->registers[2] == r;
            if (right) {
                other = reader->registers[1];
            } else {
                other = reader->registers[2];
            }
            if (!load_operand_dead_after(e, j, bit, false, dies))
                return false;
            uint8_t size = reader->size;
            *reader = *load;
            reader->opcode = X64OpCmpm;
            reader->size = size;
            reader->registers[0] = X64RegisterNone;
            reader->registers[2] = other;
            reader->condition = static_cast<uint8_t>(right);
            if (!indexed) {
                reader->registers[3] = X64RegisterNone;
                reader->shift = 0;
            }
            return true;
        }
        /* a compare with a constant, or with zero by test: cmpl $0, 8(%rsp) */
        if (!indexed && reader->size == load->size &&
            (reader->opcode == X64OpTest || reader->opcode == X64OpCmpi)) {
            uint32_t constant = 0;
            if (reader->opcode == X64OpCmpi) {
                if (reader->immediate !=
                    static_cast<int32_t>(reader->immediate))
                    return false;
                constant = static_cast<uint32_t>(reader->immediate);
            }
            if (!x64_memory_immediate_fits(load->registers[1] == Rip,
                                           static_cast<int32_t>(constant)))
                return false;
            if (!load_operand_dead_after(e, j, bit, false, dies))
                return false;
            *reader = *load;
            reader->opcode = X64OpCmpm;
            reader->registers[0] = reader->registers[2] = reader->registers[3] =
                X64RegisterNone;
            reader->condition = 0;
            reader->shift = 0;
            x64_memory_immediate_set(reader, static_cast<int32_t>(constant));
            return true;
        }
        const unsigned field =
            load_operand_reader(reader, r, load->size, &other);
        if (!field)
            return false;
        bool lea = reader->opcode == X64OpLeascale;
        /* (a result elsewhere than the other operand needs a mov: no gain for a lea, or where the
           result is made in this load's register; the other operand may be a load too) */
        if (reader->registers[0] != other &&
            (lea || (field == 1 && reader->registers[0] == r)))
            return false;
        if (reader->registers[0] != r &&
            !load_operand_dead_after(e, j, bit, lea, dies))
            return false;
        if (reader->registers[0] == r && lea &&
            !load_operand_dead_after(e, j, 0, true, false))
            return false;
        uint8_t op = reader->opcode;
        if (lea)
            op = X64OpAdd;
        uint8_t result = reader->registers[0];
        /* (the two-address form copies the other operand into the result first: the address
           registers must not be that result) */
        if (!slot && result != other &&
            (result == load->registers[1] ||
             (indexed && result == load->registers[3])))
            return false;
        *reader = *load;
        reader->opcode = X64OpAlum;
        reader->condition = op;
        reader->registers[0] = result;
        reader->registers[2] = other;
        if (!indexed) {
            reader->registers[3] = X64RegisterNone;
            reader->shift = 0;
        }
        return true;
    }
    return false;
}

/* Whether only "zero" and "not zero" are asked of the flags that record j writes. */
static bool flags_tell_zero(CodegenContext *e, uint32_t j)
{
    X64LoweringContext *x = e->x64_context;

    for (uint32_t q = j + 1; q < x->record_count; q++) {
        const Record *r = &x->records[q];
        const RecordEffects f = x64_record_effects(e, r);

        if (f.flags & RecordEffectBarrier)
            return false;
        if (f.flags & RecordEffectReadsFlags) {
            if ((r->opcode != X64OpJcc && r->opcode != X64OpSetcc &&
                 r->opcode != X64OpCmov) ||
                (r->condition != X64ConditionE &&
                 r->condition != X64ConditionNe))
                return false;
        }
        /* (behind a conditional jump the next one may read them still) */
        if ((f.flags & (RecordEffectWritesFlags | RecordEffectLabel |
                        RecordEffectCall)) ||
            (f.branch != RecordBranchNone && r->opcode != X64OpJcc))
            return true;
    }
    return true;
}

/* A bool that a call returned is 0 or 1 in one byte, and a branch on it reads that byte: testb %al, %al
 * and no movzbl, as clang.  Only an extension the VIR lowering marked (X64ExtensionDiesAtReader); nothing
 * between it and the test may write the register it extends. */
bool x64_extension_test_fold_at(CodegenContext *e, uint32_t k)
{
    X64LoweringContext *x = e->x64_context;
    const Record extension = x->records[k];
    const uint8_t r = extension.registers[0], from = extension.registers[1];

    if (extension.registers[2] != X64ExtensionDiesAtReader ||
        extension.condition || extension.shift || extension.size > 2 ||
        r >= Xmm0 || from >= Xmm0)
        return false;
    for (uint32_t j = k + 1;
         j < x->record_count && j <= k + load_operand_window; j++) {
        Record *reader = &x->records[j];
        const RecordEffects f = x64_record_effects(e, reader);

        /* (a compare with 0 is printed as a test) */
        const bool tests = reader->opcode == X64OpTest ||
                           (reader->opcode == X64OpCmpi && !reader->immediate);
        if (tests && reader->registers[1] == r) {
            if (!flags_tell_zero(e, j))
                return false;
            reader->size = extension.size;
            reader->registers[1] = from;
            /* (a test's other operand is the same register) */
            if (reader->registers[2] == r)
                reader->registers[2] = from;
            return true;
        }
        if (f.branch != RecordBranchNone ||
            (f.flags &
             (RecordEffectLabel | RecordEffectBarrier | RecordEffectCall)) ||
            ((f.used | f.defines) & X_COPY_BIT(r)) ||
            (f.defines & X_COPY_BIT(from)))
            return false;
    }
    return false;
}
} // namespace codegen

} // extern "C++"
