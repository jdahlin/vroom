/* Block-local full-width GPR copies. The shared kernel does the forward
 * search; x86 owns register effects, legal operands and width restrictions.
 * Effects are decoded only along candidate scans. A copy must reach an
 * explicit overwrite in the same block; no allocation or liveness is needed.
 */
#include "x64-internal.h"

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
        } else {
            return 0;
        }
    }
    case X64OpLdx:
        return (1u << 1) | (1u << 3);
    case X64OpTestm:
        return (1u << 1) | (1u << 3);
    case X64OpStx:
        return (1u << 1) | (1u << 2) | (1u << 3);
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
    case X64OpNeg:
    case X64OpNot:
    case X64OpCmpi:
    case X64OpTest:
    case X64OpBsf:
    case X64OpBsr:
    case X64OpPopcnt:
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
    for (unsigned f = 1; f <= 2; f++) {
        if ((fields & (1u << f)) && i->registers[f] == from) {
            found = true;
            if (apply)
                i->registers[f] = to;
        }
    }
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
VPRIV bool x64_copy_forward_at(CodegenContext *e, uint32_t k)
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
