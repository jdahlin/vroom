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
    R_AARCH64_NONE = 0,
    R_AARCH64_TLSDESC_CALL = 569,
    R_AARCH64_TLS_DTPREL64 = 1029,
    R_AARCH64_MOVW_PREL_G0 = 287,
    R_AARCH64_MOVW_PREL_G0_NC = 288,
    R_AARCH64_MOVW_PREL_G1 = 289,
    R_AARCH64_MOVW_PREL_G1_NC = 290,
    R_AARCH64_MOVW_PREL_G2 = 291,
    R_AARCH64_MOVW_PREL_G2_NC = 292,
    R_AARCH64_MOVW_PREL_G3 = 293,
    R_AARCH64_GOT_LD_PREL19 = 309,
    R_AARCH64_TLSLD_MOVW_DTPREL_G2 = 523,
    R_AARCH64_TLSLD_MOVW_DTPREL_G1 = 524,
    R_AARCH64_TLSLD_MOVW_DTPREL_G1_NC = 525,
    R_AARCH64_TLSLD_MOVW_DTPREL_G0 = 526,
    R_AARCH64_TLSLD_MOVW_DTPREL_G0_NC = 527,
    R_AARCH64_TLSLD_ADD_DTPREL_HI12 = 528,
    R_AARCH64_TLSLD_ADD_DTPREL_LO12 = 529,
    R_AARCH64_TLSLD_ADD_DTPREL_LO12_NC = 530,
    R_AARCH64_TLSLD_LDST8_DTPREL_LO12 =
        531, /* +2 per size, +1 for _NC; 128: 572 */
    R_AARCH64_TLSIE_MOVW_GOTTPREL_G1 = 539,
    R_AARCH64_TLSIE_MOVW_GOTTPREL_G0_NC = 540,
    R_AARCH64_TLSIE_ADR_GOTTPREL_PAGE21 = 541,
    R_AARCH64_TLSIE_LD64_GOTTPREL_LO12_NC = 542,
    R_AARCH64_TLSIE_LD_GOTTPREL_PREL19 = 543,
    R_AARCH64_TLSLE_MOVW_TPREL_G2 = 544,
    R_AARCH64_TLSLE_MOVW_TPREL_G1 = 545,
    R_AARCH64_TLSLE_MOVW_TPREL_G1_NC = 546,
    R_AARCH64_TLSLE_MOVW_TPREL_G0 = 547,
    R_AARCH64_TLSLE_MOVW_TPREL_G0_NC = 548,
    R_AARCH64_TLSLE_ADD_TPREL_HI12 = 549,
    R_AARCH64_TLSLE_ADD_TPREL_LO12 = 550,
    R_AARCH64_TLSLE_ADD_TPREL_LO12_NC = 551,
    R_AARCH64_TLSLE_LDST8_TPREL_LO12 =
        552, /* +2 per size, +1 for _NC; 128: 570 */
    R_AARCH64_TLSDESC_LD_PREL19 = 560,
    R_AARCH64_TLSDESC_ADR_PAGE21 = 562,
    R_AARCH64_TLSDESC_LD64_LO12 = 563,
    R_AARCH64_TLSDESC_ADD_LO12 = 564,
    R_AARCH64_ABS64 = 257,
    R_AARCH64_ABS32 = 258,
    R_AARCH64_ABS16 = 259,
    R_AARCH64_PREL64 = 260,
    R_AARCH64_PREL32 = 261,
    R_AARCH64_PREL16 = 262,
    R_AARCH64_MOVW_UABS_G0 = 263,
    R_AARCH64_MOVW_UABS_G0_NC = 264,
    R_AARCH64_MOVW_UABS_G1 = 265,
    R_AARCH64_MOVW_UABS_G1_NC = 266,
    R_AARCH64_MOVW_UABS_G2 = 267,
    R_AARCH64_MOVW_UABS_G2_NC = 268,
    R_AARCH64_MOVW_UABS_G3 = 269,
    R_AARCH64_MOVW_SABS_G0 = 270,
    R_AARCH64_MOVW_SABS_G1 = 271,
    R_AARCH64_MOVW_SABS_G2 = 272,
    R_AARCH64_LD_PREL_LO19 = 273,
    R_AARCH64_ADR_PREL_LO21 = 274,
    R_AARCH64_ADR_PREL_PG_HI21 = 275,
    R_AARCH64_ADR_PREL_PG_HI21_NC = 276,
    R_AARCH64_ADD_ABS_LO12_NC = 277,
    R_AARCH64_LDST8_ABS_LO12_NC = 278,
    R_AARCH64_TSTBR14 = 279,
    R_AARCH64_CONDBR19 = 280,
    R_AARCH64_JUMP26 = 282,
    R_AARCH64_CALL26 = 283,
    R_AARCH64_LDST16_ABS_LO12_NC = 284,
    R_AARCH64_LDST32_ABS_LO12_NC = 285,
    R_AARCH64_LDST64_ABS_LO12_NC = 286,
    R_AARCH64_LDST128_ABS_LO12_NC = 299,
    R_AARCH64_ADR_GOT_PAGE = 311,
    R_AARCH64_LD64_GOT_LO12_NC = 312,
    /* internal: 1-byte data (no ELF relocation exists; must resolve) */
    R_VCC_ABS8 = 0x10001,
    /* internal, Mach-O only: thread-local variable descriptor (TLVP) page / page offset */
    R_VCC_TLVP_PAGE21 = 0x10002,
    R_VCC_TLVP_PAGEOFF12 = 0x10003,
};

#endif
