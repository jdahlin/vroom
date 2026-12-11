/*
 * The lowering interface: what each target defines for the walker.  No include
 * guard: walk.h includes it once per target, with WALK_LOWER_PREFIX naming the
 * second one.
 */
#undef WALK_LOWER
#ifdef WALK_LOWER_PREFIX
#define WALK_LOWER_PASTE_(p, n) p##n
#define WALK_LOWER_PASTE(p, n)                                                 \
    WALK_LOWER_PASTE_(p, n) /* (the extra level expands the prefix first) */
#define WALK_LOWER(name) WALK_LOWER_PASTE(WALK_LOWER_PREFIX, name)
#else
#define WALK_LOWER(name) x64_##name
#endif

VPRIV void WALK_LOWER(eh_pads)(
    CodegenContext *
        e); /* arch/x64/codegen/eh.cpp: the landing pads of the function's exception table (VIR: refuses) */
/* registers */
VPRIV int WALK_LOWER(treg)(CodegenContext *e); /* a free temporary */
VPRIV void WALK_LOWER(tfree)(CodegenContext *e, int r);
VPRIV void WALK_LOWER(mov)(CodegenContext *e, int rd,
                           int rs); /* rd = rs (64 bits) */
VPRIV void WALK_LOWER(tkeep)(
    CodegenContext *e,
    int r); /* r in use again (an operation consumed it, the walker still holds it) */
VPRIV int WALK_LOWER(nfree)(CodegenContext *e); /* free temporaries left */
VPRIV int
    WALK_LOWER(nffree)(CodegenContext *e); /* free float temporaries left */
VPRIV int WALK_LOWER(toreg)(
    CodegenContext *e,
    CodegenValue *
        v); /* a constant or address into a temporary: v becomes CODEGEN_VALUE_REGISTER */
/* memory: size 1, 2, 4, 8; loads extend to 64 bits by sgn */
VPRIV void WALK_LOWER(load)(CodegenContext *e, int rd, const CodegenLvalue *l,
                            int size, bool sgn);
VPRIV void WALK_LOWER(store)(CodegenContext *e, int rs, const CodegenLvalue *l,
                             int size);
VPRIV int WALK_LOWER(laddr)(
    CodegenContext *e,
    const CodegenLvalue
        *l); /* the address in a temporary (l's register is reused) */
VPRIV void
    WALK_LOWER(copy)(CodegenContext *e, int rdst, int rsrc,
                     uint64_t n); /* n bytes; the address registers stay live */
VPRIV void WALK_LOWER(zero)(CodegenContext *e, int rdst, uint64_t n);
/* integers: size 4 or 8 (the operation's width); results in a's register */
VPRIV CodegenValue WALK_LOWER(umulhi)(
    CodegenContext *e, CodegenValue a,
    CodegenValue b); /* high64(a*b), consumes both, returns a register */
VPRIV CodegenValue WALK_LOWER(smulhi)(
    CodegenContext *e, CodegenValue a,
    CodegenValue b); /* signed high64(a*b), same ownership as umulhi */
VPRIV CodegenValue WALK_LOWER(bin)(
    CodegenContext *e, int op, int size, bool sgn, CodegenValue a,
    CodegenValue
        b); /* LEX_TOKEN_PLUS LEX_TOKEN_MINUS LEX_TOKEN_STAR LEX_TOKEN_SLASH LEX_TOKEN_PERCENT LEX_TOKEN_AMPERSAND LEX_TOKEN_PIPE LEX_TOKEN_CARET LEX_TOKEN_LESS_LESS LEX_TOKEN_GREATER_GREATER */
VPRIV void WALK_LOWER(switch_bitset)(CodegenContext *e, int r, int size,
                                     const EmSwitchBitsetRecipe *recipe,
                                     uint32_t target, uint32_t dflt);
VPRIV void WALK_LOWER(switch_table)(CodegenContext *e, int r, int size,
                                    const EmSwitchCase *cases, uint32_t n,
                                    uint32_t dflt);
VPRIV CodegenValue
    WALK_LOWER(un)(CodegenContext *e, int op, int size,
                   CodegenValue a); /* LEX_TOKEN_MINUS LEX_TOKEN_TILDE */
VPRIV void
    WALK_LOWER(ext)(CodegenContext *e, int r, int from,
                    bool sgn); /* low `from` bytes of r extended to 64 bits */
VPRIV CodegenValue WALK_LOWER(cmp)(CodegenContext *e, int op, int size,
                                   bool sgn, CodegenValue a,
                                   CodegenValue b); /* 0 or 1 */
VPRIV void WALK_LOWER(cmpbr)(CodegenContext *e, int op, int size, bool sgn,
                             CodegenValue a, CodegenValue b,
                             uint32_t lbl); /* to lbl if a op b */
VPRIV void WALK_LOWER(brz)(CodegenContext *e, CodegenValue a, int size, bool nz,
                           uint32_t lbl); /* to lbl if (a != 0) == nz */
/* floating point: float and double values in the CPU's float registers; long double as
   WALK_LOWER(ldmem) says (true: by address, a 16-byte object, as records) */
VPRIV bool WALK_LOWER(ldmem)();
/* __int128: by address too when WALK_LOWER(i128mem) */
VPRIV bool WALK_LOWER(i128mem)();
VPRIV CodegenValue WALK_LOWER(wconst)(CodegenContext *e, I128 v);
VPRIV CodegenValue WALK_LOWER(wbitint)(CodegenContext *e, CodegenValue v,
                                       unsigned bits, bool sgn);
/* Integer objects wider than 128 bits, canonical little-endian limbs. */
VPRIV CodegenValue WALK_LOWER(bigconst)(CodegenContext *e,
                                        cc::AstQualifiedType t,
                                        const uint32_t *words, I128 small);
VPRIV CodegenValue WALK_LOWER(bigbin)(CodegenContext *e, int op,
                                      cc::AstQualifiedType t, CodegenValue a,
                                      CodegenValue b);
VPRIV CodegenValue WALK_LOWER(bigcmp)(CodegenContext *e, int op,
                                      cc::AstQualifiedType t, CodegenValue a,
                                      CodegenValue b);
VPRIV CodegenValue WALK_LOWER(bigcvt)(CodegenContext *e, CodegenValue v,
                                      cc::AstQualifiedType from,
                                      cc::AstQualifiedType to);
VPRIV CodegenValue WALK_LOWER(wbin)(CodegenContext *e, int op, bool sgn,
                                    CodegenValue a,
                                    CodegenValue b); /* b an int for << >> */
VPRIV CodegenValue
    WALK_LOWER(wun)(CodegenContext *e, int op,
                    CodegenValue a); /* LEX_TOKEN_MINUS LEX_TOKEN_TILDE */
VPRIV CodegenValue WALK_LOWER(wcmp)(CodegenContext *e, int op, bool sgn,
                                    CodegenValue a, CodegenValue b);
VPRIV CodegenValue WALK_LOWER(wcvt)(
    CodegenContext *e, CodegenValue v, cc::AstQualifiedType from,
    cc::AstQualifiedType to);                   /* __int128 on either side */
VPRIV int WALK_LOWER(ftreg)(CodegenContext *e); /* a free float temporary */
VPRIV CodegenValue WALK_LOWER(x86_instruction)(CodegenContext *e, uint32_t n);
VPRIV void WALK_LOWER(prefetch)(CodegenContext *e, int r, int kind);
/* a shuffle of two 16-byte vectors at ra and rb into *d, bytes[16] the source
   of each result byte (16 up: the second operand, -1 any); false: none */
VPRIV bool WALK_LOWER(vector_shuffle)(CodegenContext *e, const int *bytes,
                                      int ra, int rb, const CodegenLvalue *d);
/* a __builtin_convertvector of the vector at ra, from one 4-byte lane type to
   another, into *d; false: none, the caller does it lane by lane */
VPRIV bool WALK_LOWER(vector_convert)(CodegenContext *e, int ra,
                                      cc::AstQualifiedType from,
                                      cc::AstQualifiedType to,
                                      const CodegenLvalue *d);
/* a GNU vector operation with the CPU's vector instructions into *d; false:
   none, the caller does it lane by lane.  ra, rb: a vector operand's address,
   a scalar operand's value */
VPRIV bool WALK_LOWER(vector_operation)(CodegenContext *e, int op,
                                        cc::AstQualifiedType vt, bool a_vector,
                                        bool b_vector, int ra, int rb,
                                        const CodegenLvalue *d, bool unary);
VPRIV CodegenValue
    WALK_LOWER(fconst)(CodegenContext *e, uint64_t bits,
                       int size); /* a float (4) or double (8) constant */
VPRIV CodegenValue WALK_LOWER(fbin)(CodegenContext *e, int op,
                                    cc::AstQualifiedType t, CodegenValue a,
                                    CodegenValue b); /* + - * / */
VPRIV CodegenValue WALK_LOWER(fneg)(CodegenContext *e, cc::AstQualifiedType t,
                                    CodegenValue a);
/* fabs of a float or double (the VIR builder's; the others never call it) */
VPRIV CodegenValue WALK_LOWER(fabs)(CodegenContext *e, cc::AstQualifiedType t,
                                    CodegenValue a);
VPRIV CodegenValue WALK_LOWER(fsqrt)(CodegenContext *e, cc::AstQualifiedType t,
                                     CodegenValue a);
VPRIV CodegenValue WALK_LOWER(root4)(CodegenContext *e, CodegenValue a);
VPRIV CodegenValue WALK_LOWER(fcmp)(
    CodegenContext *e, int op, cc::AstQualifiedType t, CodegenValue a,
    CodegenValue b); /* 0 or 1, false when unordered (but !=) */
VPRIV CodegenValue WALK_LOWER(cvt)(
    CodegenContext *e, CodegenValue v, cc::AstQualifiedType from,
    cc::AstQualifiedType to); /* a float on either side (to may be _Bool) */
/* builtins the CPU does */
VPRIV void WALK_LOWER(trap)(
    CodegenContext *e); /* __builtin_trap, __builtin_unreachable */
namespace codegen
{
VPRIV void WALK_LOWER(debugtrap)(
    CodegenContext *e,
    uint32_t
        immediate); /* __builtin_debugtrap, __builtin_arm_trap: execution may resume */
} // namespace codegen
VPRIV void WALK_LOWER(asm)(CodegenContext *e, uint32_t n);
VPRIV void WALK_LOWER(barrier)(
    CodegenContext *e); /* compiler barrier: no machine instruction */
VPRIV CodegenValue WALK_LOWER(set_jump)(CodegenContext *e, int rbuf);
VPRIV void WALK_LOWER(long_jump)(CodegenContext *e, int rbuf);
VPRIV CodegenValue WALK_LOWER(frame)(
    CodegenContext *e, bool ret,
    uint32_t level); /* the return address (ret) or the frame address */
VPRIV CodegenValue WALK_LOWER(bitop)(
    CodegenContext *e, int bi, int size,
    CodegenValue
        a); /* CC_BUILTIN_CLZ.. CC_BUILTIN_BSWAP64: a nonzero where the builtin requires it */
VPRIV CodegenValue WALK_LOWER(stack_allocate)(
    CodegenContext *e, CodegenValue n); /* n bytes on the stack, 16-aligned */
VPRIV int WALK_LOWER(tlsaddr)(
    CodegenContext *e, uint32_t ref,
    int model); /* a thread-local's address: 0 local-exec, 1 initial-exec, 2 general dynamic */
/* atomics at [rp], size 1, 2, 4, 8, sequentially consistent; the operand registers stay
   the caller's; a result is a new temporary, zero-extended:
   LOAD -> value; STORE rv; XCHG / XADD rv -> the old value; CAS: [rp] = rv if it holds
   rexp -> the old value; FENCE */
VPRIV int WALK_LOWER(atomic)(CodegenContext *e, int op, int size, int rp,
                             int rv, int rexp);
VPRIV int
    WALK_LOWER(spget)(CodegenContext *e); /* the stack pointer in a temporary */
VPRIV void WALK_LOWER(spset)(CodegenContext *e,
                             int r); /* the stack pointer = r (r freed) */
VPRIV CodegenValue
    WALK_LOWER(fbits)(CodegenContext *e, CodegenValue v,
                      int size); /* a float's bits in an integer register */
/* control */
VPRIV void
    WALK_LOWER(dbgrow)(CodegenContext *e,
                       uint32_t loc); /* -g: line row at the next instruction */
VPRIV void WALK_LOWER(label)(CodegenContext *e, uint32_t l);
VPRIV void WALK_LOWER(jump)(CodegenContext *e, uint32_t l);
VPRIV void WALK_LOWER(jumpr)(CodegenContext *e,
                             int r); /* to the address in r (computed goto) */
VPRIV void WALK_LOWER(named)(
    CodegenContext *e,
    uint32_t
        ref); /* a label with a symbol name here (ref: CODEGEN_REFERENCE_LABEL, an address taken) */
/* calls: the arguments are in frame slots (8 bytes each, extended); ref: a direct callee, else fn */
VPRIV void WALK_LOWER(classify)(CodegenContext *e, cc::AstQualifiedType t,
                                WalkArgument *a, bool unnamed);
/* r: a record result (its slot receives it), NULL otherwise; retsize/retsgn: a scalar result */
VPRIV CodegenValue WALK_LOWER(call)(CodegenContext *e, uint32_t ref,
                                    CodegenValue *fn, const WalkArgument *a,
                                    int n, bool variadic, const WalkArgument *r,
                                    cc::AstQualifiedType rt);
/* Incoming arguments to their slots or selected register homes; a parameter
   left on the stack keeps the caller's location as its slot. */
VPRIV void WALK_LOWER(params)(CodegenContext *e, WalkArgument *a, int n,
                              const WalkArgument *r, bool variadic);
VPRIV bool WALK_LOWER(tail_return)(CodegenContext *e, uint32_t expr);
VPRIV void WALK_LOWER(ret)(
    CodegenContext *e, CodegenValue *v, cc::AstQualifiedType t,
    uint32_t lbl); /* a scalar result of type t (v may be NULL), then to lbl */
VPRIV void WALK_LOWER(retrec)(
    CodegenContext *e, int raddr, const WalkArgument *r,
    uint32_t lbl); /* a record result from the object at raddr */
VPRIV CodegenValue WALK_LOWER(pcmpstr)(CodegenContext *e, uint32_t n);
VPRIV void WALK_LOWER(variadic_start)(CodegenContext *e,
                                      int rap); /* the va_list at rap */
VPRIV int WALK_LOWER(variadic_next)(
    CodegenContext *e, int rap,
    cc::AstQualifiedType t); /* the next argument's address */
/* the function: before its body, and once it is generated (frame, prologue, output) */
VPRIV void WALK_LOWER(begin)(CodegenContext *e, uint32_t s);
VPRIV void WALK_LOWER(locals_begin)(CodegenContext *e, uint32_t s);
VPRIV bool WALK_LOWER(local)(CodegenContext *e, uint32_t s, CodegenLvalue *l);
/* a parameter of the function (not of an inlined copy) whose frame slot holds its address: the
   Microsoft convention's by-reference arguments, used in place (PLAN-win64.md WIN2) */
VPRIV bool WALK_LOWER(byref)(CodegenContext *e, uint32_t s);
#ifndef WALK_LOWER_NO_UNDECL
#ifdef WALK_LOWER_PREFIX
/* VIR: a local declared without an initializer: its value is indeterminate from here (C11 6.2.4) */
VPRIV void WALK_LOWER(undecl)(CodegenContext *e, const CodegenLvalue *l,
                              uint64_t size);
#endif
#endif
/* The walker hands out the frame offset off (negative, from the frame base)
   for size bytes at align: fresh, or an earlier slot of the same size and
   alignment made free again.  The same offset names different objects at
   different times; this is the only place a target learns when.  Called once
   per hand-out. */
VPRIV void WALK_LOWER(slot)(CodegenContext *e, int64_t off, uint64_t size,
                            uint32_t align, int kind);
VPRIV void WALK_LOWER(finish)(CodegenContext *e, uint32_t s);
