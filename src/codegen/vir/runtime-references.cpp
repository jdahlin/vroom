/* runtime-references.cpp: the references to the runtime's functions (libgcc's, compiler-rt's) that a front end calls
   by gen::Runtime, and MinGW's __main. */
module;

#include <math.h>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <utility>
#include "common/literal.h"

module codegen;

import :internal;
import :function;
import :builder;

extern "C++" {

namespace codegen::gen
{
uint32_t mingw_main_reference()
{
    return fixed_reference(FnMain);
}

uint32_t runtime_reference(Runtime h)
{
    static constexpr std::array helpers = {
        CodegenLibraryUdivti3,
        CodegenLibraryDivti3,
        CodegenLibraryUmodti3,
        CodegenLibraryModti3,
        CodegenLibraryFloattisf,
        CodegenLibraryFloattidf,
        CodegenLibraryFloatuntisf,
        CodegenLibraryFloatuntidf,
        CodegenLibraryFixsfti,
        CodegenLibraryFixdfti,
        CodegenLibraryFixunssfti,
        CodegenLibraryFixunsdfti,
        CodegenLibraryAddtf3,
        CodegenLibrarySubtf3,
        CodegenLibraryMultf3,
        CodegenLibraryDivtf3,
        CodegenLibraryEqtf2,
        CodegenLibraryNetf2,
        CodegenLibraryLttf2,
        CodegenLibraryLetf2,
        CodegenLibraryGttf2,
        CodegenLibraryGetf2,
        CodegenLibraryExtenddftf2,
        CodegenLibraryExtendsftf2,
        CodegenLibraryTrunctfdf2,
        CodegenLibraryTrunctfsf2,
        CodegenLibraryFloatsitf,
        CodegenLibraryFloatditf,
        CodegenLibraryFloatunsitf,
        CodegenLibraryFloatunditf,
        CodegenLibraryFloattitf,
        CodegenLibraryFloatuntitf,
        CodegenLibraryFixtfsi,
        CodegenLibraryFixtfdi,
        CodegenLibraryFixunstfsi,
        CodegenLibraryFixunstfdi,
        CodegenLibraryFixtfti,
        CodegenLibraryFixunstfti,
        CodegenLibraryExtendxftf2,
        CodegenLibraryTrunctfxf2,
        CodegenLibraryTruncsfbf2,
        CodegenLibraryTruncdfbf2,
        CodegenLibraryTruncxfbf2,
        CodegenLibraryTrunctfbf2,
        CodegenLibraryExtendhfsf2,
        CodegenLibraryTruncsfhf2,
        CodegenLibraryTruncdfhf2,
        CodegenLibraryTruncxfhf2,
        CodegenLibraryTrunctfhf2,
        CodegenLibraryFloattixf,
        CodegenLibraryFloatuntixf,
        CodegenLibraryFixxfti,
        CodegenLibraryFixunsxfti,
        CodegenLibraryMulsc3,
        CodegenLibraryMuldc3,
        CodegenLibraryDivsc3,
        CodegenLibraryDivdc3,
        CodegenLibraryMulxc3,
        CodegenLibraryDivxc3,
        CodegenLibraryMultc3,
        CodegenLibraryDivtc3,
        CodegenLibraryAtomicLoad,
        CodegenLibraryAtomicStore,
        CodegenLibraryAtomicExchange,
        CodegenLibraryAtomicCompareExchange,
        CodegenLibraryAtomicLoad16,
        CodegenLibraryAtomicStore16,
        CodegenLibraryAtomicExchange16,
        CodegenLibraryAtomicCompareExchange16,
        CodegenLibraryAtomicFetchAdd16,
        CodegenLibraryAtomicFetchSub16,
        CodegenLibraryAtomicFetchAnd16,
        CodegenLibraryAtomicFetchOr16,
        CodegenLibraryAtomicFetchXor16,
        CodegenLibraryAtomicFetchNand16,
        CodegenLibraryClearCache,
    };
    return fixed_reference(helpers[static_cast<size_t>(h)]);
}
} // namespace codegen::gen

} // extern "C++"
