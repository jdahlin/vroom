/*
 * fundamental-types.h: [basic.fundamental]: the fundamental types, by their
 * name in analysis and their spelling in a declaration.
 */
#pragma once

#include <array>
#include <cstdint>

#include "frontend/cplusplus/enum-array.h"
#include "frontend/itanium/builtin-types.h"

namespace cplusplus
{

/* the ones a literal can have first; (a _BitInt's width and signedness are
   in the value: cplusplus.h's bit_int_type) */
enum class FundamentalType : uint32_t {
    None,
    Bool,
    Char,
    Char8T,
    Char16T,
    Char32T,
    WcharT,
    Int,
    UnsignedInt,
    LongInt,
    UnsignedLongInt,
    LongLongInt,
    UnsignedLongLongInt,
    Float,
    Double,
    LongDouble,
    StdNullptrT,
    Float16,
    Bfloat16,
    Fp16,
    BitPreciseInt,
    UnsignedBitPreciseInt,
    Void,
    SignedChar,
    UnsignedChar,
    ShortInt,
    UnsignedShortInt,
    Int128,
    UnsignedInt128,
    Float128,
    BuiltinVaList,
    BuiltinVaListTag,
    Externref,
    SveInt8,
    SveInt16,
    SveInt32,
    SveInt64,
    SveUint8,
    SveUint16,
    SveUint32,
    SveUint64,
    SveFloat16,
    SveFloat32,
    SveFloat64,
    SveBfloat16,
    SveMfloat8,
    SveBool,
    SveCount,
    SveUint8x2,
    Count
};

struct FundamentalTypeDescription {
    FundamentalType type;
    const char *spelling;
    /* [abi:mangling-builtin]'s row of it */
    itanium::Builtin abi = itanium::Builtin::None;
};

// clang-format off
inline constexpr auto fundamental_types = std::to_array<FundamentalTypeDescription>({
    {.type = FundamentalType::None, .spelling = ""},
    {.type = FundamentalType::Bool, .spelling = "bool", .abi = itanium::Builtin::Bool},
    {.type = FundamentalType::Char, .spelling = "char", .abi = itanium::Builtin::Char},
    {.type = FundamentalType::Char8T, .spelling = "char8_t", .abi = itanium::Builtin::Char8T},
    {.type = FundamentalType::Char16T, .spelling = "char16_t", .abi = itanium::Builtin::Char16T},
    {.type = FundamentalType::Char32T, .spelling = "char32_t", .abi = itanium::Builtin::Char32T},
    {.type = FundamentalType::WcharT, .spelling = "wchar_t", .abi = itanium::Builtin::WcharT},
    {.type = FundamentalType::Int, .spelling = "int", .abi = itanium::Builtin::Int},
    {.type = FundamentalType::UnsignedInt, .spelling = "unsigned int", .abi = itanium::Builtin::UnsignedInt},
    {.type = FundamentalType::LongInt, .spelling = "long", .abi = itanium::Builtin::LongInt},
    {.type = FundamentalType::UnsignedLongInt, .spelling = "unsigned long", .abi = itanium::Builtin::UnsignedLongInt},
    {.type = FundamentalType::LongLongInt, .spelling = "long long", .abi = itanium::Builtin::LongLongInt},
    {.type = FundamentalType::UnsignedLongLongInt, .spelling = "unsigned long long", .abi = itanium::Builtin::UnsignedLongLongInt},
    {.type = FundamentalType::Float, .spelling = "float", .abi = itanium::Builtin::Float},
    {.type = FundamentalType::Double, .spelling = "double", .abi = itanium::Builtin::Double},
    {.type = FundamentalType::LongDouble, .spelling = "long double", .abi = itanium::Builtin::LongDouble},
    {.type = FundamentalType::StdNullptrT, .spelling = "decltype(nullptr)", .abi = itanium::Builtin::StdNullptrT},
    /* an extended floating-point type ([basic.fundamental]/12): _Float16 */
    {.type = FundamentalType::Float16, .spelling = "_Float16", .abi = itanium::Builtin::Float16},
    /* [ext:clang_float16] clang's __bf16, brain floating point: a type that
       no arithmetic is analysed for */
    {.type = FundamentalType::Bfloat16, .spelling = "__bf16", .abi = itanium::Builtin::Bfloat16},
    /* [ext:clang_float16] ACLE's __fp16: _Float16's format, which promotes to float */
    {.type = FundamentalType::Fp16, .spelling = "__fp16", .abi = itanium::Builtin::Fp16},
    /* an extended integer type ([basic.fundamental]/5): C23's _BitInt(N),
       clang's extension in C++; N is in the token */
    {.type = FundamentalType::BitPreciseInt, .spelling = "_BitInt"},
    {.type = FundamentalType::UnsignedBitPreciseInt, .spelling = "unsigned _BitInt"},
    /* the rest of [basic.fundamental], which no literal has */
    {.type = FundamentalType::Void, .spelling = "void", .abi = itanium::Builtin::Void},
    {.type = FundamentalType::SignedChar, .spelling = "signed char", .abi = itanium::Builtin::SignedChar},
    {.type = FundamentalType::UnsignedChar, .spelling = "unsigned char", .abi = itanium::Builtin::UnsignedChar},
    {.type = FundamentalType::ShortInt, .spelling = "short", .abi = itanium::Builtin::ShortInt},
    {.type = FundamentalType::UnsignedShortInt, .spelling = "unsigned short", .abi = itanium::Builtin::UnsignedShortInt},
    /* an extended signed integer type and its unsigned one
       ([basic.fundamental]/2): GCC's __int128 */
    {.type = FundamentalType::Int128, .spelling = "__int128", .abi = itanium::Builtin::Int128},
    {.type = FundamentalType::UnsignedInt128, .spelling = "unsigned __int128", .abi = itanium::Builtin::UnsignedInt128},
    /* [ext:gnu_float128] GCC's __float128: IEEE binary128, a type of its
       own that no arithmetic is analysed for */
    {.type = FundamentalType::Float128, .spelling = "__float128", .abi = itanium::Builtin::Float128},
    /* [impl.clang] the type of clang's predeclared typedef-name
       __builtin_va_list, <stdarg.h>'s va_list: on aarch64 Linux AAPCS64's
       struct std::__va_list (B.3: __stack, __gr_top, __vr_top, __gr_offs,
       __vr_offs), 32 bytes aligned to 8; no arithmetic type */
    {.type = FundamentalType::BuiltinVaList, .spelling = "__builtin_va_list"},
    /* [impl.clang] x86-64 System V's struct __va_list_tag (psABI 3.5.7:
       gp_offset, fp_offset, overflow_arg_area, reg_save_area), 24 bytes
       aligned to 8; there __builtin_va_list is an array of one of them
       (implementation_defined_behavior::va_list_is_array), so a va_list
       parameter is a pointer to it */
    {.type = FundamentalType::BuiltinVaListTag, .spelling = "__va_list_tag"},
    /* [impl.clang] WebAssembly's reference to a value of the host's: a value
       that no memory holds, with no size, address, pointer or reference */
    {.type = FundamentalType::Externref, .spelling = "__externref_t"},
    /* [impl.clang] the vectors and predicates of Arm's Scalable Vector
       Extension (ACLE, "Sizeless types"): glibc's <math.h> declares functions
       of them.  They have no size */
    {.type = FundamentalType::SveInt8, .spelling = "__SVInt8_t"},
    {.type = FundamentalType::SveInt16, .spelling = "__SVInt16_t"},
    {.type = FundamentalType::SveInt32, .spelling = "__SVInt32_t"},
    {.type = FundamentalType::SveInt64, .spelling = "__SVInt64_t"},
    {.type = FundamentalType::SveUint8, .spelling = "__SVUint8_t"},
    {.type = FundamentalType::SveUint16, .spelling = "__SVUint16_t"},
    {.type = FundamentalType::SveUint32, .spelling = "__SVUint32_t"},
    {.type = FundamentalType::SveUint64, .spelling = "__SVUint64_t"},
    {.type = FundamentalType::SveFloat16, .spelling = "__SVFloat16_t"},
    {.type = FundamentalType::SveFloat32, .spelling = "__SVFloat32_t"},
    {.type = FundamentalType::SveFloat64, .spelling = "__SVFloat64_t"},
    {.type = FundamentalType::SveBfloat16, .spelling = "__SVBfloat16_t"},
    {.type = FundamentalType::SveMfloat8, .spelling = "__SVMfloat8_t"},
    {.type = FundamentalType::SveBool, .spelling = "__SVBool_t"},
    {.type = FundamentalType::SveCount, .spelling = "__SVCount_t"},
    /* (the one tuple of vectors that is implemented, <arm_sve.h>'s
       svuint8x2_t) */
    {.type = FundamentalType::SveUint8x2, .spelling = "__clang_svuint8x2_t"},
});
// clang-format on

static_assert(rows_follow_enumerators(fundamental_types,
                                      &FundamentalTypeDescription::type),
              "fundamental_types has a row per FundamentalType, in its order");

constexpr itanium::Builtin fundamental_type_abi(FundamentalType type)
{
    return fundamental_types[static_cast<uint32_t>(type)].abi;
}

} // namespace cplusplus
