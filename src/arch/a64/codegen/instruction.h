/* vcc code generator, arm64: registers, condition codes and the instruction records
 * the code generator builds (included by codegen/internal.cppm before the emitter state) */

/* ---------------- instruction records ---------------- */

/* registers: 0-30 x0-x30, ZR, SP, A64_REGISTER_FRAME (pseudo base of stack slots) */
enum {
    RFp = 29,
    RLr = 30,
    Zr = 31,
    Sp = 32,
    A64RegisterFrame = 33,
    RX16 = 16,
    RX17 = 17
};
/* frame base of a realigned dynamic frame (ecx.falign, a64_function_finish) */
inline constexpr int A64_REGISTER_FRAME_BASE = 28;

enum {
    A64OpLabel, /* label */
    A64OpRaw, /* off: text pool offset, ref: length; cond 1: inline asm (//APP in -S), A64_RAW_HAS_REGISTER_MASKS: with its registers */
    /* rd = rn op (rm << sh); cond: shift kind (0 lsl, 1 lsr, 2 asr); A64_OP_ADD/A64_OP_SUB/A64_OP_ADDS/A64_OP_SUBS also
	 * 8 + option: rm extended (option 0-7 uxtb uxth uxtw uxtx sxtb sxth sxtw sxtx), then << sh (0-4) */
    A64OpAdd,
    A64OpSub,
    A64OpAdds,
    A64OpSubs,
    A64OpAnd,
    A64OpOrr,
    A64OpEor,
    A64OpAnds,
    A64OpBic,
    A64OpOrn,
    A64OpEon,
    A64OpBics,
    A64OpAdc,
    A64OpSbc,
    A64OpAdcs,
    A64OpSbcs,
    /* rd = rn op imm (any value: the backend splits or materialises) */
    A64OpAddi,
    A64OpSubi,
    A64OpAddsi,
    A64OpSubsi,
    A64OpAndi,
    A64OpOrri,
    A64OpEori,
    A64OpAndsi,
    A64OpMovi, /* rd = imm */
    A64OpMov,  /* rd = rn (either may be SP) */
    A64OpMadd,
    A64OpMsub, /* rd = ra +- rn * rm */
    A64OpSmaddl,
    A64OpUmaddl, /* x: rd = ra + wn * wm, both extended (signed, unsigned) */
    A64OpSdiv,
    A64OpUdiv,
    A64OpSmulh,
    A64OpUmulh,
    A64OpLslv,
    A64OpLsrv,
    A64OpAsrv,
    A64OpSbfm,
    A64OpUbfm,
    A64OpBfm, /* imm: immr, sh: imms */
    A64OpCsel,
    A64OpCsinc,
    A64OpCsinv,
    A64OpCsneg, /* cond */
    A64OpClz,
    A64OpCls,
    A64OpRbit,
    A64OpRev,
    A64OpRev16,
    A64OpRev32,
    /* memory: sz = log2 bytes; cond: 0 zero-extend, 1 sign-extend to x, 2 to w; [rn + imm] */
    A64OpLd,
    A64OpSt,
    /* [rn + (rm extended by ra, shifted left by sz when sh)]: ra 2 uxtw, 3 lsl (x), 6 sxtw; sz, cond as A64_OP_LD */
    A64OpLdx,
    A64OpStx,
    A64OpLdp,
    A64OpStp, /* regs rd, ra (shift: an A64PairKind); [rn + imm]; cond: 0 offset, 1 pre-index, 2 post-index (x alone) */
    /* symbol references: ref (see refs below), off: addend */
    A64OpAdrp,  /* rd = page(ref + off) */
    A64OpAddlo, /* rd = rn + lo12(ref + off) */
    A64OpLdlo,
    A64OpStlo,  /* [rn + lo12(ref + off)], sz/cond as A64_OP_LD */
    A64OpLdgot, /* rd = address of ref through the GOT (weak undefined) */
    A64OpAdr,   /* rd = local label */
    A64OpB,
    A64OpBc, /* label; A64_OP_BC: cond */
    A64OpCbz,
    A64OpCbnz, /* rd, label */
    A64OpTbz,
    A64OpTbnz, /* rd, sh: the bit (sz 1 when it is 32-63), label (+-32 KB: a64_function_finish relaxes) */
    A64OpBl,   /* ref */
    A64OpBlr,
    A64OpBr, /* rn */
    A64OpRet,
    A64OpBrk,  /* imm */
    A64OpPrfm, /* [rn] */
    A64OpMrs,  /* rd, ref: raw text (system register name) */
    IMovsp,    /* frame setup pseudo (see finish) */
    A64OpNop,
    A64OpWord, /* imm: an encoded instruction (registers already in it) */
    A64OpTlv, /* x0 = address of thread-local ref; cond 0: Darwin TLV descriptor call (clobbers x16, lr),
			 * A64_TLS_LOCAL_EXEC/A64_TLS_INITIAL_EXEC: ELF via tpidr_el0 (clobbers x1), A64_TLS_DESCRIPTOR: ELF TLSDESC call (x1, lr) */
    A64OpJt, /* jump table dispatch: rd = index (already bounds-checked; cond 2: a w register, uxtw), label: the table; expanded by a64_function_finish
			 * (adr x16; add x17; ldrsw x17; add x16; br x16), every target label is CODEGEN_LABEL_EXTERNAL */
    A64OpJte, /* a table word: label (off) - ref, both labels, in bytes */
    A64OpTail, /* ref: direct sibling target; cond 0 terminal marker, 1 branch after epilogue;
			 * VIR, anywhere in the body: 2 a sibling call to ref, 3 to the address in rn (expanded by
			 * a64_function_finish: the epilogue, then b ref or br x16); 4 a return: the epilogue and ret when
			 * it is short, else b label (the shared epilogue at the end) */
    A64OpLdf,
    A64OpStf, /* FP register rd (v0-v31; sz 2: s, 3: d, 4: q) and [rn + imm] (VIR's lowering) */
};

enum {
    A64TlsLocalExec = 1,
    A64TlsInitialExec,
    A64TlsDescriptor,
    A64TlsWindows /* _tls_index and the thread block's array */
}; /* A64_OP_TLV.cond on ELF */
/* A64_OP_BL/A64_OP_BLR.cond: sh is the mask of the x0-x7 the call's arguments are in (VIR's lowering;
 * otherwise a call reads x0-x8) */
inline constexpr auto A64_CALL_ARGUMENT_REGISTERS = 0xa5;
/* ... and of a preserve_none callee: it reads x20-x28 and x0-x7, and writes x19-x28 too.  A64_OP_TAIL.sz is 1 for a jump to
 * one */
inline constexpr auto A64_CALL_PRESERVE_NONE = 0xa6;
/* shift of a volatile A64_OP_LD, LDF, ST or STF (VIR's lowering): not merged with its neighbours */
inline constexpr auto A64_ACCESS_VOLATILE = 1;
/* A64_OP_LDP.shift and A64_OP_STP.shift: the registers */
enum class A64PairKind : uint8_t { X, W, SignedW, S, D, Q };
enum {
    A64ConditionEq,
    A64ConditionNe,
    A64ConditionHs,
    A64ConditionLo,
    A64ConditionMi,
    A64ConditionPl,
    A64ConditionVs,
    A64ConditionVc,
    A64ConditionHi,
    A64ConditionLs,
    A64ConditionGe,
    A64ConditionLt,
    A64ConditionGt,
    A64ConditionLe,
    A64ConditionAl
};

/* A64_OP_RAW cond 2: inline asm whose registers follow its text: uint64_t reads, writes */
inline constexpr auto A64_RAW_HAS_REGISTER_MASKS = 2;

/* lrefc: a label that inline asm (asm goto) or a label address (&&l) may reach */
inline constexpr uint32_t CODEGEN_LABEL_EXTERNAL = 1u << 31;

/* A64_OP_NOP.cond: where VIR's lowering wants the prologue (shrink-wrapping: the records in front
 * of it run without the frame; a64_function_finish checks that they can, else it goes to the top) */
enum {
    A64NopPrologue = 0xc0,
    /* Windows: a whole epilogue (frame-windows.cpp) */
    A64NopWindowsEpilogue = 0xc4
};
/* A64_OP_TAIL.sh: 1 on a return or sibling call (cond 2-4) in front of A64_NOP_PROLOGUE: no epilogue */

struct A64Record {
    uint8_t opcode,
        size; /* sz: 1 = 64-bit (x), 0 = 32-bit (w); memory: log2 bytes */
    uint8_t rd, rn, rm, ra;
    uint8_t condition, shift;
    union {
        int64_t immediate;
        struct {
            int32_t offset;
            uint32_t reference;
        };
        uint32_t label;
    };
};
