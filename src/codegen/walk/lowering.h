namespace codegen
{
/* the lowering interface: what the walker's target, the VIR builder, defines */
VPRIV void virbuild_eh_pads(
    CodegenContext *
        e); /* arch/x64/codegen/eh.cpp: the landing pads of the function's exception table (VIR: refuses) */
/* registers */
VPRIV int virbuild_treg(CodegenContext *e); /* a free temporary */
VPRIV void virbuild_tfree(CodegenContext *e, int r);
VPRIV void virbuild_mov(CodegenContext *e, int rd,
                        int rs); /* rd = rs (64 bits) */
VPRIV void virbuild_tkeep(
    CodegenContext *e,
    int r); /* r in use again (an operation consumed it, the walker still holds it) */
VPRIV int virbuild_nfree(CodegenContext *e);  /* free temporaries left */
VPRIV int virbuild_nffree(CodegenContext *e); /* free float temporaries left */
VPRIV void virbuild_number(CodegenContext *e, CodegenValue *v);
VPRIV bool virbuild_is_pointer(CodegenContext *e, CodegenValue v);
VPRIV int virbuild_toreg(
    CodegenContext *e,
    CodegenValue *
        v); /* a constant or address into a temporary: v becomes CODEGEN_VALUE_REGISTER */
/* memory: size 1, 2, 4, 8; loads extend to 64 bits by sgn */
VPRIV void virbuild_load(CodegenContext *e, int rd, const CodegenLvalue *l,
                         int size, bool sgn);
VPRIV void virbuild_store(CodegenContext *e, int rs, const CodegenLvalue *l,
                          int size);
VPRIV int
virbuild_laddr(CodegenContext *e,
               const CodegenLvalue *
                   l); /* the address in a temporary (l's register is reused) */
VPRIV void
virbuild_copy(CodegenContext *e, int rdst, int rsrc,
              uint64_t n); /* n bytes; the address registers stay live */
VPRIV void virbuild_zero(CodegenContext *e, int rdst, uint64_t n);
/* integers: size 4 or 8 (the operation's width); results in a's register */
VPRIV CodegenValue virbuild_bin(
    CodegenContext *e, int op, int size, bool sgn, CodegenValue a,
    CodegenValue
        b); /* LEX_TOKEN_PLUS LEX_TOKEN_MINUS LEX_TOKEN_STAR LEX_TOKEN_SLASH LEX_TOKEN_PERCENT LEX_TOKEN_AMPERSAND LEX_TOKEN_PIPE LEX_TOKEN_CARET LEX_TOKEN_LESS_LESS LEX_TOKEN_GREATER_GREATER */
VPRIV void virbuild_switch_bitset(CodegenContext *e, int r, int size,
                                  const EmSwitchBitsetRecipe *recipe,
                                  uint32_t target, uint32_t dflt);
VPRIV void virbuild_switch_table(CodegenContext *e, int r, int size,
                                 const EmSwitchCase *cases, uint32_t n,
                                 uint32_t dflt);
VPRIV CodegenValue
virbuild_un(CodegenContext *e, int op, int size,
            CodegenValue a); /* LEX_TOKEN_MINUS LEX_TOKEN_TILDE */
VPRIV void
virbuild_ext(CodegenContext *e, int r, int from,
             bool sgn); /* low `from` bytes of r extended to 64 bits */
VPRIV CodegenValue virbuild_cmp(CodegenContext *e, int op, int size, bool sgn,
                                CodegenValue a, CodegenValue b); /* 0 or 1 */
VPRIV void virbuild_cmpbr(CodegenContext *e, int op, int size, bool sgn,
                          CodegenValue a, CodegenValue b,
                          uint32_t lbl); /* to lbl if a op b */
VPRIV void virbuild_brz(CodegenContext *e, CodegenValue a, int size, bool nz,
                        uint32_t lbl); /* to lbl if (a != 0) == nz */
/* floating point: float and double values in the CPU's float registers; long double as
   virbuild_ldmem says (true: by address, a 16-byte object, as records) */
VPRIV bool virbuild_ldmem();
/* __int128: by address too when virbuild_i128mem */
VPRIV bool virbuild_i128mem();
VPRIV CodegenValue virbuild_wconst(CodegenContext *e, I128 v);
VPRIV CodegenValue virbuild_wbitint(CodegenContext *e, CodegenValue v,
                                    unsigned bits, bool sgn);
/* Integer objects wider than 128 bits, canonical little-endian limbs. */
VPRIV CodegenValue virbuild_bigconst(CodegenContext *e, cc::AstQualifiedType t,
                                     const uint32_t *words, I128 small);
VPRIV CodegenValue virbuild_bigbin(CodegenContext *e, int op,
                                   cc::AstQualifiedType t, CodegenValue a,
                                   CodegenValue b);
VPRIV CodegenValue virbuild_bigcmp(CodegenContext *e, int op,
                                   cc::AstQualifiedType t, CodegenValue a,
                                   CodegenValue b);
VPRIV CodegenValue virbuild_bigcvt(CodegenContext *e, CodegenValue v,
                                   cc::AstQualifiedType from,
                                   cc::AstQualifiedType to);
VPRIV CodegenValue virbuild_wbin(CodegenContext *e, int op, bool sgn,
                                 CodegenValue a,
                                 CodegenValue b); /* b an int for << >> */
VPRIV CodegenValue
virbuild_wun(CodegenContext *e, int op,
             CodegenValue a); /* LEX_TOKEN_MINUS LEX_TOKEN_TILDE */
VPRIV CodegenValue virbuild_wcmp(CodegenContext *e, int op, bool sgn,
                                 CodegenValue a, CodegenValue b);
VPRIV CodegenValue
virbuild_wcvt(CodegenContext *e, CodegenValue v, cc::AstQualifiedType from,
              cc::AstQualifiedType to);      /* __int128 on either side */
VPRIV int virbuild_ftreg(CodegenContext *e); /* a free float temporary */
VPRIV CodegenValue virbuild_x86_instruction(CodegenContext *e, uint32_t n);
VPRIV CodegenValue virbuild_wasm_builtin(CodegenContext *e, uint32_t n);
/* the instruction that does `operation` (&, | or ^) with rv on the object at rp:
   what it held, in a new register; -1 where the target has none */
VPRIV int virbuild_atomic_bits(CodegenContext *e, int operation, int size,
                               int rp, int rv);
VPRIV CodegenValue virbuild_wasm_function_test(CodegenContext *e, uint32_t n);
VPRIV void virbuild_prefetch(CodegenContext *e, int r, int kind);
/* a shuffle of two 16-byte vectors at ra and rb into *d, bytes[16] the source
   of each result byte (16 up: the second operand, -1 any); false: none */
VPRIV bool virbuild_vector_shuffle(CodegenContext *e, const int *bytes, int ra,
                                   int rb, const CodegenLvalue *d);
/* a shuffle of any two vectors of `operand_bytes` at ra and rb into *d: lane k
   of `count` lanes of lane_bytes is lane from[k] of the two in a row, negative:
   any.  False: none */
VPRIV bool virbuild_vector_pick(CodegenContext *e, const int32_t *from,
                                uint32_t count, uint32_t lane_bytes, int ra,
                                int rb, uint64_t operand_bytes,
                                const CodegenLvalue *d);
/* a __builtin_convertvector of the vector at ra, from one 4-byte lane type to
   another, into *d; false: none, the caller does it lane by lane */
VPRIV bool virbuild_vector_choice(CodegenContext *e, bool larger,
                                  cc::AstQualifiedType vt, int ra, int rb,
                                  const CodegenLvalue *d);
VPRIV bool virbuild_vector_convert(CodegenContext *e, int ra,
                                   cc::AstQualifiedType from,
                                   cc::AstQualifiedType to,
                                   const CodegenLvalue *d);
/* a GNU vector operation with the CPU's vector instructions into *d; false:
   none, the caller does it lane by lane.  ra, rb: a vector operand's address,
   a scalar operand's value */
VPRIV bool virbuild_vector_operation(CodegenContext *e, int op,
                                     cc::AstQualifiedType vt, bool a_vector,
                                     bool b_vector, int ra, int rb,
                                     const CodegenLvalue *d, bool unary);
VPRIV CodegenValue
virbuild_fconst(CodegenContext *e, uint64_t bits,
                int size); /* a float (4) or double (8) constant */
VPRIV CodegenValue virbuild_fbin(CodegenContext *e, int op,
                                 cc::AstQualifiedType t, CodegenValue a,
                                 CodegenValue b); /* + - * / */
VPRIV CodegenValue virbuild_fneg(CodegenContext *e, cc::AstQualifiedType t,
                                 CodegenValue a);
/* fabs of a float or double (the VIR builder's; the others never call it) */
VPRIV CodegenValue virbuild_fabs(CodegenContext *e, cc::AstQualifiedType t,
                                 CodegenValue a);
VPRIV CodegenValue virbuild_fsqrt(CodegenContext *e, cc::AstQualifiedType t,
                                  CodegenValue a);
VPRIV CodegenValue virbuild_root4(CodegenContext *e, CodegenValue a);
VPRIV CodegenValue
virbuild_fcmp(CodegenContext *e, int op, cc::AstQualifiedType t, CodegenValue a,
              CodegenValue b); /* 0 or 1, false when unordered (but !=) */
VPRIV CodegenValue virbuild_cvt(
    CodegenContext *e, CodegenValue v, cc::AstQualifiedType from,
    cc::AstQualifiedType to); /* a float on either side (to may be _Bool) */
/* builtins the CPU does */
VPRIV void
virbuild_trap(CodegenContext *e); /* __builtin_trap, __builtin_unreachable */
VPRIV void virbuild_debugtrap(
    CodegenContext *e,
    uint32_t
        immediate); /* __builtin_debugtrap, __builtin_arm_trap: execution may resume */
VPRIV void virbuild_asm(CodegenContext *e, uint32_t n);
VPRIV void virbuild_barrier(
    CodegenContext *e); /* compiler barrier: no machine instruction */
VPRIV CodegenValue virbuild_set_jump(CodegenContext *e, int rbuf);
VPRIV void virbuild_long_jump(CodegenContext *e, int rbuf);
VPRIV CodegenValue virbuild_jump_frame(CodegenContext *e);
VPRIV CodegenValue virbuild_frame(
    CodegenContext *e, bool ret,
    uint32_t level); /* the return address (ret) or the frame address */
VPRIV CodegenValue virbuild_bitop(
    CodegenContext *e, int bi, int size,
    CodegenValue
        a); /* CC_BUILTIN_CLZ.. CC_BUILTIN_BSWAP64: a nonzero where the builtin requires it */
VPRIV CodegenValue virbuild_stack_allocate(
    CodegenContext *e, CodegenValue n); /* n bytes on the stack, 16-aligned */
VPRIV int virbuild_tlsaddr(
    CodegenContext *e, uint32_t ref,
    int model); /* a thread-local's address: 0 local-exec, 1 initial-exec, 2 general dynamic */
/* atomics at [rp], size 1, 2, 4, 8, sequentially consistent; the operand registers stay
   the caller's; a result is a new temporary, zero-extended:
   LOAD -> value; STORE rv; XCHG / XADD rv -> the old value; CAS: [rp] = rv if it holds
   rexp -> the old value; FENCE */
VPRIV int virbuild_atomic(CodegenContext *e, int op, int size, int rp, int rv,
                          int rexp);
VPRIV int
virbuild_spget(CodegenContext *e); /* the stack pointer in a temporary */
VPRIV void virbuild_spset(CodegenContext *e, int r);
VPRIV void virbuild_product_forget(
    CodegenContext *e,
    const CodegenValue &value); /* the stack pointer = r (r freed) */
VPRIV CodegenValue
virbuild_fbits(CodegenContext *e, CodegenValue v,
               int size); /* a float's bits in an integer register */
/* control */
VPRIV void
virbuild_dbgrow(CodegenContext *e,
                uint32_t loc); /* -g: line row at the next instruction */
VPRIV void virbuild_label(CodegenContext *e, uint32_t l);
VPRIV void virbuild_jump(CodegenContext *e, uint32_t l);
VPRIV void virbuild_jumpr(CodegenContext *e,
                          int r); /* to the address in r (computed goto) */
VPRIV void virbuild_named(
    CodegenContext *e,
    uint32_t
        ref); /* a label with a symbol name here (ref: CODEGEN_REFERENCE_LABEL, an address taken) */
/* calls: the arguments are in frame slots (8 bytes each, extended); ref: a direct callee, else fn */
VPRIV void virbuild_classify(CodegenContext *e, cc::AstQualifiedType t,
                             WalkArgument *a, bool unnamed);
/* arm64 Windows: a, classified, as an argument of a variadic function, named
   or not: its bytes in general registers, or by reference when over 16 */
VPRIV void virbuild_variadic_argument(const CodegenContext *e, WalkArgument *a);
/* r: a record result (its slot receives it), NULL otherwise; retsize/retsgn: a scalar result */
VPRIV CodegenValue virbuild_call(CodegenContext *e, uint32_t ref,
                                 CodegenValue *fn, const WalkArgument *a, int n,
                                 bool variadic, const WalkArgument *r,
                                 cc::AstQualifiedType rt);
/* Incoming arguments to their slots or selected register homes; a parameter
   left on the stack keeps the caller's location as its slot. */
VPRIV void virbuild_params(CodegenContext *e, WalkArgument *a, int n,
                           const WalkArgument *r, bool variadic);
VPRIV bool virbuild_tail_return(CodegenContext *e, uint32_t expr);
VPRIV void virbuild_ret(
    CodegenContext *e, CodegenValue *v, cc::AstQualifiedType t,
    uint32_t lbl); /* a scalar result of type t (v may be NULL), then to lbl */
VPRIV void
virbuild_retrec(CodegenContext *e, int raddr, const WalkArgument *r,
                uint32_t lbl); /* a record result from the object at raddr */
VPRIV CodegenValue virbuild_pcmpstr(CodegenContext *e, uint32_t n);
VPRIV void virbuild_variadic_start(CodegenContext *e,
                                   int rap); /* the va_list at rap */
VPRIV int virbuild_variadic_next(
    CodegenContext *e, int rap,
    cc::AstQualifiedType t); /* the next argument's address */
/* the function: before its body, and once it is generated (frame, prologue, output) */
VPRIV void virbuild_begin(CodegenContext *e, uint32_t s);
VPRIV void virbuild_locals_begin(CodegenContext *e, uint32_t s);
VPRIV bool virbuild_local(CodegenContext *e, uint32_t s, CodegenLvalue *l);
/* a parameter of the function (not of an inlined copy) whose frame slot holds its address: the
   Microsoft convention's by-reference arguments, used in place (PLAN-win64.md WIN2) */
VPRIV bool virbuild_byref(CodegenContext *e, uint32_t s);
/* VIR: a local declared without an initializer: its value is indeterminate from here (C11 6.2.4) */
VPRIV void virbuild_undecl(CodegenContext *e, const CodegenLvalue *l,
                           uint64_t size);
/* The walker hands out the frame offset off (negative, from the frame base)
   for size bytes at align: fresh, or an earlier slot of the same size and
   alignment made free again.  The same offset names different objects at
   different times; this is the only place a target learns when.  Called once
   per hand-out. */
VPRIV void virbuild_slot(CodegenContext *e, int64_t off, uint64_t size,
                         uint32_t align, int kind);
/* the object of type t at off: what the stack protector asks of it */
VPRIV void virbuild_slot_holds(CodegenContext *e, int64_t off,
                               cc::AstQualifiedType t);
VPRIV void virbuild_finish(CodegenContext *e, uint32_t s);
} // namespace codegen
