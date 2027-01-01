/*
 * reloc.h (x86-64): ELF relocation types for x86-64, the ones fixups carry when the object's machine
 * is EM_X86_64.
 *
 * Included by include/obj/obj.h, next to arm64's.  The values are the ELF numbers (the x86-64 psABI);
 * a type added here needs its encoding in arch/x64/obj/fixup.cpp and, for vlink, a case in the
 * relocation scan and apply (ld/).
 */
#ifndef VCC_X64_RELOC_H
#define VCC_X64_RELOC_H

inline constexpr int RX8664None = 0, RX866464 = 1, RX8664Pc32 = 2,
                     RX8664Got32 = 3, RX8664Plt32 = 4, RX8664Copy = 5,
                     RX8664GlobDat = 6, RX8664JumpSlot = 7, RX8664Relative = 8,
                     RX8664Gotpcrel = 9, RX866432 = 10, RX866432s = 11,
                     RX866416 = 12, RX8664Pc16 = 13, RX86648 = 14,
                     RX8664Pc8 = 15, RX8664Dtpmod64 = 16, RX8664Dtpoff64 = 17,
                     RX8664Tpoff64 = 18, RX8664Tlsgd = 19, RX8664Tlsld = 20,
                     RX8664Dtpoff32 = 21, RX8664Gottpoff = 22,
                     RX8664Tpoff32 = 23, RX8664Pc64 = 24, RX8664Gotoff64 = 25,
                     RX8664Gotpc32 = 26, RX8664Size32 = 32, RX8664Size64 = 33,
                     RX8664Gotpcrelx = 41, RX8664RexGotpcrelx = 42;

/* COFF-only fixup kinds (obj.h, "COFF"): no ELF number, never in an ELF object; above arm64's R_VCC_* */
inline constexpr int
    RVccCoffImgrel32 = 0x10010, /* sym@IMGREL, .rva: IMAGE_REL_AMD64_ADDR32NB */
    RVccCoffSecrel32 =
        0x10011, /* sym@SECREL32, .secrel32: IMAGE_REL_AMD64_SECREL */
    RVccCoffSection = 0x10012, /* .secidx: IMAGE_REL_AMD64_SECTION, 2 bytes */
    RVccCoffSymidx =
        0x10013, /* .symidx: the symbol's index in the symbol table, 4 bytes */
    RVccCoffWords18 =
        0x10014; /* arm64 .xdata: a distance in words, a word's low 18 bits */

#endif
