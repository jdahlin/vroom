/*
 * COFF and PE constants and on-disk layouts (the Microsoft PE/COFF
 * specification), shared by the COFF object writer (platform/win/coff.cpp, in
 * the obj module) and vlink's PE linker (platform/win/pe-*.c).  Only
 * fixed-width fields; files are read with the pe_rd* helpers, never by
 * casting, because input objects need not be aligned.
 */
#ifndef VCC_PLATFORM_WIN_COFF_FORMAT_H
#define VCC_PLATFORM_WIN_COFF_FORMAT_H
#include <stdint.h>
#include <string.h>
#include "common/bytes.h"

enum {
    ImageFileMachineUnknown = 0,
    ImageFileMachineAmd64 = 0x8664,
    ImageFileMachineI386 = 0x14c,
    ImageFileMachineArm64 = 0xaa64,

    /* file header characteristics */
    ImageFileRelocsStripped = 0x0001,
    ImageFileExecutableImage = 0x0002,
    ImageFileLargeAddressAware = 0x0020,
    ImageFileDebugStripped = 0x0200,
    ImageFileDll = 0x2000,

    /* section characteristics */
    ImageScnTypeNoPad = 0x00000008,
    ImageScnCntCode = 0x00000020,
    ImageScnCntInitializedData = 0x00000040,
    ImageScnCntUninitializedData = 0x00000080,
    ImageScnLnkOther = 0x00000100,
    ImageScnLnkInfo = 0x00000200,
    ImageScnLnkRemove = 0x00000800,
    ImageScnLnkComdat = 0x00001000,
    ImageScnGprel = 0x00008000,
    ImageScnAlign1bytes = 0x00100000,
    ImageScnAlign2bytes = 0x00200000,
    ImageScnAlign4bytes = 0x00300000,
    ImageScnAlign8bytes = 0x00400000,
    ImageScnAlign16bytes = 0x00500000,
    ImageScnAlignMask = 0x00f00000,
    ImageScnLnkNrelocOvfl = 0x01000000,
    ImageScnMemDiscardable = 0x02000000,
    ImageScnMemNotCached = 0x04000000,
    ImageScnMemNotPaged = 0x08000000,
    ImageScnMemShared = 0x10000000,
    ImageScnMemExecute = 0x20000000,
    ImageScnMemRead = 0x40000000,
    ImageScnMemWrite = 0x80000000,

    /* symbols */
    ImageSymUndefined = 0,
    ImageSymAbsolute = -1,
    ImageSymDebug = -2,
    ImageSymClassExternal = 2,
    ImageSymClassStatic = 3,
    ImageSymClassLabel = 6,
    ImageSymClassFunction = 101,
    ImageSymClassFile = 103,
    ImageSymClassSection = 104,
    ImageSymClassWeakExternal = 105,
    ImageSymDtypeFunction = 2,
    ImageSymTypeNull = 0,
    ImageWeakExternSearchNolibrary = 1,
    ImageWeakExternSearchLibrary = 2,
    ImageWeakExternSearchAlias = 3,
    ImageWeakExternAntiDependency = 4,

    /* COMDAT selection */
    ImageComdatSelectNoduplicates = 1,
    ImageComdatSelectAny = 2,
    ImageComdatSelectSameSize = 3,
    ImageComdatSelectExactMatch = 4,
    ImageComdatSelectAssociative = 5,
    ImageComdatSelectLargest = 6,
    ImageComdatSelectNewest = 7,

    /* x86-64 relocations */
    ImageRelAmd64Absolute = 0,
    ImageRelAmd64Addr64 = 1,
    ImageRelAmd64Addr32 = 2,
    ImageRelAmd64Addr32nb = 3,
    ImageRelAmd64Rel32 = 4,
    ImageRelAmd64Rel321 = 5,
    ImageRelAmd64Rel322 = 6,
    ImageRelAmd64Rel323 = 7,
    ImageRelAmd64Rel324 = 8,
    ImageRelAmd64Rel325 = 9,
    ImageRelAmd64Section = 10,
    ImageRelAmd64Secrel = 11,
    ImageRelAmd64Secrel7 = 12,
    ImageRelAmd64Token = 13,
    ImageRelAmd64Srel32 = 14,
    ImageRelAmd64Pair = 15,
    ImageRelAmd64Sspan32 = 16,

    /* arm64 relocations ("ARM64 Processors") */
    ImageRelArm64Absolute = 0,
    ImageRelArm64Addr32 = 1,
    ImageRelArm64Addr32nb = 2,
    ImageRelArm64Branch26 = 3,
    ImageRelArm64PagebaseRel21 = 4,
    ImageRelArm64Rel21 = 5,
    ImageRelArm64Pageoffset12a = 6,
    ImageRelArm64Pageoffset12l = 7,
    ImageRelArm64Secrel = 8,
    ImageRelArm64SecrelLow12a = 9,
    ImageRelArm64SecrelHigh12a = 10,
    ImageRelArm64SecrelLow12l = 11,
    ImageRelArm64Token = 12,
    ImageRelArm64Section = 13,
    ImageRelArm64Addr64 = 14,
    ImageRelArm64Branch19 = 15,
    ImageRelArm64Branch14 = 16,
    ImageRelArm64Rel32 = 17,

    /* base relocations */
    ImageRelBasedAbsolute = 0,
    ImageRelBasedHighlow = 3,
    ImageRelBasedDir64 = 10,

    /* optional header */
    Pe32plusMagic = 0x20b,
    ImageSubsystemUnknown = 0,
    ImageSubsystemNative = 1,
    ImageSubsystemWindowsGui = 2,
    ImageSubsystemWindowsCui = 3,
    ImageSubsystemPosixCui = 7,
    ImageSubsystemWindowsCeGui = 9,
    ImageSubsystemEfiApplication = 10,
    ImageSubsystemEfiBootServiceDriver = 11,
    ImageSubsystemEfiRuntimeDriver = 12,
    ImageSubsystemEfiRom = 13,
    ImageSubsystemXbox = 14,
    ImageSubsystemWindowsBootApplication = 16,
    ImageDllCharacteristicsHighEntropyVa = 0x0020,
    ImageDllCharacteristicsDynamicBase = 0x0040,
    ImageDllCharacteristicsForceIntegrity = 0x0080,
    ImageDllCharacteristicsNxCompat = 0x0100,
    ImageDllCharacteristicsNoIsolation = 0x0200,
    ImageDllCharacteristicsNoSeh = 0x0400,
    ImageDllCharacteristicsNoBind = 0x0800,
    ImageDllCharacteristicsAppcontainer = 0x1000,
    ImageDllCharacteristicsGuardCf = 0x4000,
    ImageDllCharacteristicsTerminalServerAware = 0x8000,

    /* data directories */
    PeDirExport = 0,
    PeDirImport = 1,
    PeDirResource = 2,
    PeDirException = 3,
    PeDirCertificate = 4,
    PeDirBasereloc = 5,
    PeDirDebug = 6,
    PeDirArchitecture = 7,
    PeDirGlobalptr = 8,
    PeDirTls = 9,
    PeDirLoadConfig = 10,
    PeDirBoundImport = 11,
    PeDirIat = 12,
    PeDirDelayImport = 13,
    PeDirClr = 14,
    PeDirCount = 16,

    ImageDebugTypeCodeview = 2,

    /* short import records (import libraries) */
    ImportObjectHdrSig2 = 0xffff,
    ImportCode = 0,
    ImportData = 1,
    ImportConst = 2,
    ImportOrdinal = 0,
    ImportName = 1,
    ImportNameNoprefix = 2,
    ImportNameUndecorate = 3,
    ImportNameExportas = 4,
};

/* sizes of the on-disk records */
enum {
    CoffFileHeaderSize = 20,
    CoffSectionHeaderSize = 40,
    CoffSymbolSize = 18,
    CoffRelocationSize = 10,
    CoffImportHeaderSize = 20,
    PeDosHeaderSize = 64,
    Pe32plusOptionalHeaderSize = 240,
    PeImportDirectorySize = 20,
    PeExportDirectorySize = 40,
    PeDebugDirectorySize = 28,
    PeTlsDirectory64Size = 40,
};

/* a COFF section header, decoded */
struct CoffSectionHeader {
    char name
        [9]; /* the 8 bytes, NUL-terminated (a /N long name is resolved by the reader) */
    uint32_t virtual_size, virtual_address, size_of_raw_data,
        pointer_to_raw_data;
    uint32_t pointer_to_relocations, pointer_to_linenumbers;
    uint32_t
        number_of_relocations; /* the 16-bit field, or the overflow count */
    uint16_t number_of_linenumbers;
    uint32_t characteristics;
};

/* alignment of a section from its characteristics (llvm::object::coff_section::getAlignment) */
static inline uint32_t coff_section_alignment(uint32_t characteristics)
{
    if (characteristics & ImageScnTypeNoPad)
        return 1;
    uint32_t shift = (characteristics >> 20) & 0xf;
    if (shift) {
        return 1u << (shift - 1);
    }
    return 16;
}

#endif
