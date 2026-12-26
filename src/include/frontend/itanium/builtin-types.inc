/*
 * The encodings of the fundamental types, the one table of them.
 * [abi:mangling-builtin]:
 *
 *     <builtin-type> ::= v
 *                    ::= w
 *                    ::= b
 *                    ::= c
 *                    ::= a
 *                    ::= h
 *                    ::= s
 *                    ::= t
 *                    ::= i
 *                    ::= j
 *                    ::= l
 *                    ::= m
 *                    ::= x
 *                    ::= y
 *                    ::= n
 *                    ::= o
 *                    ::= f
 *                    ::= d
 *                    ::= e
 *                    ::= g
 *                    ::= Di
 *                    ::= Ds
 *                    ::= Du
 *                    ::= Dn
 *                    ::= DF <number> _
 *                    ::= DF16b
 *                    ::= Dh
 *
 * In the order of the section's table: void, wchar_t, bool, char, signed
 * char, unsigned char, short, unsigned short, int, unsigned int, long,
 * unsigned long, long long, unsigned long long, __int128, unsigned
 * __int128, float, double, long double, __float128, char32_t, char16_t,
 * char8_t, std::nullptr_t; _Float16 is DF16_ (the DF <number> _ form) and
 * __bf16 DF16b ([impl.clang] on x86-64; arm64's is AAPCS64's vendor type,
 * builtin_type).  _BitInt(N) is type::Kind::bit_int's (DB, DU: type()).
 *
 * ITANIUM_BUILTIN_TYPE(fundamental_type, code)
 */
ITANIUM_BUILTIN_TYPE(Void, "v")
ITANIUM_BUILTIN_TYPE(WcharT, "w")
ITANIUM_BUILTIN_TYPE(Bool, "b")
ITANIUM_BUILTIN_TYPE(Char, "c")
ITANIUM_BUILTIN_TYPE(SignedChar, "a")
ITANIUM_BUILTIN_TYPE(UnsignedChar, "h")
ITANIUM_BUILTIN_TYPE(ShortInt, "s")
ITANIUM_BUILTIN_TYPE(UnsignedShortInt, "t")
ITANIUM_BUILTIN_TYPE(Int, "i")
ITANIUM_BUILTIN_TYPE(UnsignedInt, "j")
ITANIUM_BUILTIN_TYPE(LongInt, "l")
ITANIUM_BUILTIN_TYPE(UnsignedLongInt, "m")
ITANIUM_BUILTIN_TYPE(LongLongInt, "x")
ITANIUM_BUILTIN_TYPE(UnsignedLongLongInt, "y")
ITANIUM_BUILTIN_TYPE(Int128, "n")
ITANIUM_BUILTIN_TYPE(UnsignedInt128, "o")
ITANIUM_BUILTIN_TYPE(Float, "f")
ITANIUM_BUILTIN_TYPE(Double, "d")
ITANIUM_BUILTIN_TYPE(LongDouble, "e")
ITANIUM_BUILTIN_TYPE(Float128, "g")
ITANIUM_BUILTIN_TYPE(Char32T, "Di")
ITANIUM_BUILTIN_TYPE(Char16T, "Ds")
ITANIUM_BUILTIN_TYPE(Char8T, "Du")
ITANIUM_BUILTIN_TYPE(StdNullptrT, "Dn")
ITANIUM_BUILTIN_TYPE(Float16, "DF16_")
ITANIUM_BUILTIN_TYPE(Bfloat16, "DF16b")
ITANIUM_BUILTIN_TYPE(Fp16, "Dh")
