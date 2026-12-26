/*
 * [basic.fundamental]: the fundamental types, by their name in analysis and
 * their spelling in a declaration.
 *
 * FUNDAMENTAL_TYPE(name, spelling)
 */
FUNDAMENTAL_TYPE(None, "")
FUNDAMENTAL_TYPE(Bool, "bool")
FUNDAMENTAL_TYPE(Char, "char")
FUNDAMENTAL_TYPE(Char8T, "char8_t")
FUNDAMENTAL_TYPE(Char16T, "char16_t")
FUNDAMENTAL_TYPE(Char32T, "char32_t")
FUNDAMENTAL_TYPE(WcharT, "wchar_t")
FUNDAMENTAL_TYPE(Int, "int")
FUNDAMENTAL_TYPE(UnsignedInt, "unsigned int")
FUNDAMENTAL_TYPE(LongInt, "long")
FUNDAMENTAL_TYPE(UnsignedLongInt, "unsigned long")
FUNDAMENTAL_TYPE(LongLongInt, "long long")
FUNDAMENTAL_TYPE(UnsignedLongLongInt, "unsigned long long")
FUNDAMENTAL_TYPE(Float, "float")
FUNDAMENTAL_TYPE(Double, "double")
FUNDAMENTAL_TYPE(LongDouble, "long double")
FUNDAMENTAL_TYPE(StdNullptrT, "decltype(nullptr)")
/* an extended floating-point type ([basic.fundamental]/12): _Float16 */
FUNDAMENTAL_TYPE(Float16, "_Float16")
/* [ext:clang_float16] clang's __bf16, brain floating point: a type that
   no arithmetic is analysed for */
FUNDAMENTAL_TYPE(Bfloat16, "__bf16")
/* [ext:clang_float16] ACLE's __fp16: _Float16's format, which promotes to float */
FUNDAMENTAL_TYPE(Fp16, "__fp16")
/* an extended integer type ([basic.fundamental]/5): C23's _BitInt(N),
   clang's extension in C++; N is in the token */
FUNDAMENTAL_TYPE(BitPreciseInt, "_BitInt")
FUNDAMENTAL_TYPE(UnsignedBitPreciseInt, "unsigned _BitInt")
/* the rest of [basic.fundamental], which no literal has */
FUNDAMENTAL_TYPE(Void, "void")
FUNDAMENTAL_TYPE(SignedChar, "signed char")
FUNDAMENTAL_TYPE(UnsignedChar, "unsigned char")
FUNDAMENTAL_TYPE(ShortInt, "short")
FUNDAMENTAL_TYPE(UnsignedShortInt, "unsigned short")
/* an extended signed integer type and its unsigned one
   ([basic.fundamental]/2): GCC's __int128 */
FUNDAMENTAL_TYPE(Int128, "__int128")
FUNDAMENTAL_TYPE(UnsignedInt128, "unsigned __int128")
/* [ext:gnu_float128] GCC's __float128: IEEE binary128, a type of its
   own that no arithmetic is analysed for */
FUNDAMENTAL_TYPE(Float128, "__float128")
/* [impl.clang] the type of clang's predeclared typedef-name
   __builtin_va_list, <stdarg.h>'s va_list: on aarch64 Linux AAPCS64's
   struct std::__va_list (B.3: __stack, __gr_top, __vr_top, __gr_offs,
   __vr_offs), 32 bytes aligned to 8; no arithmetic type */
FUNDAMENTAL_TYPE(BuiltinVaList, "__builtin_va_list")
/* [impl.clang] x86-64 System V's struct __va_list_tag (psABI 3.5.7:
   gp_offset, fp_offset, overflow_arg_area, reg_save_area), 24 bytes
   aligned to 8; there __builtin_va_list is an array of one of them
   (implementation_defined_behavior::va_list_is_array), so a va_list
   parameter is a pointer to it */
FUNDAMENTAL_TYPE(BuiltinVaListTag, "__va_list_tag")
