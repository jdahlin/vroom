/* vcc code generator: record-level clean-ups once a function is generated */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/*
 * Register liveness over the function's records (basic blocks split at
 * labels and after branches), then:
 *
 *   - forward copy propagation: `mov t, v` followed by reads of t, until t
 *     dies, becomes those reads of v (t a temporary, v not written meanwhile);
 *   - backward: `op t, ...; ...; mov v, t` with t dead after becomes
 *     `op v, ...` (nothing between reads or writes v, or reads t);
 *   - a mov to a dead register goes.
 *
 * The emitter reads a register variable (CODEGEN_BINDING_LOCAL_REGISTER) into a fresh temporary and
 * stores one through a mov; these undo most of that.  Records the pass
 * cannot see into (basic asm, asm goto, encoded words) read every register,
 * so nothing moves across them; extended asm reads and writes just its
 * operands and clobbers (A64_RAW_HAS_REGISTER_MASKS).  A function with an indirect branch is
 * left as it is.  Liveness is only ever made larger after a rewrite, never smaller,
 * so it stays an over-approximation.
 */

using RecordRegisterMask = uint64_t;
#define RB(r) ((RecordRegisterMask)1 << (r))
#define GPRS (RB(31) - 1)                            /* x0-x30 */
#define TEMPS ((RB(16) - RB(9)) | (RB(29) - RB(19))) /* x9-x15, x19-x28 */
#define COPYOK ((RB(16) - 1) | (RB(29) - RB(19)))    /* x0-x15, x19-x28 */
#define CALLW ((RB(19) - 1) | RB(30))                /* x0-x18, lr */
#define NONE_READ ((RB(8) - 1) | (RB(29) - RB(20)))  /* x0-x7, x20-x28 */
#define NONE_WRITTEN (RB(29) - RB(19))               /* x19-x28 */

/* i calls a preserve_none function */
static bool calls_preserve_none(const A64Record *i)
{
    return (i->opcode == A64OpBl || i->opcode == A64OpBlr) &&
           i->condition == A64_CALL_PRESERVE_NONE;
}
static constexpr auto DELETED = 0xff;

/* operand roles */
static constexpr int RdR = 1, RnR = 2, RmR = 4, RaR = 8, RdW = 16, RaW = 32,
                     RnW = 64, OpAll = 128, OpCall = 256, OpAsm = 512,
                     OpRet = 2048, OpTlv = 4096, OpTail = 8192;
#define OP_SLOW                                                                \
    (OpAll | OpCall | OpAsm | OpRet | OpTlv |                                  \
     OpTail) /* reads()/writes() beyond the operand fields */

/* the function's raw text, for the registers of inline asm (A64_RAW_HAS_REGISTER_MASKS) */
static thread_local const char *rawp;
static thread_local RecordRegisterMask retreads;
/* control */
static constexpr int BrNone = 0, BrUncond = 1, BrCond = 2, BrEnd = 3,
                     BrIndirect = 4;

static unsigned roles_sw(const A64Record *i)
{
    switch (i->opcode) {
    case A64OpAdd:
    case A64OpSub:
    case A64OpAdds:
    case A64OpSubs:
    case A64OpAnd:
    case A64OpOrr:
    case A64OpEor:
    case A64OpAnds:
    case A64OpBic:
    case A64OpOrn:
    case A64OpEon:
    case A64OpBics:
    case A64OpAdc:
    case A64OpSbc:
    case A64OpAdcs:
    case A64OpSbcs:
    case A64OpSdiv:
    case A64OpUdiv:
    case A64OpSmulh:
    case A64OpUmulh:
    case A64OpLslv:
    case A64OpLsrv:
    case A64OpAsrv:
    case A64OpCsel:
    case A64OpCsinc:
    case A64OpCsinv:
    case A64OpCsneg:
        return RnR | RmR | RdW;
    case A64OpAddi:
    case A64OpSubi:
    case A64OpAddsi:
    case A64OpSubsi:
    case A64OpAndi:
    case A64OpOrri:
    case A64OpEori:
    case A64OpAndsi:
    case A64OpMov:
    case A64OpSbfm:
    case A64OpUbfm:
    case A64OpClz:
    case A64OpCls:
    case A64OpRbit:
    case A64OpRev:
    case A64OpRev16:
    case A64OpRev32:
    case A64OpLd:
    case A64OpAddlo:
    case A64OpLdlo:
        return RnR | RdW;
    case A64OpLdx:
        return RnR | RmR | RdW;
    case A64OpStx:
        return RdR | RnR | RmR;
    case A64OpBfm:
        return RdR | RnR | RdW;
    case A64OpMadd:
    case A64OpMsub:
    case A64OpSmaddl:
    case A64OpUmaddl:
        return RnR | RmR | RaR | RdW;
    case A64OpMovi:
    case A64OpAdrp:
    case A64OpLdgot:
    case A64OpAdr:
    case A64OpMrs:
        return RdW;
    case A64OpSt:
    case A64OpStlo:
        return RdR | RnR;
    case A64OpLdp:
        return RnR | RdW | RaW | (i->condition ? RnW : 0);
    case A64OpStp:
        return RdR | RaR | RnR | (i->condition ? RnW : 0);
    case A64OpCbz:
    case A64OpCbnz:
    case A64OpTbz:
    case A64OpTbnz:
        return RdR;
    case A64OpPrfm:
    case A64OpLdf:
    case A64OpStf: /* (rd is an FP register) */
        return RnR;
    case A64OpBl:
        return OpCall;
    case A64OpTlv: /* Darwin's TLV thunk keeps every register but x0 (the address); blr x16 */
        return OpTlv;
    case A64OpBlr:
        return RnR | OpCall;
    case A64OpBr:
        return RnR;
    case A64OpRet:
        return OpRet; /* reads x0, x1 */
    case A64OpTail:
        if (i->condition == 4)
            return OpRet; /* (VIR's return in the body: the epilogue and ret) */
        return OpTail |
               (i->condition == 3
                    ? RnR
                    : 0); /* outgoing x0-x7 survive until the sibling branch */
    case A64OpLabel:
    case A64OpB:
    case A64OpBc:
    case A64OpNop:
    case A64OpBrk: /* a trap (BUG, WARN, __builtin_trap): the handler may print registers, needs none */
        return 0;
    case A64OpRaw: {
        if (i->condition == A64_RAW_HAS_REGISTER_MASKS) {
            return OpAsm;
        }
        return OpAll;
    }
    default: /* A64_OP_RAW, A64_OP_WORD, I_MOVSP: unknown registers */
        return OpAll;
    }
}

/* roles and control by opcode, from the switches above; OP_VAR: depends on more than the opcode */
static constexpr int OpVar = 1024;
static std::array<uint16_t, 256> rt;
static std::array<uint8_t, 256> bt;
static std::array<uint8_t, 256>
    xt; /* exts: an extension xredundant() may find redundant */
/* register field -> its bit (0: zr/sp/A64_REGISTER_FRAME and other non-registers above 63) */
static std::array<RecordRegisterMask, 256> rbt;

static int brkind_sw(const A64Record *i);
static common::AtStartup opt_tables_startup{[] {
    for (unsigned op = 0; op < 256; op++) {
        A64Record x = {.opcode = static_cast<uint8_t>(op)};

        rt[op] = static_cast<uint16_t>(roles_sw(&x));
        bt[op] = static_cast<uint8_t>(brkind_sw(&x));
    }
    rt[A64OpLdp] = rt[A64OpStp] = rt[A64OpRaw] = rt[A64OpTail] = OpVar;
    xt[A64OpUbfm] = xt[A64OpSbfm] = xt[A64OpMov] = xt[A64OpAndi] = 1;
    for (unsigned r = 0; r < 64; r++)
        rbt[r] = RB(r);
}};

static inline unsigned roles(const A64Record *i)
{
    unsigned r = rt[i->opcode];

    if (r & OpVar) {
        return roles_sw(i);
    }
    return r;
}

static inline int brkind(const A64Record *i)
{
    return bt[i->opcode];
}

static int brkind_sw(const A64Record *i)
{
    switch (i->opcode) {
    case A64OpB:
        return BrUncond;
    case A64OpBc:
    case A64OpCbz:
    case A64OpCbnz:
    case A64OpTbz:
    case A64OpTbnz:
        return BrCond;
    case A64OpRet:
    case A64OpTail:
    case A64OpJt:
        return BrEnd;
    case A64OpBr:
        return BrIndirect;
    default:
        return BrNone;
    }
}

static inline RecordRegisterMask m(int r)
{
    if (r < 64) {
        return RB(r);
    }
    return 0;
}

/* reads(), writes() of calls, asm, ret and unknown records */
VNOINLINE static RecordRegisterMask reads_slow(const A64Record *i, unsigned ro)
{
    RecordRegisterMask s = 0;

    if (ro & OpAll)
        return GPRS;
    if (ro & OpAsm) {
        memcpy(&s, rawp + i->offset + i->reference, sizeof(s));
        return s & GPRS;
    }
    if (ro & RdR)
        s |= m(i->rd);
    if (ro & RnR)
        s |= m(i->rn);
    if (ro & RmR)
        s |= m(i->rm);
    if (ro & RaR)
        s |= m(i->ra);
    if (ro &
        OpCall) /* x0-x8: arguments, indirect result (VIR's: the arguments it passes) */
    {
        if (i->condition == A64_CALL_ARGUMENT_REGISTERS &&
            (i->opcode == A64OpBl || i->opcode == A64OpBlr)) {
            s |= static_cast<RecordRegisterMask>(i->shift);
        } else if (calls_preserve_none(i)) {
            s |= NONE_READ;
        } else {
            s |= RB(9) - 1;
        }
    }
    if (ro & OpRet)
        s |= retreads;
    if (ro & OpTail)
        s |= i->condition >= 2 && i->size ? NONE_READ : RB(8) - 1;
    return s;
}

VNOINLINE static RecordRegisterMask writes_slow(const A64Record *i, unsigned ro)
{
    RecordRegisterMask s = 0;

    if (ro & OpAsm) {
        memcpy(&s, rawp + i->offset + i->reference + sizeof(s), sizeof(s));
        return s & GPRS;
    }
    if (ro & RdW)
        s |= m(i->rd);
    if (ro & RaW)
        s |= m(i->ra);
    if (ro & RnW)
        s |= m(i->rn);
    if (ro & OpCall)
        s |= CALLW | (calls_preserve_none(i) ? NONE_WRITTEN : 0);
    if (ro & OpTlv)
        s |= i->condition ? RB(0) | RB(1) | RB(30) : RB(0) | RB(16) | RB(30);
    return s;
}

static inline RecordRegisterMask reads(const A64Record *i, unsigned ro)
{
    if (ro & OP_SLOW)
        return reads_slow(i, ro);
    return (ro & RdR ? rbt[i->rd] : 0) | (ro & RnR ? rbt[i->rn] : 0) |
           (ro & RmR ? rbt[i->rm] : 0) | (ro & RaR ? rbt[i->ra] : 0);
}

static inline RecordRegisterMask writes(const A64Record *i, unsigned ro)
{
    if (ro & OP_SLOW)
        return writes_slow(i, ro);
    return (ro & RdW ? rbt[i->rd] : 0) | (ro & RaW ? rbt[i->ra] : 0) |
           (ro & RnW ? rbt[i->rn] : 0);
}

/* scratch, per thread: grows to the largest function */
static thread_local struct {
    common::vector<RecordRegisterMask> la; /* per record: live after it */
    common::vector<RecordRegisterMask> rr,
        ww; /* per record: registers read, written (OP_ALL: rr GPRS), kept up to date by the rewrites */
    common::vector<uint16_t> ro;     /* per record: roles() */
    common::vector<uint32_t> blk;    /* per record: its block */
    common::vector<uint32_t> bs, be; /* per block: first and last record */
    common::vector<int32_t> s0, s1;  /* per block: successors (-1 none) */
    common::vector<RecordRegisterMask> in, out, use, def;
    common::vector<uint32_t>
        lpos; /* per label: its block + 1 (UINT32_MAX: jumped to, not placed) */
} opt_scratch;

static void grow(uint32_t n, uint32_t nl)
{
    /* (their contents are the function's: nothing is kept) */
    opt_scratch.la.resize_for_overwrite(n);
    opt_scratch.rr.resize_for_overwrite(n);
    opt_scratch.ww.resize_for_overwrite(n);
    opt_scratch.ro.resize_for_overwrite(n);
    opt_scratch.blk.resize_for_overwrite(n);
    opt_scratch.bs.resize_for_overwrite(n);
    opt_scratch.be.resize_for_overwrite(n);
    opt_scratch.s0.resize_for_overwrite(n);
    opt_scratch.s1.resize_for_overwrite(n);
    opt_scratch.in.resize_for_overwrite(n);
    opt_scratch.out.resize_for_overwrite(n);
    opt_scratch.use.resize_for_overwrite(n);
    opt_scratch.def.resize_for_overwrite(n);
    opt_scratch.lpos.assign(nl, 0);
}

/* live-after for every record; false if the control flow is not known */
static bool liveness(CodegenContext *e)
{
    const A64Record *in = e->records;
    uint32_t n = e->record_count, nb = 0;
    bool changed = false;

    grow(n + 1, e->label_count + 1);
    /*
	 * Each record's roles and registers; labels something jumps to (+ asm,
	 * label addresses), as the others (scopes, inlining) split nothing.
	 */
    {
        RecordRegisterMask *rr = opt_scratch.rr.data(),
                           *ww = opt_scratch.ww.data();
        uint16_t *rop = opt_scratch.ro.data();
        uint32_t *lpos = opt_scratch.lpos.data();

        for (uint32_t k = 0; k < n; k++) {
            const A64Record *i = &in[k];
            unsigned ro = roles(i), bk = bt[i->opcode];

            rop[k] = static_cast<uint16_t>(ro);
            rr[k] = reads(i, ro), ww[k] = writes(i, ro);
            if (bk == BrIndirect)
                return false;
            if (bk - BrUncond <= BrCond - BrUncond ||
                (i->opcode == A64OpLabel &&
                 (e->label_reference_counts[i->label] &
                  CODEGEN_LABEL_EXTERNAL)))
                lpos[i->label] = UINT32_MAX;
        }
    }
    for (uint32_t k = 0, prev = BrUncond; k < n; k++) {
        const A64Record *i = &in[k];

        if (prev != BrNone ||
            (i->opcode == A64OpLabel && opt_scratch.lpos[i->label])) {
            if (nb)
                opt_scratch.be[nb - 1] = k - 1;
            opt_scratch.bs[nb++] = k;
        }
        opt_scratch.blk[k] = nb - 1;
        if (i->opcode == A64OpLabel)
            opt_scratch.lpos[i->label] = nb; /* the label's block + 1 */
        prev = bt[i->opcode];
    }
    if (!n)
        return false;
    opt_scratch.be[nb - 1] = n - 1;
    for (uint32_t b = 0; b < nb; b++) {
        const A64Record *l = &in[opt_scratch.be[b]];
        int k = brkind(l);

        opt_scratch.s0[b] = opt_scratch.s1[b] = -1;
        if (k == BrNone || k == BrCond) {
            if (b + 1 < nb) {
                opt_scratch.s0[b] = static_cast<int32_t>(b) + 1;
            } else {
                opt_scratch.s0[b] = -1;
            }
        }
        if (k == BrUncond || k == BrCond) {
            if (opt_scratch.lpos[l->label] == UINT32_MAX)
                return false; /* a branch to a label not in the records */
            opt_scratch.s1[b] =
                static_cast<int32_t>(opt_scratch.lpos[l->label]) - 1;
        }
        {
            RecordRegisterMask use = 0, def = 0;
            const RecordRegisterMask *rr = opt_scratch.rr.data(),
                                     *ww = opt_scratch.ww.data();

            for (uint32_t j = opt_scratch.be[b] + 1; j-- > opt_scratch.bs[b];) {
                use = (use & ~ww[j]) | rr[j];
                def |= ww[j];
            }
            opt_scratch.use[b] = opt_scratch.in[b] = use,
            opt_scratch.def[b] = def;
        }
        opt_scratch.out[b] = 0;
    }
    /* a block entered from outside the records (a landing pad, a label whose address is taken)
       has no branch to it: what it reads is live wherever it may be entered, so after every
       block (an unwind leaves the callee-saved registers as the call's block had them) */
    RecordRegisterMask entered = 0;
    do {
        changed = false;
        for (uint32_t b = 0; b < nb; b++) {
            const A64Record *l = &in[opt_scratch.bs[b]];
            if (l->opcode == A64OpLabel &&
                (e->label_reference_counts[l->label] & CODEGEN_LABEL_EXTERNAL))
                entered |= opt_scratch.in[b];
        }
        for (uint32_t b = nb; b-- > 0;) {
            RecordRegisterMask o = entered, i = 0;

            if (b == nb - 1 && brkind(&in[opt_scratch.be[b]]) != BrUncond)
                o |= retreads; /* falls into the epilogue: the return value */
            if (opt_scratch.s0[b] >= 0)
                o |= opt_scratch.in[opt_scratch.s0[b]];
            if (opt_scratch.s1[b] >= 0)
                o |= opt_scratch.in[opt_scratch.s1[b]];
            i = opt_scratch.use[b] | (o & ~opt_scratch.def[b]);
            if (o != opt_scratch.out[b] || i != opt_scratch.in[b])
                changed = true;
            opt_scratch.out[b] = o, opt_scratch.in[b] = i;
        }
    } while (changed);
    for (uint32_t b = 0; b < nb; b++) {
        RecordRegisterMask l = opt_scratch.out[b], *la = opt_scratch.la.data();
        const RecordRegisterMask *rr = opt_scratch.rr.data(),
                                 *ww = opt_scratch.ww.data();

        for (uint32_t j = opt_scratch.be[b] + 1; j-- > opt_scratch.bs[b];) {
            la[j] = l;
            l = (l & ~ww[j]) | rr[j];
        }
    }
    return true;
}

/* replace reads of t by v in record j: false if t is read where it is also written */
static bool can_rewrite(const A64Record *i, unsigned ro, int t)
{
    if ((ro & RdR) && i->rd == t && (ro & RdW))
        return false; /* bfm t, ...: reads and writes rd */
    if ((ro & RnR) && i->rn == t && (ro & RnW))
        return false; /* writeback */
    if ((ro & RaR) && i->ra == t && (ro & RaW))
        return false;
    /* (an argument of a preserve_none function: the call names no register) */
    const bool jumps = (ro & OpTail) && i->condition >= 2 && i->size;
    return !((jumps || calls_preserve_none(i)) && (NONE_READ & RB(t)));
}

static void rewrite(A64Record *i, unsigned ro, int t, int v)
{
    if ((ro & RdR) && i->rd == t)
        i->rd = static_cast<uint8_t>(v);
    if ((ro & RnR) && i->rn == t)
        i->rn = static_cast<uint8_t>(v);
    if ((ro & RmR) && i->rm == t)
        i->rm = static_cast<uint8_t>(v);
    if ((ro & RaR) && i->ra == t)
        i->ra = static_cast<uint8_t>(v);
}

static bool is_copy(const A64Record *i)
{
    return i->opcode == A64OpMov && i->size == 1 && i->rd < 64 && i->rn < 64 &&
           i->rd != i->rn && (COPYOK & RB(i->rd)) && (COPYOK & RB(i->rn));
}

/* Operand policy for the shared transaction. Asm registers live in its text,
 * while tied read/write operands cannot be redirected independently.
 */
static bool a64_copy_rewrite(void *ctx, uint32_t j, uint8_t t, uint8_t v,
                             bool apply)
{
    auto *e = static_cast<CodegenContext *>(ctx);
    unsigned ro = opt_scratch.ro[j];

    if (!apply)
        return !(ro & OpAsm) && can_rewrite(&e->records[j], ro, t);
    rewrite(&e->records[j], ro, t, v);
    return true;
}

/* mov v, t at k with t dead after: the instruction that made t makes v */
static bool backward(CodegenContext *e, uint32_t k)
{
    A64Record *in = e->records;
    int v = in[k].rd, t = in[k].rn;
    uint32_t b = opt_scratch.blk[k];

    if (!(TEMPS & RB(t)) || (opt_scratch.la[k] & RB(t)))
        return false;
    for (uint32_t j = k; j-- > opt_scratch.bs[b];) {
        A64Record *i = &in[j];
        unsigned ro = 0;
        RecordRegisterMask r = 0, w = 0;

        if (i->opcode == DELETED)
            continue;
        ro = opt_scratch.ro[j];
        if (ro & (OpAll | OpCall))
            return false;
        r = opt_scratch.rr[j], w = opt_scratch.ww[j];
        if (w & RB(t)) {
            if (!(ro & RdW) || i->rd != t || (ro & (RdR | RaW | RnW)) ||
                (w & ~RB(t)))
                return false;
            if (w & RB(v))
                return false;
            i->rd = static_cast<uint8_t>(v);
            opt_scratch.ww[j] = RB(v);
            for (uint32_t q = j; q < k; q++)
                opt_scratch.la[q] |= RB(v);
            in[k].opcode = DELETED;
            return true;
        }
        if ((r & RB(t)) || ((r | w) & RB(v)))
            return false;
    }
    return false;
}

/* the clean-ups above; then the deleted records go */
/* ---------------- stack slots ---------------- */

/*
 * A cell is a frame range [off, off+size) of one slot() allocation (the
 * records' slot_tag) that every access reaches with an A64_OP_LD/A64_OP_ST of exactly
 * that range: no other access of the allocation overlaps it, nor does an
 * untagged one (volatile accesses stay untagged).  Another allocation at the
 * same offsets lives at another time.  Per block:
 *
 *   - a load whose value is still in a register (stored from it, or loaded
 *     into it, with the register not written since) becomes a mov or the
 *     load's extension of that register;
 *   - a store overwritten in the block before any load goes;
 *
 * and a cell that is never loaded loses all its stores.  If an address
 * points into the allocation (or just past its end: slot_tag_second) the cell is
 * escaped: a call, inline asm or a store elsewhere may write it (forwarding
 * stops there) and anything may read it (no store goes).  An untagged
 * address turns the pass off for the function.
 */
static thread_local struct {
    RecordSlotCells cells;
    common::vector<int32_t> rc; /* per record: its cell, or -1 */
    RecordSlotValues values;
} sl;

/* the load at i, its value taken from register r instead (the slot holds r's low bits) */
static void load_from_reg(A64Record *i, int r)
{
    int sz = i->size, ex = i->condition;
    A64Record n = {.rd = i->rd, .rn = static_cast<uint8_t>(r)};

    if (r == Zr) {
        n.opcode = A64OpMovi, n.size = 1, n.rn = 0, n.immediate = 0;
    } else if (sz == 3) {
        n.opcode = A64OpMov, n.size = 1;
    } else if (sz == 2 && ex != 1) {
        n.opcode = A64OpMov, n.size = 0; /* ldr w: zero-extended */
    } else {
        if (ex) {
            n.opcode = A64OpSbfm;
        } else {
            n.opcode = A64OpUbfm;
        }
        if (ex == 2) {
            n.size = 0;
        } else {
            n.size = 1;
        } /* 2: sign-extended into w */
        n.immediate = 0, n.shift = static_cast<uint8_t>(sz == 0   ? 7
                                                        : sz == 1 ? 15
                                                                  : 31);
    }
    *i = n;
}

static void slots(CodegenContext *e)
{
    A64Record *in = e->records;
    uint32_t n = e->record_count, na = e->slot_allocation_count + 1, ncell = 0,
             nb = 0, nst = 0;
    std::array<uint32_t, 32> ver = {0};
    uint32_t mver = 0; /* pointer/call memory version */
    RecordSlotCells *cells = &sl.cells;

    if (e->slot_allocation_count > 0xffff || !n ||
        !record_slot_begin(cells, na))
        return;
    for (const auto &entry : common::vspan(in, n)) {
        const A64Record *i = &entry;
        uint32_t id = 0;

        if (i->rn != A64RegisterFrame || i->opcode == DELETED)
            continue;
        id = slot_tag(i);
        if (i->opcode == A64OpLd || i->opcode == A64OpSt) {
            record_slot_collect(cells, id, i->immediate, 1u << i->size);
        } else if (i->opcode == A64OpLdf || i->opcode == A64OpStf) {
            /* an FP register's access: no value to track, so its object is one the pass leaves alone */
            record_slot_collect(cells, id, i->immediate, 1u << i->size);
            if (id)
                record_slot_escape(cells, id);
        } else {
            if (!id)
                return; /* an address vcc cannot place */
            record_slot_escape(cells, id);
            if (slot_tag_second(i) < na)
                record_slot_escape(cells, slot_tag_second(i));
        }
    }
    if (!record_slot_finish(cells))
        return;
    ncell = cells->count;
    sl.rc.resize_for_overwrite(n);
    for (uint32_t k = 0; k < n; k++) {
        const A64Record *i = &in[k];
        uint32_t id = 0, cell = 0;

        sl.rc[k] = -1;
        if (i->rn != A64RegisterFrame ||
            (i->opcode != A64OpLd && i->opcode != A64OpSt) ||
            !(id = slot_tag(i)))
            continue;
        cell = record_slot_find(cells, id, i->immediate, 1u << i->size);
        if (!(cells->flags[cell] & RecordSlotBad))
            sl.rc[k] = static_cast<int32_t>(cell);
    }
    if (!record_slot_values_begin(&sl.values, ncell))
        return;
    nb = opt_scratch.blk[n - 1] + 1;
    for (uint32_t b = 0; b < nb; b++) {
        uint32_t gen = b + 1;

        for (uint32_t k = opt_scratch.bs[b]; k <= opt_scratch.be[b]; k++) {
            A64Record *i = &in[k];
            int32_t ci = sl.rc[k];
            RecordSlotValue *a = nullptr;
            if (ci >= 0) {
                a = record_slot_value_get(&sl.values, static_cast<uint32_t>(ci),
                                          gen, i->opcode == A64OpLd);
            } else {
                a = nullptr;
            }
            bool esc = ci >= 0 && (cells->flags[ci] & RecordSlotEscaped);
            RecordRegisterMask w = 0;

            if (i->opcode == DELETED)
                continue;
            if (a && i->opcode == A64OpLd) {
                uint32_t version = 0;
                if (a->value < Zr) {
                    version = ver[a->value];
                } else {
                    version = a->version;
                }

                if (record_slot_value_is_available(a, version, mver, esc)) {
                    int r = static_cast<int>(a->value);

                    if (r != Zr)
                        for (uint32_t q = a->position; q < k; q++)
                            opt_scratch.la[q] |= RB(r);
                    a->position = k; /* (r is live up to here now) */
                    load_from_reg(i, r);
                    opt_scratch.ro[k] = static_cast<uint16_t>(roles(i));
                    opt_scratch.rr[k] = reads(i, opt_scratch.ro[k]);
                    sl.rc[k] = -1;
                    if (i->opcode == A64OpMov && i->size == 1 &&
                        i->rd == i->rn) {
                        i->opcode = DELETED;
                        continue;
                    }
                }
            }
            /* (a load made a mov writes the same register); OP_ALL may write any */
            w = (opt_scratch.rr[k] == GPRS ? GPRS : opt_scratch.ww[k]) & GPRS;
            for (; w; w &= w - 1)
                ver[static_cast<size_t>(std::countr_zero(w))]++;
            if (sl.rc[k] < 0) {
                if (i->opcode == A64OpSt || i->opcode == A64OpStx ||
                    i->opcode == A64OpStlo || i->opcode == A64OpStp ||
                    i->opcode == A64OpStf || i->opcode == A64OpBl ||
                    i->opcode == A64OpBlr || i->opcode == A64OpTlv ||
                    i->opcode == A64OpRaw || opt_scratch.rr[k] == GPRS)
                    mver++; /* may write an escaped cell */
                continue;
            }
            uint32_t version_2 = 0;
            if (i->rd == Zr) {
                version_2 = 0;
            } else {
                version_2 = ver[i->rd];
            }
            uint32_t overwritten = record_slot_value_note(
                a, i->opcode == A64OpLd, esc, i->rd, version_2, mver, k);

            if (i->opcode == A64OpSt)
                sl.rc[nst++] = static_cast<int32_t>(
                    k); /* rc of earlier records is done with */
            if (overwritten != RECORD_SLOT_NO_STORE)
                in[overwritten].opcode = DELETED;
        }
    }
    /* a cell no load reads: its stores go */
    for (uint32_t q = 0; q < nst; q++) {
        A64Record *i = &in[sl.rc[q]];
        uint32_t cell = slot_tag(i);

        if (i->opcode != A64OpSt)
            continue; /* (deleted meanwhile) */
        cell = record_slot_find(cells, cell, i->immediate, 1u << i->size);
        if (record_slot_value_is_dead(&sl.values, cell,
                                      cells->flags[cell] & RecordSlotEscaped))
            i->opcode = DELETED;
    }
}

/* ---------------- known extensions ---------------- */

/*
 * Forward over the blocks, meeting at joins, per register: z, the value
 * fits in its low z bits (the rest are zero), and s, it is the sign
 * extension of its low s bits (64: nothing known).  A zero or sign
 * extension (ubfm/sbfm #0, a 32-bit mov, an and with a low mask) of a
 * register that already has that form becomes a 64-bit mov, which the copy
 * clean-ups then remove: the emitter keeps every value extended to 64 bits
 * after each load, compare and 32-bit operation, often twice.
 *
 * Only x0-x15 and x19-x28 carry facts (x16/x17 are the printer's and the
 * linker's scratch).  A function's entry, a block nothing branches to and a
 * label that inline asm or a label address may reach (CODEGEN_LABEL_EXTERNAL) start
 * with nothing known.
 */
static constexpr auto XU = 64;
struct Xf {
    uint8_t z[64];
}; /* z[r], then s[r] at z[32 + r] */
#define XS(f) ((f)->z + 32)

static thread_local struct {
    common::vector<Xf> in; /* per block */
    common::vector<uint8_t>
        vis; /* per block: 0 in not set, 1 set, 2 changed since the block was gone through */
    common::vector<uint8_t> red; /* per record: a redundant extension */
} xf;

static inline unsigned xz(const Xf *f, int r)
{
    if (r == Zr) {
        return 0;
    }
    if (r < 31) {
        return f->z[static_cast<size_t>(r)];
    }
    return static_cast<unsigned int>(XU);
}
static inline unsigned xs(const Xf *f, int r)
{
    if (r == Zr) {
        return 1;
    }
    if (r < 31) {
        return XS(f)[r];
    }
    return static_cast<unsigned int>(XU);
}
static inline unsigned umin(unsigned a, unsigned b)
{
    if (a < b) {
        return a;
    }
    return b;
}
static inline unsigned umax(unsigned a, unsigned b)
{
    if (a > b) {
        return a;
    }
    return b;
}
static inline unsigned zbits(uint64_t v)
{
    if (v) {
        return 64 - static_cast<unsigned>(std::countl_zero(v));
    }
    return 0;
}
static inline unsigned sbits(int64_t v)
{
    /* the bits that are not copies of the sign bit, the sign bit included:
       64 less the redundant sign bits (__builtin_clrsbll) */
    return 65 - static_cast<unsigned>(
                    std::countl_zero(static_cast<uint64_t>(v ^ (v >> 63))));
}

/* the record's result: its z and s, or false if nothing is known of it */
static bool xresult(const Xf *f, const A64Record *i, unsigned *zo, unsigned *so)
{
    int rn = i->rn, rm = i->rm, x = i->size;
    unsigned z = XU, s = XU, w = x ? 64 : 32;
    unsigned zn = xz(f, rn), sn = xs(f, rn);

    switch (i->opcode) {
    case A64OpLd:
    case A64OpLdx:
    case A64OpLdlo:
        if (i->size == 3)
            return false;
        if (i->condition == 0)
            z = 8u << i->size;
        else if (i->condition == 1)
            s = 8u << i->size;
        else
            z = 32; /* sign-extended into w */
        goto done;
    case A64OpMovi: {
        uint64_t v = 0;
        if (x) {
            v = static_cast<uint64_t>(i->immediate);
        } else {
            v = static_cast<uint32_t>(i->immediate);
        }

        z = zbits(v), s = sbits(static_cast<int64_t>(v));
        goto done;
    }
    case A64OpMov:
        z = zn, s = sn;
        break;
    case A64OpCsinc:
        if (rn != Zr || rm != Zr) {
            if (x) {
                return false;
            }
            return (*zo = 32, *so = 33, true);
        }
        z = 1; /* cset */
        break;
    case A64OpCsinv:
        if (rn != Zr || rm != Zr) {
            if (x) {
                return false;
            }
            return (*zo = 32, *so = 33, true);
        }
        s = 1; /* csetm */
        break;
    case A64OpCsel:
        z = umax(zn, xz(f, rm)), s = umax(sn, xs(f, rm));
        break;
    case A64OpUbfm: {
        unsigned r = static_cast<unsigned>(i->immediate), h = i->shift;

        if (h >= r) /* bits r..h to 0 (lsr, ubfx) */
            z = umin(h - r + 1, zn > r ? zn - r : 0);
        else /* bits 0..h to w-r (lsl, ubfiz) */
            z = umin(h + 1, zn) + (w - r);
        break;
    }
    case A64OpSbfm: {
        unsigned r = static_cast<unsigned>(i->immediate), h = i->shift;

        if (r == 0) { /* sxt: bits 0..h */
            if (zn < h + 1)
                z = zn;
            else if (x)
                s = umin(h + 1, sn);
        } else if (h == w - 1) { /* asr */
            if (zn < w)          /* (not negative in w bits: an lsr) */
            {
                if (zn > r) {
                    z = zn - r;
                } else {
                    z = 0;
                }
            } else if (x) {
                if (sn > r) {
                    s = sn - r;
                } else {
                    s = 1;
                }
            }
        }
        break;
    }
    case A64OpAndi: {
        uint64_t v = 0;
        if (x) {
            v = static_cast<uint64_t>(i->immediate);
        } else {
            v = static_cast<uint32_t>(i->immediate);
        }

        z = umin(zn, zbits(v));
        if (x && static_cast<int64_t>(v) < 0 && zbits(~v) < sn)
            s = sn; /* the mask keeps every bit from the sign up */
        break;
    }
    case A64OpAnd:
    case A64OpOrr:
    case A64OpEor:
        if (i->shift)
            break;
        if (i->opcode == A64OpAnd)
            z = umin(zn, xz(f, rm));
        else
            z = umax(zn, xz(f, rm));
        s = umax(sn, xs(f, rm));
        break;
    case A64OpOrri:
    case A64OpEori: {
        uint64_t v = 0;
        if (x) {
            v = static_cast<uint64_t>(i->immediate);
        } else {
            v = static_cast<uint32_t>(i->immediate);
        }

        z = umax(zn, zbits(v)), s = umax(sn, sbits(static_cast<int64_t>(v)));
        break;
    }
    case A64OpAdd:
        if (i->shift ||
            i->condition) /* (shifted, or rm extended, cond 8 + option: nothing known) */
            break;
        {
            unsigned a = umax(zn, xz(f, rm)), b = umax(sn, xs(f, rm));

            z = a < XU ? a + 1 : XU, s = b < XU ? b + 1 : XU;
        }
        break;
    case A64OpAddi:
    case A64OpSubi: {
        int64_t v = i->immediate;

        if (v == INT64_MIN)
            break;
        if (i->opcode == A64OpSubi)
            v = -v;
        if (v >= 0) {
            unsigned a = umax(zn, zbits(static_cast<uint64_t>(v)));

            if (a < XU) {
                z = a + 1;
            } else {
                z = static_cast<unsigned int>(XU);
            }
        }
        if (x) {
            unsigned b = umax(sn, sbits(v));

            if (b < XU) {
                s = b + 1;
            } else {
                s = static_cast<unsigned int>(XU);
            }
        }
        break;
    }
    case A64OpLsrv:
        z = zn;
        break;
    case A64OpAsrv:
        z = zn;
        if (x)
            s = sn;
        break;
    case A64OpUdiv:
        z = zn;
        break;
    case A64OpClz:
    case A64OpCls:
        z = 7;
        break;
    default:
        if (x || i->opcode == A64OpAdrp || i->opcode == A64OpAdr ||
            i->opcode == A64OpLdgot || i->opcode == A64OpMrs ||
            i->opcode == A64OpRaw)
            return false;
        break; /* another 32-bit operation: its upper half is zero */
    }
    /*
	 * A 32-bit operation zero-extends its result.  The rules above are on
	 * 64-bit values; where the inputs fit in 32 bits and the result does too
	 * they hold for the 32-bit operation, and otherwise the cap does.
	 */
    if (!x) {
        z = umin(z, 32);
        s = XU;
    }
done:
    z = std::min<unsigned int>(z, XU);
    s = std::min<unsigned int>(s, XU);
    if (z < XU && s > z + 1)
        s = z + 1;
    *zo = z, *so = s;
    return true;
}

/* the extension at i is a copy of its source: rn then holds the result */
static bool xredundant(const Xf *f, const A64Record *i)
{
    int rn = i->rn;
    unsigned zn = xz(f, rn), sn = xs(f, rn);

    if (rn >= 31)
        return false;
    switch (i->opcode) {
    case A64OpUbfm:
        return i->immediate == 0 && zn <= static_cast<unsigned>(i->shift) + 1u;
    case A64OpSbfm:
        return i->immediate == 0 &&
               (zn < static_cast<unsigned>(i->shift) + 1u ||
                (i->size && sn <= static_cast<unsigned>(i->shift) + 1u));
    case A64OpMov:
        return !i->size && zn <= 32;
    case A64OpAndi: {
        uint64_t v = 0;
        if (i->size) {
            v = static_cast<uint64_t>(i->immediate);
        } else {
            v = static_cast<uint32_t>(i->immediate);
        }
        uint64_t lo = 0;
        if (zn >= 64) {
            lo = ~0ull;
        } else {
            lo = (1ull << zn) - 1;
        }

        return zn <= (i->size ? 64u : 32u) && (v & lo) == lo;
    }
    default:
        return false;
    }
}

static inline void xkill(Xf *f, RecordRegisterMask w)
{
    for (w &= COPYOK; w; w &= w - 1) {
        int r = std::countr_zero(w);

        f->z[r] = XS(f)[r] = XU;
    }
}

/*
 * The block's records over f.  red: per record, whether its extension is a
 * copy given f.  Facts only ever grow weaker, and a block's last visit is
 * with its final in, so that visit's answer stands.
 */
static void xblock(CodegenContext *e, uint32_t b, Xf *f, uint8_t *red)
{
    const A64Record *in = e->records;

    for (uint32_t k = opt_scratch.bs[b]; k <= opt_scratch.be[b]; k++) {
        const A64Record *i = &in[k];
        unsigned z = 0, s = 0;
        int rd = i->rd;

        if (i->opcode == DELETED)
            continue;
        if (opt_scratch.rr[k] == GPRS) { /* OP_ALL */
            memset(f, XU, sizeof(*f));
            continue;
        }
        if (!opt_scratch.ww[k])
            continue;
        if (xt[i->opcode])
            red[k] = static_cast<uint8_t>(xredundant(f, i));
        if (opt_scratch.ww[k] == RB(rd) && rd < 31 && (COPYOK & RB(rd)) &&
            xresult(f, i, &z, &s)) {
            f->z[rd] = static_cast<uint8_t>(z),
            XS(f)[rd] = static_cast<uint8_t>(s);
            continue;
        }
        xkill(f, opt_scratch.ww[k]);
    }
}

static void exts(CodegenContext *e)
{
    uint32_t n = e->record_count, nb = opt_scratch.blk[n - 1] + 1;
    Xf f;
    bool changed = false;
    uint32_t nc = 0;

    for (const auto &entry : common::vspan(e->records, n)) {
        const A64Record *i = &entry;

        nc += xt[i->opcode] &&
              (i->opcode == A64OpAndi ||
               (i->opcode == A64OpMov ? !i->size : !i->immediate));
    }
    if (!nc)
        return; /* no extension to find redundant */
    xf.in.resize_for_overwrite(nb);
    xf.vis.resize_for_overwrite(nb);
    xf.red.assign(n, 0);
    for (uint32_t b = 0; b < nb; b++) {
        const A64Record *l = &e->records[opt_scratch.bs[b]];

        if (b == 0 ||
            (l->opcode == A64OpLabel &&
             (e->label_reference_counts[l->label] & CODEGEN_LABEL_EXTERNAL))) {
            xf.vis[b] = 2;
        } else {
            xf.vis[b] = 0;
        }
        if (xf.vis[b])
            memset(&xf.in[b], XU, sizeof(Xf));
    }
    /*
	 * In order, but a back edge that weakens its target goes back there at
	 * once: what follows a loop is first gone through once the loop is
	 * settled (one visit, not one per round).
	 */
    do {
        changed = false;
        for (uint32_t b = 0; b < nb; b++) {
            uint32_t back = UINT32_MAX;

            if (xf.vis[b] != 2)
                continue;
            xf.vis[b] = 1;
            f = xf.in[b];
            xblock(e, b, &f, xf.red.data());
            for (int q = 0; q < 2; q++) {
                int32_t sb = 0;
                if (q) {
                    sb = opt_scratch.s1[b];
                } else {
                    sb = opt_scratch.s0[b];
                }
                Xf *t = nullptr;

                if (sb < 0)
                    continue;
                t = &xf.in[sb];
                if (!xf.vis[sb]) {
                    *t = f, xf.vis[sb] = 2;
                    if (static_cast<uint32_t>(sb) <= b &&
                        static_cast<uint32_t>(sb) < back)
                        back = static_cast<uint32_t>(sb);
                    continue;
                }
                {
                    uint8_t up = 0, *tz = t->z,
                            *fz = f.z; /* (z then s: 64 bytes, vectorized) */

                    for (int r = 0; r < 64; r++) {
                        uint8_t v = 0;
                        if (fz[r] > tz[r]) {
                            v = fz[r];
                        } else {
                            v = tz[r];
                        }

                        up |= v ^ tz[r];
                        tz[r] = v;
                    }
                    if (up) {
                        xf.vis[sb] = 2;
                        if (static_cast<uint32_t>(sb) <= b &&
                            static_cast<uint32_t>(sb) < back)
                            back = static_cast<uint32_t>(sb);
                    }
                }
            }
            if (back != UINT32_MAX)
                b = back - 1, changed = true; /* (b++: back) */
        }
    } while (changed);
    for (uint32_t k = 0; k < n; k++)
        if (xf.red[k]) {
            A64Record *i = &e->records[k];

            if (i->rd == i->rn) {
                i->opcode = static_cast<uint8_t>(DELETED);
            } else {
                i->opcode = A64OpMov;
            }
            i->size = 1;
        }
}

/* ---------------- dead results ---------------- */

/* an instruction with no effect but its rd (no flags, memory, traps) */
static bool pure(const A64Record *i)
{
    switch (i->opcode) {
    case A64OpAdd:
    case A64OpSub:
    case A64OpAnd:
    case A64OpOrr:
    case A64OpEor:
    case A64OpBic:
    case A64OpOrn:
    case A64OpEon:
    case A64OpBics:
    case A64OpAdc:
    case A64OpSbc:
    case A64OpAddi:
    case A64OpSubi:
    case A64OpAndi:
    case A64OpOrri:
    case A64OpEori:
    case A64OpMovi:
    case A64OpMov:
    case A64OpMadd:
    case A64OpMsub:
    case A64OpSmaddl:
    case A64OpUmaddl:
    case A64OpSdiv:
    case A64OpUdiv:
    case A64OpSmulh:
    case A64OpUmulh:
    case A64OpLslv:
    case A64OpLsrv:
    case A64OpAsrv:
    case A64OpSbfm:
    case A64OpUbfm:
    case A64OpBfm:
    case A64OpCsel:
    case A64OpCsinc:
    case A64OpCsinv:
    case A64OpCsneg:
    case A64OpClz:
    case A64OpCls:
    case A64OpRbit:
    case A64OpRev:
    case A64OpRev16:
    case A64OpRev32:
    case A64OpAdrp:
    case A64OpAddlo:
    case A64OpLdgot:
    case A64OpAdr:
        return true;
    case A64OpLd: /* a stack slot vcc placed (volatile ones are untagged) */
        return i->rn == A64RegisterFrame && slot_tag(i);
    default:
        return false;
    }
}

/*
 * Backward over each block from its live-out (still an over-approximation
 * after the rewrites, which only add reads inside a block): a pure
 * instruction whose rd is dead goes, so chains of them go together.  Reads
 * and writes are taken afresh, as the rewrites changed the records.
 */
static void dead(CodegenContext *e)
{
    A64Record *in = e->records;
    uint32_t nb = opt_scratch.blk[e->record_count - 1] + 1;

    for (uint32_t b = 0; b < nb; b++) {
        RecordRegisterMask live = opt_scratch.out[b];

        if (b == nb - 1 && brkind(&in[opt_scratch.be[b]]) != BrUncond)
            live |= retreads;
        for (uint32_t k = opt_scratch.be[b] + 1; k-- > opt_scratch.bs[b];) {
            A64Record *i = &in[k];

            if (i->opcode == DELETED)
                continue;
            if (i->rd < 29 && !(live & RB(i->rd)) && pure(i)) {
                i->opcode = DELETED;
                continue;
            }
            live = (live & ~opt_scratch.ww[k]) | opt_scratch.rr[k];
        }
    }
}

/*
 * For the frame, after the clean-ups: the registers the records read or
 * write (inline asm: what it writes, and its reads but x18/x29/x30, which
 * every asm lists).  *fl: OPF_ALL a record may touch any register,
 * OPF_CALL a call, OPF_FRAME a frame slot is referenced.
 */
/*
 * The general registers an encoded instruction may name, for the frame decision: of a load or a
 * store, every register field read as a general register (a vector register's number then counts as
 * the general one's: more is kept, never less).  False when the word may do more than that: a
 * branch, a call, an exception, or a field 31 that can mean sp.
 */
bool a64_word_registers(uint32_t w, RecordRegisterMask *m)
{
    unsigned d = w & 31, n = w >> 5 & 31, a = w >> 10 & 31, x = w >> 16 & 31;
    bool fp = (w >> 25 & 7) ==
              7; /* scalar FP and Advanced SIMD data processing: 31 is v31 */

    *m = 0;
    if ((w >> 26 & 7) == 5) { /* branches, exceptions, system */
        if ((w & 0xfffff01fu) == 0xd503201fu ||
            (w & 0xfffff01fu) == 0xd503301fu)
            return true; /* hints and barriers: no register */
        if ((w & 0xffc00000u) != 0xd5000000u)
            return false;
        if (d < 31) {
            *m = RB(d);
        } else {
            *m = 0;
        } /* msr/mrs/sys: Rt */
        return true;
    }
    /* ldr and str of a z or p register: the base alone is a general one */
    if ((w & 0x9fc0a000u) == 0x85800000u && n < 31) {
        *m = RB(n);
        return true;
    }
    if (fp) {
        /* between the two kinds of registers: fmov, scvtf, fcvtzs and their like, and dup, ins, umov
           and smov; the others name vector registers alone */
        const bool converts = (w & 0x7f20fc00u) == 0x1e200000u ||
                              (w & 0x7f200000u) == 0x1e000000u;
        const bool copies = (w & 0x9fe08400u) == 0x0e000400u;
        if (converts || copies)
            *m = (d < 31 ? RB(d) : 0) | (n < 31 ? RB(n) : 0);
        return true;
    }
    /* ldr and str of one float or vector register: the base, and the index where there is one */
    if ((w & 0x3c000000u) == 0x3c000000u && n != 31) {
        *m = RB(n);
        if ((w & 0x01200c00u) == 0x00200800u && x < 31)
            *m |= RB(x);
        return true;
    }
    if (d == 31 || n == 31)
        return false;
    *m = (d < 31 ? RB(d) : 0) | (n < 31 ? RB(n) : 0) | (a < 31 ? RB(a) : 0) |
         (x < 31 ? RB(x) : 0);
    return true;
}

bool a64_record_registers(const A64Record &i, RecordRegisters *registers)
{
    const unsigned ro = roles(&i);

    if ((ro & OP_SLOW) || brkind(&i) != BrNone || i.opcode == A64OpLabel)
        return false;
    registers->read |= reads(&i, ro);
    registers->written |= writes(&i, ro);
    return true;
}

uint64_t a64_registers_used(CodegenContext *e, unsigned *fl)
{
    const A64Record *in = e->records;
    RecordRegisterMask u = 0;
    unsigned f = 0;

    rawp = e->raw.p;
    for (const auto &entry : common::vspan(in, e->record_count)) {
        const A64Record *i = &entry;
        unsigned ro = 0;
        RecordRegisterMask r = 0, w = 0;

        if (i->opcode ==
            A64OpJt) { /* (OP_ALL for the clean-ups, which do not follow it; its registers are known) */
            u |= rbt[i->rd] | RB(16) | RB(17);
            continue;
        }
        if (i->opcode == A64OpWord &&
            a64_word_registers(static_cast<uint32_t>(i->immediate), &r)) {
            u |=
                r; /* (VIR's lowering: FP, vector and system instructions with their registers in them) */
            continue;
        }
        ro = roles(i);
        r = reads(i, ro);
        w = writes(i, ro);
        if (ro & OpAll)
            f |= OpfAll;
        if (ro & OpCall)
            f |= OpfCall,
                w &=
                ~CALLW; /* (a call's own clobbers are not the function's) */
        if (ro & OpAsm)
            r &= ~(RB(18) | RB(29) | RB(30));
        if (i->rn == A64RegisterFrame)
            f |= OpfFrame;
        u |= r | w;
    }
    *fl = f;
    return u;
}

/*
 * Shrink-wrapping: the first n records can run in front of the prologue.  They call
 * nothing, name no frame slot, and neither read nor write x19-x30 (a callee-saved register
 * would be written before it is saved, lr and the frame pointer are the caller's).  Their
 * returns and sibling calls are marked (A64_OP_TAIL.sh).  (x19-x28 are a preserve_none
 * function's to write.)
 */
bool a64_function_is_frameless(CodegenContext *e, uint32_t n)
{
    const RecordRegisterMask kept =
        RB(31) - (e->function_is_preserve_none ? RB(29) : RB(19));
    const A64Record *in = e->records;

    rawp = e->raw.p;
    for (const auto &entry : common::vspan(in, n)) {
        const A64Record *i = &entry;
        unsigned ro = 0;
        RecordRegisterMask r = 0;

        if (i->opcode == A64OpJt)
            continue; /* (its index is not callee-saved: the registers before it are checked) */
        if (i->opcode == A64OpWord) {
            if (!a64_word_registers(static_cast<uint32_t>(i->immediate), &r) ||
                (r & kept))
                return false;
            continue;
        }
        ro = roles(i);
        if ((ro & (OpAll | OpCall | OpAsm | OpTlv)) ||
            i->rn == A64RegisterFrame || i->rn == Sp || i->rd == Sp)
            return false;
        if (i->opcode == A64OpTail && i->condition >= 2 && !i->shift)
            return false;
        if ((reads(i, ro) | writes(i, ro)) & kept)
            return false;
    }
    return true;
}

/* ---------------- operand folding (VIR's lowering) ---------------- */

/*
 * A shift, extension, address sum or product whose only reader is the next use of
 * its register in the block becomes part of that reader, as LLVM selects: shifted
 * and extended operands of add/sub/logical ops, register-offset loads and stores,
 * madd/msub/smaddl/umaddl, ubfx/sbfx/ubfiz/sbfiz.  The definition d goes when its
 * register is read by nothing else up to the reader k and is dead after it, and no
 * record between writes what d read.
 */
static constexpr int FdNone = 0, FdLsl = 1, FdLsr = 2, FdAsr = 3, FdExt = 4;
struct Fdef {
    int kind, src, sh, opt, bits;
}; /* FD_EXT: option (0-7), then << sh; bits: field */

static Fdef fclass(const A64Record *d)
{
    int w = d->size ? 64 : 32, r = static_cast<int>(d->immediate), s = d->shift;

    if (d->opcode == A64OpUbfm && s != w - 1 && r == (s + 1) % w)
        return VCC_LITERAL(Fdef, FdLsl, d->rn, w - 1 - s, 0, 0);
    if ((d->opcode == A64OpUbfm || d->opcode == A64OpSbfm) && s == w - 1 &&
        r > 0)
        return VCC_LITERAL(Fdef, d->opcode == A64OpUbfm ? FdLsr : FdAsr, d->rn,
                           r, 0, 0);
    if ((d->opcode == A64OpUbfm || d->opcode == A64OpSbfm) &&
        (s == 7 || s == 15 || (s == 31 && d->size))) {
        int sg = d->opcode == A64OpSbfm ? 4 : 0, o = sg | (s == 7    ? 0
                                                           : s == 15 ? 1
                                                                     : 2);

        if (r == 0)
            return VCC_LITERAL(Fdef, FdExt, d->rn, 0, o, s + 1);
        if (r > s && w - r <= 4) /* sbfiz/ubfiz: the field moved up by w - r */
            return VCC_LITERAL(Fdef, FdExt, d->rn, w - r, o, s + 1);
    }
    if (d->opcode == A64OpMov && !d->size && d->rn < 31)
        return VCC_LITERAL(Fdef, FdExt, d->rn, 0, 2, 32);
    if (d->opcode == A64OpAndi &&
        (d->immediate == 0xff || d->immediate == 0xffff))
        return VCC_LITERAL(Fdef, FdExt, d->rn, 0, d->immediate == 0xff ? 0 : 1,
                           d->immediate == 0xff ? 8 : 16);
    return VCC_LITERAL(Fdef, FdNone, 0, 0, 0, 0);
}

/* x16/x17 are written by records that do not say so (an immediate or an offset that does
 * not encode is built in x17, a far branch or a table goes through x16): a value in one
 * of them is only known to stay there across records that are one plain instruction */
#define FSCR (RB(16) | RB(17))

/* record i is one instruction of exactly its own registers: it cannot rebuild x16/x17 */
static bool fplain(const A64Record *i)
{
    switch (i->opcode) {
    case A64OpAdd:
    case A64OpSub:
    case A64OpAdds:
    case A64OpSubs:
    case A64OpAnd:
    case A64OpOrr:
    case A64OpEor:
    case A64OpAnds:
    case A64OpBic:
    case A64OpOrn:
    case A64OpEon:
    case A64OpBics:
    case A64OpAdc:
    case A64OpSbc:
    case A64OpAdcs:
    case A64OpSbcs:
    case A64OpMov:
    case A64OpMadd:
    case A64OpMsub:
    case A64OpSmaddl:
    case A64OpUmaddl:
    case A64OpSdiv:
    case A64OpUdiv:
    case A64OpSmulh:
    case A64OpUmulh:
    case A64OpLslv:
    case A64OpLsrv:
    case A64OpAsrv:
    case A64OpSbfm:
    case A64OpUbfm:
    case A64OpBfm:
    case A64OpCsel:
    case A64OpCsinc:
    case A64OpCsinv:
    case A64OpCsneg:
    case A64OpClz:
    case A64OpCls:
    case A64OpRbit:
    case A64OpRev:
    case A64OpRev16:
    case A64OpRev32:
    case A64OpLdx:
    case A64OpStx:
    case A64OpMovi:
    case A64OpLabel:
        return i->rn < 32 && i->rd < 32;
    case A64OpAddi:
    case A64OpSubi:
    case A64OpAddsi:
    case A64OpSubsi:
        return i->rn < 32 && i->rd < 32 && i->immediate > -4096 &&
               i->immediate < 4096;
    case A64OpLd:
    case A64OpSt: /* (an offset both the scaled and the unscaled form reach whatever the size) */
        return i->rn < 32 && i->immediate >= 0 && i->immediate < 256;
    default:
        return false;
    }
}

/* the record defining register r for reader k: none read r between, it is dead after k */
static int32_t fdefof(CodegenContext *e, uint32_t k, int r)
{
    const A64Record *in = e->records;
    uint32_t lo = opt_scratch.bs[opt_scratch.blk[k]], n = 0;
    bool scr = false; /* a record between may have rebuilt x16/x17 */

    if (r >= 29 ||
        ((opt_scratch.la[k] & RB(r)) && !(opt_scratch.ww[k] & RB(r))))
        return -1;
    for (uint32_t j = k; j-- > lo && n < 32;) {
        if (in[j].opcode == DELETED)
            continue;
        n++;
        if (opt_scratch.ro[j] & OP_SLOW)
            return -1;
        if (opt_scratch.ww[j] & RB(r)) {
            if (opt_scratch.ww[j] == RB(r) && (!scr || !(RB(r) & FSCR))) {
                return static_cast<int32_t>(j);
            }
            return -1;
        }
        if (opt_scratch.rr[j] & RB(r))
            return -1;
        scr |= !fplain(&in[j]);
    }
    return -1;
}

/* the record last writing r before k in its block (a constant's MOVI), whoever else reads r */
static const A64Record *fwriter(CodegenContext *e, uint32_t k, int r)
{
    uint32_t lo = opt_scratch.bs[opt_scratch.blk[k]], n = 0;
    bool scr = false;

    for (uint32_t j = k; j-- > lo && n < 32;) { /* (bounded, as fdefof) */
        if (e->records[j].opcode == DELETED)
            continue;
        n++;
        if (opt_scratch.ro[j] & OP_SLOW)
            return nullptr;
        if (opt_scratch.ww[j] & RB(r)) {
            if (!scr || !(RB(r) & FSCR)) {
                return &e->records[j];
            }
            return nullptr;
        }
        scr |= !fplain(&e->records[j]);
    }
    return nullptr;
}

/* d's reads are still there at k */
static bool fkept(CodegenContext *e, uint32_t d, uint32_t k,
                  RecordRegisterMask src)
{
    for (uint32_t j = d + 1; j < k; j++)
        if (e->records[j].opcode != DELETED &&
            ((opt_scratch.ww[j] & src) ||
             ((src & FSCR) && !fplain(&e->records[j]))))
            return false;
    return true;
}

static void fdone(CodegenContext *e, uint32_t d, uint32_t k)
{
    A64Record *in = e->records;
    RecordRegisterMask src = opt_scratch.rr[d];

    in[d].opcode = DELETED;
    opt_scratch.rr[d] = opt_scratch.ww[d] = 0;
    opt_scratch.ro[k] = static_cast<uint16_t>(roles(&in[k]));
    opt_scratch.rr[k] = reads(&in[k], opt_scratch.ro[k]);
    for (uint32_t j = d; j < k; j++)
        opt_scratch.la[j] |= src;
}

static inline bool fgpr(int r)
{
    return r < 31;
}

/* the instruction that is `opcode` with the complement of its second operand; A64OpLabel: there is none */
static uint8_t with_complement(unsigned opcode)
{
    switch (opcode) {
    case A64OpAnd:
        return A64OpBic;
    case A64OpOrr:
        return A64OpOrn;
    case A64OpEor:
        return A64OpEon;
    case A64OpAnds:
        return A64OpBics;
    default:
        return A64OpLabel;
    }
}

/* reader k: one fold, true if it changed (k is looked at again) */
static bool fold1(CodegenContext *e, uint32_t k)
{
    A64Record *in = e->records, *i = &in[k];
    int32_t d = 0;
    int w = 0;
    if (i->size) {
        w = 64;
    } else {
        w = 32;
    }

    switch (i->opcode) {
    case A64OpAdd:
    case A64OpSub:
    case A64OpAdds:
    case A64OpSubs:
    case A64OpAnd:
    case A64OpOrr:
    case A64OpEor:
    case A64OpAnds:
    case A64OpBic:
    case A64OpOrn:
    case A64OpEon:
    case A64OpBics: {
        bool as = i->opcode <= A64OpSubs,
             comm = i->opcode == A64OpAdd || i->opcode == A64OpAdds ||
                    i->opcode == A64OpAnd || i->opcode == A64OpOrr ||
                    i->opcode == A64OpEor || i->opcode == A64OpAnds;

        if (i->shift || i->condition || i->rd >= 32 || i->rn >= 32 ||
            i->rn == i->rm)
            return false;
        for (int side = 0; side < 2; side++) {
            int r = 0;
            if (side) {
                r = static_cast<int>(i->rn);
            } else {
                r = static_cast<int>(i->rm);
            }

            if (side && !comm)
                break;
            if ((d = fdefof(e, k, r)) < 0)
                continue;
            const A64Record *di = &in[d];
            Fdef f = fclass(di);

            /* a complement: bic, orn, eon, bics, with its shift.  (Of a word, its upper half is zero: for a
               reader of words alone) */
            if (di->opcode == A64OpOrn && di->rn == Zr && fgpr(di->rm) &&
                (di->size == i->size || (di->size && !di->shift)) &&
                with_complement(i->opcode) != A64OpLabel &&
                fkept(e, static_cast<uint32_t>(d), k, RB(di->rm))) {
                if (side)
                    i->rn = i->rm;
                i->opcode = with_complement(i->opcode);
                i->rm = di->rm;
                i->condition = di->condition;
                i->shift = di->shift;
                fdone(e, static_cast<uint32_t>(d), k);
                return true;
            }

            /* madd/msub: the product's register read once */
            if ((di->opcode == A64OpMadd || di->opcode == A64OpSmaddl ||
                 di->opcode == A64OpUmaddl) &&
                di->ra == Zr &&
                (di->opcode == A64OpMadd ? di->size == i->size : i->size) &&
                (i->opcode == A64OpAdd || (i->opcode == A64OpSub && !side))) {
                int a = 0;
                if (side) {
                    a = static_cast<int>(i->rm);
                } else {
                    a = static_cast<int>(i->rn);
                }

                if (a >= 31 && a != Zr)
                    continue;
                if (!fkept(e, static_cast<uint32_t>(d), k,
                           RB(di->rn) | RB(di->rm)))
                    continue;
                if (di->opcode != A64OpMadd && i->opcode == A64OpSub)
                    continue;
                *i = VCC_LITERAL(
                    A64Record,
                    .opcode =
                        (uint8_t)(di->opcode == A64OpMadd
                                      ? (i->opcode == A64OpAdd
                                             ? static_cast<uint8_t>(A64OpMadd)
                                             : static_cast<uint8_t>(A64OpMsub))
                                      : di->opcode),
                    .size = i->size, .rd = i->rd, .rn = di->rn, .rm = di->rm,
                    .ra = (uint8_t)a);
                fdone(e, static_cast<uint32_t>(d), k);
                return true;
            }
            /* (an extension into w that zero-extends serves an x reader too) */
            if (f.kind == FdNone || !fgpr(f.src) ||
                !fkept(e, static_cast<uint32_t>(d), k, RB(f.src)) ||
                (di->size != i->size &&
                 (f.kind != FdExt || di->size || (f.opt & 4))))
                continue;
            if (f.kind == FdExt) {
                /* extended register: add/sub only; zr as rn (or rd without flags) would be sp */
                if (!as || f.sh > 4 || i->rn == Zr ||
                    (i->rd == Zr &&
                     (i->opcode == A64OpAdd || i->opcode == A64OpSub)) ||
                    (!i->size && (f.opt & 3) == 2) ||
                    (side && i->opcode != A64OpAdd && i->opcode != A64OpAdds))
                    continue;
                if (side)
                    i->rn = i->rm;
                i->rm = static_cast<uint8_t>(f.src);
                i->condition = static_cast<uint8_t>(8 + f.opt);
                i->shift = static_cast<uint8_t>(f.sh);
            } else {
                if (side)
                    i->rn = i->rm;
                i->rm = static_cast<uint8_t>(f.src);
                i->condition = static_cast<uint8_t>(f.kind - FdLsl);
                i->shift = static_cast<uint8_t>(f.sh);
            }
            fdone(e, static_cast<uint32_t>(d), k);
            return true;
        }
        return false;
    }
    case A64OpLd:
    case A64OpSt: {
        int r = i->rn;

        if (i->immediate || (i->opcode == A64OpSt && i->rd == r) ||
            (d = fdefof(e, k, r)) < 0)
            return false;
        const A64Record *di = &in[d];
        int ix = 0;

        if (di->opcode != A64OpAdd || !di->size || di->rd >= 31 ||
            di->rn >= 31 || !fgpr(di->rm) ||
            (di->shift && di->shift != i->size))
            return false;
        if (di->condition == 0 || di->condition == 8 + 3 ||
            di->condition == 8 + 7)
            ix = 3; /* lsl */
        else if (di->condition == 8 + 6 || di->condition == 8 + 2)
            ix = di->condition - 8; /* sxtw, uxtw */
        else
            return false;
        if (!fkept(e, static_cast<uint32_t>(d), k, RB(di->rn) | RB(di->rm)))
            return false;
        if (i->opcode == A64OpLd) {
            i->opcode = A64OpLdx;
        } else {
            i->opcode = A64OpStx;
        }
        i->rn = di->rn;
        i->rm = di->rm;
        i->ra = static_cast<uint8_t>(ix);
        i->shift = di->shift != 0;
        fdone(e, static_cast<uint32_t>(d), k);
        return true;
    }
    case A64OpMadd: { /* of two sign (zero) extended words: smaddl (umaddl) */
        int32_t d2 = 0;

        if (!i->size || i->rn == i->rm || i->ra == i->rn || i->ra == i->rm)
            return false;
        for (int side = 0; side < 2; side++) { /* one of them a constant word */
            int r = side ? i->rn : i->rm, c = side ? i->rm : i->rn;
            const A64Record *mk = fwriter(e, k, c);

            if ((d = fdefof(e, k, r)) < 0 || !mk || mk->opcode != A64OpMovi ||
                !fgpr(c))
                continue;
            Fdef f = fclass(&in[d]);
            int64_t v = 0;
            if (mk->size) {
                v = mk->immediate;
            } else {
                v = static_cast<int64_t>(static_cast<uint32_t>(mk->immediate));
            }

            if (f.kind != FdExt || f.sh || (f.opt & 3) != 2 || !in[d].size ||
                !fgpr(f.src) ||
                !(f.opt & 4 ? v >= INT32_MIN && v <= INT32_MAX
                            : v >= 0 && v <= UINT32_MAX) ||
                !fkept(e, static_cast<uint32_t>(d), k, RB(f.src)) ||
                in[d].rd == c)
                continue;
            if (f.opt & 4) {
                i->opcode = A64OpSmaddl;
            } else {
                i->opcode = A64OpUmaddl;
            }
            i->rn = static_cast<uint8_t>(f.src);
            i->rm = static_cast<uint8_t>(c);
            fdone(e, static_cast<uint32_t>(d), k);
            return true;
        }
        if ((d = fdefof(e, k, i->rn)) < 0 || (d2 = fdefof(e, k, i->rm)) < 0)
            return false;
        Fdef f = fclass(&in[d]), g = fclass(&in[d2]);

        if (f.kind != FdExt || g.kind != FdExt || f.sh || g.sh ||
            f.opt != g.opt || (f.opt & 3) != 2 || !in[d].size || !in[d2].size ||
            !fgpr(f.src) || !fgpr(g.src))
            return false;
        uint32_t lo = 0;
        if (d < d2) {
            lo = static_cast<uint32_t>(d);
        } else {
            lo = static_cast<uint32_t>(d2);
        }

        if (!fkept(e, static_cast<uint32_t>(d), k, RB(f.src)) ||
            !fkept(e, static_cast<uint32_t>(d2), k, RB(g.src)) ||
            (opt_scratch.rr[lo == static_cast<uint32_t>(d) ? d2 : d] &
             RB(in[lo].rd)))
            return false;
        /* (the later definition must not read the earlier one's register: it reads its own source) */
        if (in[d].rd == g.src || in[d2].rd == f.src)
            return false;
        if (f.opt & 4) {
            i->opcode = A64OpSmaddl;
        } else {
            i->opcode = A64OpUmaddl;
        }
        i->rn = static_cast<uint8_t>(f.src);
        i->rm = static_cast<uint8_t>(g.src);
        fdone(e, static_cast<uint32_t>(d), k);
        fdone(e, static_cast<uint32_t>(d2), k);
        return true;
    }
    case A64OpAndi: { /* (x >> k) & (2^n - 1): ubfx */
        uint64_t m = 0;
        if (i->size) {
            m = static_cast<uint64_t>(i->immediate);
        } else {
            m = static_cast<uint32_t>(i->immediate);
        }
        int n = 0;

        if (!m || (m & (m + 1)) || i->rd >= 31 || (d = fdefof(e, k, i->rn)) < 0)
            return false;
        n = std::bit_width(m);
        Fdef f = fclass(&in[d]);

        if ((f.kind != FdLsr && f.kind != FdAsr) || in[d].size != i->size ||
            f.sh + n > w || !fgpr(f.src) ||
            !fkept(e, static_cast<uint32_t>(d), k, RB(f.src)))
            return false;
        *i = VCC_LITERAL(A64Record, .opcode = A64OpUbfm, .size = i->size,
                         .rd = i->rd, .rn = (uint8_t)f.src,
                         .shift = (uint8_t)(f.sh + n - 1), .immediate = f.sh);
        fdone(e, static_cast<uint32_t>(d), k);
        return true;
    }
    case A64OpUbfm:
    case A64OpSbfm: {
        Fdef me = fclass(i);

        if (i->rd >= 31 || (d = fdefof(e, k, i->rn)) < 0)
            return false;
        const A64Record *di = &in[d];
        Fdef f = fclass(di);

        if (!fgpr(f.src) ||
            (di->size != i->size && (f.kind != FdExt || di->size ||
                                     (f.opt & 4) || di->opcode == A64OpAndi)))
            return false;
        if (me.kind == FdLsl &&
            (f.kind == FdExt ||
             (di->opcode == A64OpAndi &&
              !(static_cast<uint64_t>(di->immediate) &
                (static_cast<uint64_t>(di->immediate) + 1))))) {
            /* (x & (2^n - 1)) << k, an extension << k: ubfiz/sbfiz */
            int bits =
                    f.kind == FdExt
                        ? f.bits
                        : std::bit_width(static_cast<uint64_t>(di->immediate)),
                sg = 0;

            if (f.kind == FdExt && f.sh)
                return false;
            sg = f.kind == FdExt && (f.opt & 4);
            if (!fkept(e, static_cast<uint32_t>(d), k,
                       RB(f.kind == FdExt ? f.src : di->rn)))
                return false;
            int src = 0;
            if (f.kind == FdExt) {
                src = f.src;
            } else {
                src = static_cast<int>(di->rn);
            }

            if (bits >=
                w - me.sh) { /* the field fills the rest: just the shift */
                i->rn = static_cast<uint8_t>(src);
            } else {
                if (sg) {
                    i->opcode = A64OpSbfm;
                } else {
                    i->opcode = A64OpUbfm;
                }
                i->rn = static_cast<uint8_t>(src);
                i->immediate = (w - me.sh) % w;
                i->shift = static_cast<uint8_t>(bits - 1);
            }
            fdone(e, static_cast<uint32_t>(d), k);
            return true;
        }
        if ((me.kind == FdLsr || me.kind == FdAsr) && f.kind == FdLsl &&
            me.sh >= f.sh) {
            /* (x << m) >> k: ubfx/sbfx */
            if (!fkept(e, static_cast<uint32_t>(d), k, RB(f.src)))
                return false;
            i->rn = static_cast<uint8_t>(f.src);
            i->immediate = me.sh - f.sh;
            i->shift = static_cast<uint8_t>(w - 1 - f.sh);
            fdone(e, static_cast<uint32_t>(d), k);
            return true;
        }
        return false;
    }
    default:
        return false;
    }
}

/*
 * A constant the block loaded for one reader, held by the reader instead: zr for a
 * stored zero, an add/sub/compare immediate (12 bits, maybe shifted, either sign:
 * the encoder flips the operation), a logical immediate.
 */
static bool fconst(CodegenContext *e, uint32_t k)
{
    A64Record *in = e->records, *i = &in[k];
    int32_t d = 0;

    switch (i->opcode) {
    case A64OpSt:
    case A64OpStx:
    case A64OpStp:
        for (int q = 0; q < 2; q++) {
            int r = 0;
            if (q) {
                r = static_cast<int>(i->ra);
            } else {
                r = static_cast<int>(i->rd);
            }

            if ((q && i->opcode != A64OpStp) || r >= 31 || r == i->rn ||
                (i->opcode == A64OpStx && r == i->rm) ||
                (i->opcode == A64OpStp && i->rd == i->ra) ||
                (d = fdefof(e, k, r)) < 0 || in[d].opcode != A64OpMovi ||
                (static_cast<uint64_t>(in[d].immediate) &
                 (i->opcode == A64OpStp || i->size == 3
                      ? ~0ull
                      : ((1ull << (8 << i->size)) - 1))))
                continue;
            if (q)
                i->ra = Zr;
            else
                i->rd = Zr;
            fdone(e, static_cast<uint32_t>(d), k);
            return true;
        }
        return false;
    case A64OpAdd:
    case A64OpSub:
    case A64OpAdds:
    case A64OpSubs:
    case A64OpAnd:
    case A64OpOrr:
    case A64OpEor:
    case A64OpAnds: {
        bool as = i->opcode <= A64OpSubs,
             comm = i->opcode != A64OpSub && i->opcode != A64OpSubs;

        if (i->shift || i->condition || i->rn >= 31 || i->rn == i->rm ||
            (i->rd == Zr && (i->opcode == A64OpAdd || i->opcode == A64OpSub ||
                             i->opcode == A64OpAnd || i->opcode == A64OpOrr ||
                             i->opcode == A64OpEor)) ||
            i->rd >= 32)
            return false;
        for (int side = 0; side < 2; side++) {
            int r = side ? i->rn : i->rm, a = side ? i->rm : i->rn;

            if ((side && !comm) || r >= 31 || a >= 31 ||
                (d = fdefof(e, k, r)) < 0 || in[d].opcode != A64OpMovi)
                continue;
            int64_t v = i->size ? in[d].immediate
                                : static_cast<int64_t>(
                                      static_cast<int32_t>(in[d].immediate));
            /* (|v| through uint64_t: INT64_MIN stays itself, refused below) */
            int64_t u = v;
            if (v < 0)
                u = static_cast<int64_t>(0 - static_cast<uint64_t>(v));
            static constexpr auto to =
                common::indexed_table<uint8_t, (A64OpAnds) + 1>(
                    {{A64OpAdd, A64OpAddi},
                     {A64OpSub, A64OpSubi},
                     {A64OpAdds, A64OpAddsi},
                     {A64OpSubs, A64OpSubsi},
                     {A64OpAnd, A64OpAndi},
                     {A64OpOrr, A64OpOrri},
                     {A64OpEor, A64OpEori},
                     {A64OpAnds, A64OpAndsi}});

            if (as ? v == INT64_MIN ||
                         !(u < 4096 || (!(u & 0xfff) && u < (1 << 24))) ||
                         (i->size == 0 && u > 0x7fffffff)
                   : !a64_logical_immediate_is_encodable(
                         i->size ? static_cast<uint64_t>(v)
                                 : static_cast<uint32_t>(v),
                         i->size))
                continue;
            *i = VCC_LITERAL(A64Record, .opcode = to[i->opcode],
                             .size = i->size, .rd = i->rd, .rn = (uint8_t)a,
                             .immediate =
                                 as ? v : (i->size ? v : (int64_t)(uint32_t)v));
            fdone(e, static_cast<uint32_t>(d), k);
            return true;
        }
        return false;
    }
    default:
        return false;
    }
}

/*
 * A product by a constant the block just loaded (once, for it), when no add took it
 * (madd): c = 2^n + 1 one add; (2^n + 1) << m and 2^n - 1 two records, the first in
 * the constant's place with its register, as LLVM.
 */
static void fmulk(CodegenContext *e, uint32_t k)
{
    A64Record *in = e->records, *i = &in[k];
    int w = 0;
    if (i->size) {
        w = 64;
    } else {
        w = 32;
    }

    if (i->opcode != A64OpMadd || i->ra != Zr || i->rd >= 31 || i->rn == i->rm)
        return;
    for (int side = 0; side < 2; side++) {
        int r = side ? i->rn : i->rm, a = side ? i->rm : i->rn;
        int32_t d = fdefof(e, k, r);
        uint64_t c = 0, m = i->size ? ~0ull : 0xffffffffull;
        int n = 0, sh = 0;

        if (d < 0 || in[d].opcode != A64OpMovi || !fgpr(a))
            continue;
        c = static_cast<uint64_t>(in[d].immediate) & m;
        if (!c)
            continue;
        if (c == m) { /* -1: neg */
            *i = VCC_LITERAL(A64Record, .opcode = A64OpSub, .size = i->size,
                             .rd = i->rd, .rn = Zr, .rm = (uint8_t)a);
            fdone(e, static_cast<uint32_t>(d), k);
            return;
        }
        sh = std::countr_zero(c);
        c >>= sh;
        if (c > 1 && !((c - 1) & (c - 2)) && sh < w) { /* (2^n + 1) << sh */
            n = std::countr_zero(c - 1);
            if (!sh) {
                *i = VCC_LITERAL(A64Record, .opcode = A64OpAdd, .size = i->size,
                                 .rd = i->rd, .rn = (uint8_t)a,
                                 .rm = (uint8_t)a, .shift = (uint8_t)n);
                fdone(e, static_cast<uint32_t>(d), k);
                return;
            }
        } else if (!sh && c > 3 && !(c & (c + 1)) &&
                   std::bit_width(c) < w) { /* 2^n - 1 */
            n = std::bit_width(c);
        } else {
            continue;
        }
        /* the first record in the constant's place: a there already (live through d) */
        if (!fkept(e, static_cast<uint32_t>(d), k, RB(a)) ||
            !(opt_scratch.la[d] & RB(a)))
            continue;
        if (sh) { /* add r, a, a, lsl n; lsl d, r, sh */
            in[d] = VCC_LITERAL(A64Record, .opcode = A64OpAdd, .size = i->size,
                                .rd = (uint8_t)r, .rn = (uint8_t)a,
                                .rm = (uint8_t)a, .shift = (uint8_t)n);
            *i = VCC_LITERAL(A64Record, .opcode = A64OpUbfm, .size = i->size,
                             .rd = i->rd, .rn = (uint8_t)r,
                             .shift = (uint8_t)(w - 1 - sh),
                             .immediate = (w - sh) % w);
        } else { /* lsl r, a, n; sub d, r, a */
            in[d] = VCC_LITERAL(A64Record, .opcode = A64OpUbfm, .size = i->size,
                                .rd = (uint8_t)r, .rn = (uint8_t)a,
                                .shift = (uint8_t)(w - 1 - n),
                                .immediate = (w - n) % w);
            *i = VCC_LITERAL(A64Record, .opcode = A64OpSub, .size = i->size,
                             .rd = i->rd, .rn = (uint8_t)r, .rm = (uint8_t)a);
        }
        opt_scratch.ro[d] = static_cast<uint16_t>(roles(&in[d]));
        opt_scratch.rr[d] = reads(&in[d], opt_scratch.ro[d]);
        opt_scratch.ro[k] = static_cast<uint16_t>(roles(i));
        opt_scratch.rr[k] = reads(i, opt_scratch.ro[k]);
        return;
    }
}

/*
 * Bytes assembled into a value: an or of byte loads from one base at adjacent
 * offsets, each shifted to its place in little- or big-endian order (2, 4 or 8 of
 * them), becomes one load at the first byte load's place, then rev/rev16 for big
 * endian, as LLVM.  Nothing between may store, call or be unknown, nor read or
 * write the result's register; the base is the same for every load.
 */
struct Fbyte {
    uint32_t at;
    int base;
    int64_t off;
    int sh, sgn;
}; /* sgn: ldrsb's cond */
static constexpr auto FB_MAX = 8;
static constexpr auto FB_CHAIN = 24;

static bool fbytes(CodegenContext *e, uint32_t j, int r, int s, int sz,
                   Fbyte *b, int *nb, uint32_t *ch, int *nch)
{
    const A64Record *in = e->records;
    int32_t d = fdefof(e, j, r);

    if (d < 0 || *nch >= FB_CHAIN || s >= (sz ? 64 : 32))
        return false;
    const A64Record *di = &in[d];

    ch[(*nch)++] = static_cast<uint32_t>(d);
    if (di->opcode == A64OpLd) {
        if (di->size || di->rn >= 31 || di->shift == A64_ACCESS_VOLATILE ||
            *nb >= FB_MAX || (s & 7))
            return false;
        b[(*nb)++] = VCC_LITERAL(Fbyte, (uint32_t)d, di->rn, di->immediate, s,
                                 di->condition);
        return true;
    }
    if (di->size > sz)
        return false;
    if (di->size <
        sz) { /* a w value in an x one: zero above bit 31, if its bytes stay below */
        int n0 = *nb;

        if (!fbytes(e, j, r, 0, 0, b, nb, ch,
                    nch)) /* (d in ch twice: harmless) */
            return false;
        for (int q = n0; q < *nb; q++) {
            b[q].sh += s;
            if (b[q].sgn) {
                b[q].sgn = 2;
            } else {
                b[q].sgn = 0;
            } /* (its sign stops at bit 31) */
        }
        return true;
    }
    if (di->opcode == A64OpOrr && !di->condition && di->rn != di->rm)
        return fbytes(e, static_cast<uint32_t>(d), di->rn, s, sz, b, nb, ch,
                      nch) &&
               fbytes(e, static_cast<uint32_t>(d), di->rm, s + di->shift, sz, b,
                      nb, ch, nch);
    Fdef f = fclass(di);

    if (f.kind == FdLsl)
        return fbytes(e, static_cast<uint32_t>(d), f.src, s + f.sh, sz, b, nb,
                      ch, nch);
    return false;
}

static void fbswap(CodegenContext *e, uint32_t k)
{
    A64Record *in = e->records, *i = &in[k];
    std::array<Fbyte, FB_MAX> b;
    uint32_t ch[FB_CHAIN], first = k, lastld = 0;
    int nb = 0, nch = 0, n = 0, lg = 0, w = i->size ? 64 : 32;
    int64_t lo = INT64_MAX;
    bool le = true, be = true;
    uint8_t seen = 0;

    if (i->opcode != A64OpOrr || i->condition || i->rd >= 29 ||
        i->rn == i->rm || i->rn >= 31 || i->rm >= 31)
        return;
    if (!fbytes(e, k, i->rn, 0, i->size, b.data(), &nb, ch, &nch) ||
        !fbytes(e, k, i->rm, i->shift, i->size, b.data(), &nb, ch, &nch))
        return;
    n = nb;
    if (n != 2 && n != 4 && n != 8)
        return;
    if (n * 8 > w)
        return;
    if (n == 2) {
        lg = 1;
    } else if (n == 4) {
        lg = 2;
    } else {
        lg = 3;
    }
    for (const auto &entry : common::vspan(b.data(), n)) {
        if (entry.base != b[0].base)
            return;
        common::keep_min(lo, entry.off);
        common::keep_min(first, entry.at);
        common::keep_max(lastld, entry.at);
    }
    for (const auto &entry : common::vspan(b.data(), n)) {
        int64_t x = entry.off - lo;

        if (x < 0 || x >= n || (seen & (1u << x)))
            return;
        seen |= static_cast<uint8_t>(1u << x);
        le &= entry.sh == 8 * x;
        be &= entry.sh == 8 * (n - 1 - x);
    }
    if (!le && !be)
        return;
    /* a sign-extended byte: only the top one, then the value sign-extended from 8n bits
	 * (nothing when it fills the register; into w, ldrsb's bits above 31 are zero) */
    int sgn = 0;

    for (const auto &entry : common::vspan(b.data(), n))
        if (entry.sgn) {
            if (entry.sh != 8 * (n - 1) || (i->size && entry.sgn == 2))
                return;
            sgn = 8 * n < w;
        }
    /* the records between: the chain's, or ones that leave memory, the base and rd alone */
    for (uint32_t j = first; j <= k; j++) {
        bool inch = j == k;

        if (in[j].opcode == DELETED)
            continue;
        for (int q = 0; q < nch && !inch; q++)
            inch = ch[static_cast<size_t>(q)] == j;
        if (inch)
            continue;
        unsigned op = in[j].opcode;

        if ((opt_scratch.ro[j] & OP_SLOW) || op == A64OpSt || op == A64OpStx ||
            op == A64OpStp || op == A64OpStlo || op == A64OpStf ||
            op == A64OpBl || op == A64OpBlr ||
            ((opt_scratch.rr[j] | opt_scratch.ww[j]) & RB(i->rd)) ||
            (j < lastld && (opt_scratch.ww[j] & RB(b[0].base))))
            return;
    }
    for (auto entry :
         common::vspan(ch, nch)) /* (a chain load writing the base: the last) */
        if (entry < lastld && in[entry].rd == b[0].base)
            return;
    int rd = i->rd, base = b[0].base, sz = i->size;

    /* rev (big endian) and the sign extension, the last at k, the rev before it in a
	 * chain record's place (there are at least three: two loads and an or) */
    std::array<uint32_t, 2> at = {k, k};
    uint32_t na = 0;

    if (!le && sgn) {
        for (int q = 0; q < nch && !na; q++)
            if (ch[static_cast<size_t>(q)] > first && ch[q] < k)
                at[0] = ch[static_cast<size_t>(q)], na = 1;
        if (!na)
            return; /* (cannot happen) */
    }
    for (auto entry : common::vspan(ch, nch)) {
        in[entry].opcode = DELETED;
        opt_scratch.rr[entry] = opt_scratch.ww[entry] = 0;
    }
    in[first] =
        VCC_LITERAL(A64Record, .opcode = A64OpLd, .size = (uint8_t)lg,
                    .rd = (uint8_t)rd, .rn = (uint8_t)base, .immediate = lo);
    opt_scratch.ro[first] = static_cast<uint16_t>(roles(&in[first]));
    opt_scratch.rr[first] = reads(&in[first], opt_scratch.ro[first]);
    opt_scratch.ww[first] = writes(&in[first], opt_scratch.ro[first]);
    in[k].opcode = DELETED;
    opt_scratch.rr[k] = opt_scratch.ww[k] = 0;
    if (!le)
        in[at[0]] = VCC_LITERAL(
            A64Record, .opcode = (uint8_t)(n == 2 ? A64OpRev16 : A64OpRev),
            .size = (uint8_t)(n == 8 ? 1 : 0), .rd = (uint8_t)rd,
            .rn = (uint8_t)rd);
    if (sgn)
        in[k] = VCC_LITERAL(A64Record, .opcode = A64OpSbfm, .size = (uint8_t)sz,
                            .rd = (uint8_t)rd, .rn = (uint8_t)rd,
                            .shift = (uint8_t)(8 * n - 1), .immediate = 0);
    for (uint32_t q = 0; q < 2; q++) {
        uint32_t j = 0;
        if (q) {
            j = k;
        } else {
            j = at[0];
        }

        if (in[j].opcode == DELETED)
            continue;
        opt_scratch.ro[j] = static_cast<uint16_t>(roles(&in[j]));
        opt_scratch.rr[j] = reads(&in[j], opt_scratch.ro[j]);
        opt_scratch.ww[j] = writes(&in[j], opt_scratch.ro[j]);
    }
    for (uint32_t j = first; j < k; j++)
        opt_scratch.la[j] |= RB(rd);
}

static void fold(CodegenContext *e)
{
    for (uint32_t k = 0; k < e->record_count; k++)
        if (e->records[k].opcode != DELETED)
            for (int n = 0; n < 4 && fold1(e, k); n++)
                ;
    for (uint32_t k = e->record_count; k-- > 0;)
        if (e->records[k].opcode != DELETED)
            fbswap(e, k);
    for (uint32_t k = 0; k < e->record_count; k++)
        if (e->records[k].opcode != DELETED) {
            fmulk(e, k);
            if (e->records[k].opcode != DELETED)
                fconst(e, k);
        }
}

/* ---------------- repeated compares ---------------- */

static inline bool sets_flags(unsigned op)
{
    return op == A64OpAdds || op == A64OpSubs || op == A64OpAnds ||
           op == A64OpBics || op == A64OpAdcs || op == A64OpSbcs ||
           op == A64OpAddsi || op == A64OpSubsi || op == A64OpAndsi;
}

/* what record i does with the flags: Unknown where it may be anything */
enum class FlagUse : uint8_t { None, Read, Write, ReadWrite, Unknown };
static FlagUse flag_use(const A64Record *i, unsigned *condition)
{
    *condition = i->condition;
    switch (i->opcode) {
    case A64OpCsel:
    case A64OpCsinc:
    case A64OpCsinv:
    case A64OpCsneg:
    case A64OpBc:
        return FlagUse::Read;
    case A64OpAdds:
    case A64OpSubs:
    case A64OpAnds:
    case A64OpBics:
    case A64OpAddsi:
    case A64OpSubsi:
    case A64OpAndsi:
        return FlagUse::Write;
    case A64OpAdc:
    case A64OpSbc:
    case A64OpAdcs:
    case A64OpSbcs:
    case A64OpMrs:
        return FlagUse::Unknown;
    case A64OpWord: {
        const auto word = static_cast<uint32_t>(i->immediate);
        *condition = word >> 12 & 15;
        if ((word & 0xff200c00u) == 0x1e200c00u) /* fcsel */
            return FlagUse::Read;
        if ((word & 0x7fe00410u) == 0x7a400000u ||
            (word & 0x7fe00410u) == 0x3a400000u) /* ccmp, ccmn */
            return FlagUse::ReadWrite;
        if ((word & 0xff20fc00u) == 0x1e202000u) /* fcmp */
            return FlagUse::Write;
        if ((word & 0xff200c00u) == 0x1e200800u || /* of two floats */
            (word & 0xff207c00u) == 0x1e204000u)   /* of one */
            return FlagUse::None;
        return FlagUse::Unknown;
    }
    default:
        if (i->opcode == DELETED)
            return FlagUse::None;
        if (roles(i) & OP_SLOW)
            return FlagUse::Unknown;
        return FlagUse::None;
    }
}

/* and t, a, b; ...; cmp t, #0: ands.  N and Z are the same and V is 0 in both, C is not: nothing that reads
   the flags may ask for it */
static void tests_of_bits(CodegenContext *e)
{
    constexpr uint32_t farthest = 8;
    A64Record *in = e->records;

    for (uint32_t k = 0; k < e->record_count; k++) {
        const A64Record &compare = in[k];
        const unsigned t = compare.rn;
        unsigned condition = 0;
        uint32_t made = k;
        bool is_read = false;

        if (compare.opcode != A64OpSubsi || compare.rd != Zr ||
            compare.immediate || t >= 31)
            continue;
        for (uint32_t j = k, distance = 0; j-- > 0 && distance < farthest;
             distance++) {
            A64Record *i = &in[j];
            if (i->opcode == DELETED)
                continue;
            if (i->opcode == A64OpLabel || brkind(i) != BrNone ||
                flag_use(i, &condition) != FlagUse::None)
                break;
            if (i->opcode == A64OpWord) /* (floats alone) */
                continue;
            if (writes(i, roles(i)) & RB(t)) {
                if ((i->opcode == A64OpAnd || i->opcode == A64OpAndi ||
                     i->opcode == A64OpBic) &&
                    i->size == compare.size && i->rd == t)
                    made = j;
                break;
            }
            is_read = is_read || (reads(i, roles(i)) & RB(t));
        }
        if (made == k)
            continue;
        bool fits = true;
        for (uint32_t j = k + 1; fits && j < e->record_count; j++) {
            const A64Record *i = &in[j];
            if (i->opcode == A64OpLabel)
                break;
            const FlagUse use = flag_use(i, &condition);
            if (use == FlagUse::Unknown)
                fits = (roles(i) & (OpCall | OpRet)) != 0;
            if (use == FlagUse::Read || use == FlagUse::ReadWrite)
                fits = condition < 2 || (condition >= 4 && condition < 6) ||
                       (condition >= 10 && condition < 14);
            if (use != FlagUse::None && use != FlagUse::Read)
                break;
        }
        if (!fits)
            continue;
        if (in[made].opcode == A64OpAnd)
            in[made].opcode = A64OpAnds;
        else if (in[made].opcode == A64OpBic)
            in[made].opcode = A64OpBics;
        else
            in[made].opcode = A64OpAndsi;
        if (!is_read && !(opt_scratch.la[k] & RB(t)))
            in[made].rd = Zr;
        in[k].opcode = DELETED;
    }
}

/*
 * A compare (rd zr) identical to the one whose flags still hold goes.  The flags hold
 * from a compare on, through conditional branches, until a flag writer, a call or
 * unknown record, or a write of a register the compare reads; at a label, when every
 * way in (falling through, branches from before it) brings an identical compare.  A
 * label something branches back to, or reached from outside the records, starts with
 * nothing known.
 */
#define NOCMP UINT32_MAX
#define MIXED (UINT32_MAX - 1)
static void flags(CodegenContext *e)
{
    static thread_local common::vector<uint32_t> ls,
        lp; /* per label: the compare branches bring (NOCMP, MIXED); its record */
    A64Record *in = e->records;
    uint32_t c = NOCMP, nl = e->label_count;
    bool fall = true; /* the previous record falls through */

    ls.assign(nl, NOCMP);
    lp.assign(nl, UINT32_MAX);
    for (uint32_t k = 0; k < e->record_count; k++)
        if (in[k].opcode == A64OpLabel)
            lp[in[k].label] = k;
    for (uint32_t l = 0; l < nl;
         l++) /* (ls: branched to yet; NOCMP below means "nothing came") */
    {
        if (e->label_reference_counts[l] & CODEGEN_LABEL_EXTERNAL) {
            ls[l] = MIXED;
        } else {
            ls[l] = NOCMP - 2;
        }
    }
    for (uint32_t k = 0; k < e->record_count;
         k++) { /* a label something branches back to: nothing known at it */
        int bk = 0;
        if (in[k].opcode == DELETED) {
            bk = BrNone;
        } else {
            bk = brkind(&in[k]);
        }

        if ((bk == BrCond || bk == BrUncond) && in[k].label < nl &&
            lp[in[k].label] <= k)
            ls[in[k].label] = MIXED;
    }
    for (uint32_t k = 0; k < e->record_count; k++) {
        A64Record *i = &in[k];
        unsigned ro = 0;
        int bk = 0;

        if (i->opcode == DELETED)
            continue;
        if (i->opcode == A64OpLabel) {
            uint32_t w = ls[i->label];

            if (w == NOCMP - 2) /* only falling through */
                w = fall ? c : NOCMP;
            else if (w != MIXED && fall &&
                     (c == NOCMP || memcmp(&in[c], &in[w], sizeof *i)))
                w = MIXED;
            if (w == MIXED) {
                c = NOCMP;
            } else {
                c = w;
            }
            ls[i->label] =
                MIXED; /* (placed: a later branch to it is a back edge) */
            fall = true;
            continue;
        }
        if (sets_flags(i->opcode) && i->rd == Zr) {
            uint32_t j = k;

            while (j && in[j - 1].opcode == DELETED)
                j--;
            if (c != NOCMP && !memcmp(&in[c], i, sizeof *i))
                i->opcode = DELETED;
            else if (j &&
                     in[j - 1].opcode == (i->opcode == A64OpSubs ? A64OpSub
                                          : i->opcode == A64OpSubsi
                                              ? A64OpSubi
                                              : DELETED) &&
                     in[j - 1].rd < 31 && in[j - 1].rd != i->rn &&
                     (i->opcode == A64OpSubsi || in[j - 1].rd != i->rm)) {
                /* the subtraction just before it, of the same operands: that one sets the flags */
                A64Record t = in[j - 1];

                t.opcode = i->opcode, t.rd = Zr;
                if (!memcmp(&t, i, sizeof t)) {
                    in[j - 1].opcode = i->opcode;
                    i->opcode = DELETED;
                    c = NOCMP;
                } else
                    c = k;
            } else
                c = k;
            fall = true;
            continue;
        }
        ro = roles(i);
        bk = brkind(i);
        if (c != NOCMP && (sets_flags(i->opcode) || (ro & OP_SLOW) ||
                           (writes(i, ro) & reads(&in[c], roles(&in[c])))))
            c = NOCMP;
        if ((bk == BrCond || bk == BrUncond || i->opcode == A64OpAdr) &&
            i->label < nl) {
            uint32_t *w = &ls[i->label];

            if (i->opcode == A64OpAdr || lp[i->label] < k || c == NOCMP)
                *w = MIXED;
            else if (*w == NOCMP - 2)
                *w = c;
            else if (*w != MIXED && memcmp(&in[*w], &in[c], sizeof *i))
                *w = MIXED;
        }
        fall = bk == BrNone || bk == BrCond;
        if (!fall)
            c = NOCMP;
    }
}
#undef NOCMP
#undef MIXED

/* copy k, `mov a, b`, where the last write of both was `mov b, a` or the same copy: a has the value already (what
   a call returned is kept in b, and passed on in a) */
static bool copied_back(const CodegenContext *e, uint32_t k)
{
    constexpr uint32_t REACH = 16;
    const A64Record *in = e->records;
    const RecordRegisterMask a = RB(in[k].rd), b = RB(in[k].rn);

    for (uint32_t j = k, seen = 0; j-- > 0 && seen < REACH; seen++) {
        if (opt_scratch.blk[j] != opt_scratch.blk[k] ||
            in[j].opcode == A64OpLabel || (opt_scratch.ro[j] & OpAll))
            return false;
        if (in[j].opcode == DELETED)
            continue;
        if (is_copy(&in[j]) &&
            ((in[j].rd == in[k].rn && in[j].rn == in[k].rd) ||
             (in[j].rd == in[k].rd && in[j].rn == in[k].rn))) {
            for (uint32_t i = j; i < k; i++)
                opt_scratch.la[i] |= a | b;
            return true;
        }
        if (opt_scratch.ww[j] & (a | b))
            return false;
    }
    return false;
}

/* copy propagation (forward, then backward) and dead copies */
static void copies(CodegenContext *e)
{
    A64Record *in = e->records;
    const RecordCopyScan scan = {
        .records = in,
        .stride = sizeof(A64Record),
        .op_offset = offsetof(A64Record, opcode),
        .deleted_op = DELETED,
        .flags = opt_scratch.ro.data(),
        .flags_stride = sizeof(uint16_t),
        .opaque_mask = OpAll,
        .read = opt_scratch.rr.data(),
        .live = opt_scratch.la.data(),
        .write = opt_scratch.ww.data(),
        .rewrite = a64_copy_rewrite,
        .ctx = e,
    };

    for (uint32_t k = 0; k < e->record_count; k++) {
        if (in[k].opcode == A64OpMov && in[k].size == 1 &&
            in[k].rd == in[k].rn && in[k].rd < 31) {
            in[k].opcode = DELETED; /* mov x, x */
            continue;
        }
        if (is_copy(&in[k])) {
            if (!(opt_scratch.la[k] & RB(in[k].rd)) && in[k].rd != 29 &&
                in[k].rd != 30)
                in[k].opcode = DELETED; /* dead */
            else if (copied_back(e, k))
                in[k].opcode = DELETED;
            else if (TEMPS & RB(in[k].rd))
                record_copy_forward(&scan, k,
                                    opt_scratch.be[opt_scratch.blk[k]],
                                    in[k].rd, in[k].rn);
        }
    }
    for (uint32_t k = 0; k < e->record_count; k++)
        if (is_copy(&in[k]))
            backward(e, k);
}

void opt_function(CodegenContext *e)
{
    A64Record *in = e->records;
    uint32_t n = 0;

    rawp = e->raw.p;
    retreads = e->result_registers;
    if (!liveness(e))
        return;
    /* copies first, so slots sees the registers values really stay in */
    copies(e);
    slots(e);
    exts(e);
    copies(e);
    dead(e);
    fold(e);
    tests_of_bits(e);
    flags(e);
    uint32_t dj = 0;

    for (uint32_t k = 0; k < e->record_count; k++) {
        if (!e->debug_rows.empty())
            codegen_debug_rows_remap(e, &dj, k, n);
        if (in[k].opcode != DELETED)
            in[n++] = in[k];
    }
    if (!e->debug_rows.empty())
        codegen_debug_rows_remap(e, &dj, UINT32_MAX, n);
    e->record_count = n;
}
} // namespace codegen

} // extern "C++"
