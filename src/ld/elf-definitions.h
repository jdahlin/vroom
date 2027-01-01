/*
 * Minimal ELF64 definitions for vld/vobjcopy/vnm (macOS has no <elf.h>).
 * Readers only; the assembler's src/elf.h is separate on purpose.
 */
#ifndef VCC_LDELF_H
#define VCC_LDELF_H
#include <array>
#include <stdint.h>

namespace ld
{

struct ElfFileHeader {
    std::array<uint8_t, 16> e_ident;
    uint16_t e_type, e_machine;
    uint32_t e_version;
    uint64_t e_entry, e_phoff, e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx;
};
struct ElfSectionHeader {
    uint32_t sh_name, sh_type;
    uint64_t sh_flags, sh_addr, sh_offset, sh_size;
    uint32_t sh_link, sh_info;
    uint64_t sh_addralign, sh_entsize;
};
struct ElfSymbol {
    uint32_t st_name;
    uint8_t st_info, st_other;
    uint16_t st_shndx;
    uint64_t st_value, st_size;
};
struct ElfRela {
    uint64_t r_offset, r_info;
    int64_t r_addend;
};
struct ElfProgramHeader {
    uint32_t p_type, p_flags;
    uint64_t p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align;
};

inline constexpr int ShtNull = 0, ShtProgbits = 1, ShtSymtab = 2, ShtStrtab = 3,
                     ShtRela = 4, ShtHash = 5, ShtDynamic = 6, ShtNote = 7,
                     ShtNobits = 8, ShtRel = 9, ShtDynsym = 11,
                     ShtInitArray = 14, ShtFiniArray = 15, ShtPreinitArray = 16,
                     ShtGroup = 17, ShtSymtabShndx = 18,
                     ShtLlvmAddrsig = 0x6fff4c03;
inline constexpr uint32_t ShfWrite = 1, ShfAlloc = 2, ShfExecinstr = 4,
                          ShfMerge = 0x10, ShfStrings = 0x20,
                          ShfInfoLink = 0x40, ShfGroup = 0x200, ShfTls = 0x400,
                          ShfCompressed = 0x800, ShfExclude = 0x80000000u;
inline constexpr int StbLocal = 0, StbGlobal = 1, StbWeak = 2;
inline constexpr int SttNotype = 0, SttObject = 1, SttFunc = 2, SttSection = 3,
                     SttFile = 4, SttTls = 6;
inline constexpr int StvDefault = 0, StvInternal = 1, StvHidden = 2,
                     StvProtected = 3;
/* in st_other beside the visibility: STO_AARCH64_VARIANT_PCS */
inline constexpr uint8_t StoAarch64VariantPcs = 0x80;
inline constexpr int ShnUndef = 0, ShnLoreserve = 0xff00, ShnAbs = 0xfff1,
                     ShnCommon = 0xfff2, ShnXindex = 0xffff;
inline constexpr int PtLoad = 1, PtDynamic = 2, PtNote = 4, PtPhdr = 6,
                     PtTls = 7, PtGnuStack = 0x6474e551,
                     PtGnuRelro = 0x6474e552, PtGnuEhFrame = 0x6474e550;
inline constexpr int PfX = 1, PfW = 2, PfR = 4;
inline constexpr int RAarch64None = 0, RAarch64Abs64 = 257, RAarch64Abs32 = 258,
                     RAarch64Abs16 = 259, RAarch64Prel64 = 260,
                     RAarch64Prel32 = 261, RAarch64Prel16 = 262,
                     RAarch64LdPrelLo19 = 273, RAarch64AdrPrelLo21 = 274,
                     RAarch64AdrPrelPgHi21 = 275, RAarch64AddAbsLo12Nc = 277,
                     RAarch64Ldst8AbsLo12Nc = 278, RAarch64Jump26 = 282,
                     RAarch64Call26 = 283, RAarch64Ldst16AbsLo12Nc = 284,
                     RAarch64Ldst32AbsLo12Nc = 285,
                     RAarch64Ldst64AbsLo12Nc = 286,
                     RAarch64Ldst128AbsLo12Nc = 299, RAarch64AdrGotPage = 311,
                     RAarch64Ld64GotLo12Nc = 312,
                     RAarch64TlsieAdrGottprelPage21 = 541,
                     RAarch64TlsieLd64GottprelLo12Nc = 542,
                     RAarch64TlsleAddTprelHi12 = 549,
                     RAarch64TlsleAddTprelLo12 = 550,
                     RAarch64TlsleAddTprelLo12Nc = 551,
                     RAarch64TlsdescAdrPage21 = 562,
                     RAarch64TlsdescLd64Lo12 = 563,
                     RAarch64TlsdescAddLo12 = 564, RAarch64TlsdescCall = 569,
                     RAarch64TlsDtprel64 = 1029, RAarch64Copy = 1024,
                     RAarch64GlobDat = 1025, RAarch64JumpSlot = 1026,
                     RAarch64Relative = 1027, RAarch64Irelative = 1032;

} // namespace ld
#endif
