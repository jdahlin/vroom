/*
 * reloc.h (arm64): ELF relocation types for arm64, and vcc's own fixup types for what no ELF
 * relocation covers.
 *
 * Included by include/obj/obj.h; the assembler's fixups, the object writer and vlink's relocation
 * application use these.  The values are the ELF numbers (the aarch64 ELF ABI), listed only as far as
 * the kernel and the tests need: add one here with its number, then handle it in
 * arch/a64/obj/fixup.cpp and the linker's scan and apply.  R_VCC_* are internal and never reach a
 * written object: R_VCC_ABS8 is a 1-byte datum that must be resolved at assembly time, and the TLVP
 * pair is Mach-O's thread-local descriptor.
 */
#ifndef VCC_A64_RELOC_H
#define VCC_A64_RELOC_H

/* The relocation types the kernel uses (plus a few neighbours). */
enum {
    RAarch64None = 0,
    RAarch64TlsdescCall = 569,
    RAarch64TlsDtprel64 = 1029,
    RAarch64MovwPrelG0 = 287,
    RAarch64MovwPrelG0Nc = 288,
    RAarch64MovwPrelG1 = 289,
    RAarch64MovwPrelG1Nc = 290,
    RAarch64MovwPrelG2 = 291,
    RAarch64MovwPrelG2Nc = 292,
    RAarch64MovwPrelG3 = 293,
    RAarch64GotLdPrel19 = 309,
    RAarch64TlsldMovwDtprelG2 = 523,
    RAarch64TlsldMovwDtprelG1 = 524,
    RAarch64TlsldMovwDtprelG1Nc = 525,
    RAarch64TlsldMovwDtprelG0 = 526,
    RAarch64TlsldMovwDtprelG0Nc = 527,
    RAarch64TlsldAddDtprelHi12 = 528,
    RAarch64TlsldAddDtprelLo12 = 529,
    RAarch64TlsldAddDtprelLo12Nc = 530,
    RAarch64TlsldLdst8DtprelLo12 = 531, /* +2 per size, +1 for _NC; 128: 572 */
    RAarch64TlsieMovwGottprelG1 = 539,
    RAarch64TlsieMovwGottprelG0Nc = 540,
    RAarch64TlsieAdrGottprelPage21 = 541,
    RAarch64TlsieLd64GottprelLo12Nc = 542,
    RAarch64TlsieLdGottprelPrel19 = 543,
    RAarch64TlsleMovwTprelG2 = 544,
    RAarch64TlsleMovwTprelG1 = 545,
    RAarch64TlsleMovwTprelG1Nc = 546,
    RAarch64TlsleMovwTprelG0 = 547,
    RAarch64TlsleMovwTprelG0Nc = 548,
    RAarch64TlsleAddTprelHi12 = 549,
    RAarch64TlsleAddTprelLo12 = 550,
    RAarch64TlsleAddTprelLo12Nc = 551,
    RAarch64TlsleLdst8TprelLo12 = 552, /* +2 per size, +1 for _NC; 128: 570 */
    RAarch64TlsdescLdPrel19 = 560,
    RAarch64TlsdescAdrPage21 = 562,
    RAarch64TlsdescLd64Lo12 = 563,
    RAarch64TlsdescAddLo12 = 564,
    RAarch64Abs64 = 257,
    RAarch64Abs32 = 258,
    RAarch64Abs16 = 259,
    RAarch64Prel64 = 260,
    RAarch64Prel32 = 261,
    RAarch64Prel16 = 262,
    RAarch64MovwUabsG0 = 263,
    RAarch64MovwUabsG0Nc = 264,
    RAarch64MovwUabsG1 = 265,
    RAarch64MovwUabsG1Nc = 266,
    RAarch64MovwUabsG2 = 267,
    RAarch64MovwUabsG2Nc = 268,
    RAarch64MovwUabsG3 = 269,
    RAarch64MovwSabsG0 = 270,
    RAarch64MovwSabsG1 = 271,
    RAarch64MovwSabsG2 = 272,
    RAarch64LdPrelLo19 = 273,
    RAarch64AdrPrelLo21 = 274,
    RAarch64AdrPrelPgHi21 = 275,
    RAarch64AdrPrelPgHi21Nc = 276,
    RAarch64AddAbsLo12Nc = 277,
    RAarch64Ldst8AbsLo12Nc = 278,
    RAarch64Tstbr14 = 279,
    RAarch64Condbr19 = 280,
    RAarch64Jump26 = 282,
    RAarch64Call26 = 283,
    RAarch64Ldst16AbsLo12Nc = 284,
    RAarch64Ldst32AbsLo12Nc = 285,
    RAarch64Ldst64AbsLo12Nc = 286,
    RAarch64Ldst128AbsLo12Nc = 299,
    RAarch64AdrGotPage = 311,
    RAarch64Ld64GotLo12Nc = 312,
    /* internal: 1-byte data (no ELF relocation exists; must resolve) */
    RVccAbs8 = 0x10001,
    /* internal, Mach-O only: thread-local variable descriptor (TLVP) page / page offset */
    RAarch64Gotpcrel32 = 315,
    RVccTlvpPage21 = 0x10002,
    RVccTlvpPageoff12 = 0x10003,
};

#endif
