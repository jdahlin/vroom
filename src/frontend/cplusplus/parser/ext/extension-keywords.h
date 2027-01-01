/*
 * extension-keywords.h: the keywords of the lexer's table that an extension
 * gives a meaning in the grammar.  The parser maps each entry of the table
 * that is one of these, when the extension is on; otherwise the keyword stays
 * StandardKeyword::Extension, which no production of the standard accepts.
 * vtest --gen syntax-views reads the rows of extension_keywords as text, one
 * row a line.
 */
#pragma once

namespace cplusplus
{

/* another spelling of a keyword of the standard */
struct AlternateKeyword {
    StandardKeyword keyword;
    const char *spelling;
    Extension from;
};

/* a keyword of the extension's own grammar */
struct ExtensionKeywordSpelling {
    ExtensionKeyword keyword;
    const char *spelling;
    Extension from;
};

// clang-format off
inline constexpr auto alternate_keywords = std::to_array<AlternateKeyword>({
    {.keyword = StandardKeyword::Inline, .spelling = "__inline", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Inline, .spelling = "__inline__", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Const, .spelling = "__const", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Const, .spelling = "__const__", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Signed, .spelling = "__signed", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Signed, .spelling = "__signed__", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Volatile, .spelling = "__volatile", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Volatile, .spelling = "__volatile__", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Asm, .spelling = "__asm", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Asm, .spelling = "__asm__", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Alignof, .spelling = "__alignof", .from = Extension::GnuAlternateKeywords},
    {.keyword = StandardKeyword::Alignof, .spelling = "__alignof__", .from = Extension::GnuAlternateKeywords},

    /* [ext:clang_char_type_keywords] */
    {.keyword = StandardKeyword::Char16T, .spelling = "__char16_t", .from = Extension::ClangCharTypeKeywords},
    {.keyword = StandardKeyword::Char32T, .spelling = "__char32_t", .from = Extension::ClangCharTypeKeywords},

    /* [ext:microsoft_type_keywords] the fixed-width types */
    {.keyword = StandardKeyword::Char, .spelling = "__int8", .from = Extension::MicrosoftTypeKeywords},
    {.keyword = StandardKeyword::Short, .spelling = "__int16", .from = Extension::MicrosoftTypeKeywords},
    {.keyword = StandardKeyword::Int, .spelling = "__int32", .from = Extension::MicrosoftTypeKeywords},
    {.keyword = StandardKeyword::Char, .spelling = "_int8", .from = Extension::MicrosoftTypeKeywords},
    {.keyword = StandardKeyword::Short, .spelling = "_int16", .from = Extension::MicrosoftTypeKeywords},
    {.keyword = StandardKeyword::Int, .spelling = "_int32", .from = Extension::MicrosoftTypeKeywords},
    /* (inline; its always_inline is a hint) */
    {.keyword = StandardKeyword::Inline, .spelling = "__forceinline", .from = Extension::MicrosoftTypeKeywords},
    /* [ext:clang_c11_keywords] */
    {.keyword = StandardKeyword::StaticAssert, .spelling = "_Static_assert", .from = Extension::ClangC11Keywords},
    {.keyword = StandardKeyword::Alignas, .spelling = "_Alignas", .from = Extension::ClangC11Keywords},
    {.keyword = StandardKeyword::Alignof, .spelling = "_Alignof", .from = Extension::ClangC11Keywords},
    /* [ext:clang_nullptr] */
    {.keyword = StandardKeyword::Nullptr, .spelling = "__nullptr", .from = Extension::ClangNullptr},
    /* [ext:vcc_requires] */
    {.keyword = StandardKeyword::Requires, .spelling = "__requires", .from = Extension::VccRequires},
    /* [ext:clang_decltype] */
    {.keyword = StandardKeyword::Decltype, .spelling = "__decltype", .from = Extension::ClangDecltype},
    /* [ext:gnu_auto_type] */
    {.keyword = StandardKeyword::Auto, .spelling = "__auto_type", .from = Extension::GnuAutoType},
});

inline constexpr auto extension_keywords = std::to_array<ExtensionKeywordSpelling>({
    {.keyword = ExtensionKeyword::Attribute, .spelling = "__attribute", .from = Extension::GnuAttributes},
    {.keyword = ExtensionKeyword::Attribute, .spelling = "__attribute__", .from = Extension::GnuAttributes},
    {.keyword = ExtensionKeyword::Declspec, .spelling = "__declspec", .from = Extension::MicrosoftDeclspec},
    {.keyword = ExtensionKeyword::Declspec, .spelling = "_declspec", .from = Extension::MicrosoftDeclspec},
    {.keyword = ExtensionKeyword::Restrict, .spelling = "__restrict", .from = Extension::GnuRestrict},
    {.keyword = ExtensionKeyword::Restrict, .spelling = "__restrict__", .from = Extension::GnuRestrict},
    {.keyword = ExtensionKeyword::Unaligned, .spelling = "__unaligned", .from = Extension::MicrosoftUnaligned},
    {.keyword = ExtensionKeyword::Unaligned, .spelling = "_unaligned", .from = Extension::MicrosoftUnaligned},
    {.keyword = ExtensionKeyword::Uuidof, .spelling = "__uuidof", .from = Extension::MicrosoftUuidof},
    {.keyword = ExtensionKeyword::Uuidof, .spelling = "_uuidof", .from = Extension::MicrosoftUuidof},
    {.keyword = ExtensionKeyword::Noreturn, .spelling = "_Noreturn", .from = Extension::ClangC11Keywords},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__cdecl", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "_cdecl", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__stdcall", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "_stdcall", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__fastcall", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "_fastcall", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__thiscall", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "_thiscall", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__vectorcall", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "_vectorcall", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::Int64, .spelling = "__int64", .from = Extension::MicrosoftTypeKeywords},
    {.keyword = ExtensionKeyword::Int64, .spelling = "_int64", .from = Extension::MicrosoftTypeKeywords},
    /* (an attribute of a pointer that x86-64 has one of) */
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__ptr64", .from = Extension::MicrosoftCallingConvention},
    /* (32-bit pointers are not modelled: <basetsd.h>'s Ptr32ToPtr takes one; the
       attribute is taken as written and ignored, a declaration only) */
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__ptr32", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__sptr", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::CallingConvention, .spelling = "__uptr", .from = Extension::MicrosoftCallingConvention},
    {.keyword = ExtensionKeyword::SehTry, .spelling = "__try", .from = Extension::MicrosoftSeh},
    {.keyword = ExtensionKeyword::SehTry, .spelling = "_try", .from = Extension::MicrosoftSeh},
    {.keyword = ExtensionKeyword::SehFinally, .spelling = "__finally", .from = Extension::MicrosoftSeh},
    {.keyword = ExtensionKeyword::SehFinally, .spelling = "_finally", .from = Extension::MicrosoftSeh},
    {.keyword = ExtensionKeyword::SehLeave, .spelling = "__leave", .from = Extension::MicrosoftSeh},
    {.keyword = ExtensionKeyword::SehLeave, .spelling = "_leave", .from = Extension::MicrosoftSeh},
    {.keyword = ExtensionKeyword::Extension, .spelling = "__extension__", .from = Extension::GnuExtensionKeyword},
    {.keyword = ExtensionKeyword::LocalLabel, .spelling = "__label__", .from = Extension::GnuLocalLabels},
    {.keyword = ExtensionKeyword::Int128, .spelling = "__int128", .from = Extension::GnuInt128},
    {.keyword = ExtensionKeyword::Float128, .spelling = "__float128", .from = Extension::GnuFloat128},
    {.keyword = ExtensionKeyword::Float16, .spelling = "_Float16", .from = Extension::ClangFloat16},
    {.keyword = ExtensionKeyword::Fp16, .spelling = "__fp16", .from = Extension::ClangFloat16},
    {.keyword = ExtensionKeyword::Bfloat16, .spelling = "__bf16", .from = Extension::ClangFloat16},
    {.keyword = ExtensionKeyword::Typeof, .spelling = "typeof", .from = Extension::GnuTypeof},
    {.keyword = ExtensionKeyword::Typeof, .spelling = "__typeof", .from = Extension::GnuTypeof},
    {.keyword = ExtensionKeyword::Typeof, .spelling = "__typeof__", .from = Extension::GnuTypeof},
    {.keyword = ExtensionKeyword::Complex, .spelling = "_Complex", .from = Extension::GnuComplex},
    {.keyword = ExtensionKeyword::Complex, .spelling = "__complex", .from = Extension::GnuComplex},
    {.keyword = ExtensionKeyword::Complex, .spelling = "__complex__", .from = Extension::GnuComplex},
    {.keyword = ExtensionKeyword::Real, .spelling = "__real", .from = Extension::GnuComplex},
    {.keyword = ExtensionKeyword::Real, .spelling = "__real__", .from = Extension::GnuComplex},
    {.keyword = ExtensionKeyword::Imag, .spelling = "__imag", .from = Extension::GnuComplex},
    {.keyword = ExtensionKeyword::Imag, .spelling = "__imag__", .from = Extension::GnuComplex},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_Nonnull", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_Nullable", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_Nullable_result", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_Null_unspecified", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Ptrauth, .spelling = "__ptrauth", .from = Extension::ClangPtrauthQualifier},
    /* calling conventions (clang takes them as type attributes among the
       specifiers and before a declarator): kept as tokens that change nothing
       analysis uses, as the nullability qualifiers */
    {.keyword = ExtensionKeyword::Nullability, .spelling = "__cdecl", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "__stdcall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "__fastcall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "__thiscall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "__vectorcall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "__pascal", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "__regcall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_cdecl", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_stdcall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_fastcall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_thiscall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_vectorcall", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Nullability, .spelling = "_pascal", .from = Extension::ClangNullability},
    {.keyword = ExtensionKeyword::Offsetof, .spelling = "__builtin_offsetof", .from = Extension::GnuOffsetof},
    {.keyword = ExtensionKeyword::VaArg, .spelling = "__builtin_va_arg", .from = Extension::GnuVaArg},
    {.keyword = ExtensionKeyword::BitCast, .spelling = "__builtin_bit_cast", .from = Extension::ClangBitCast},
    {.keyword = ExtensionKeyword::Convertvector, .spelling = "__builtin_convertvector", .from = Extension::ClangConvertvector},
    {.keyword = ExtensionKeyword::GenericSelection, .spelling = "_Generic", .from = Extension::ClangGenericSelection},
    {.keyword = ExtensionKeyword::Datasizeof, .spelling = "__datasizeof", .from = Extension::ClangDatasizeof},
    {.keyword = ExtensionKeyword::Atomic, .spelling = "_Atomic", .from = Extension::ClangAtomic},
    {.keyword = ExtensionKeyword::C11ThreadLocal, .spelling = "_Thread_local", .from = Extension::ClangC11ThreadLocal},
    {.keyword = ExtensionKeyword::C11Noreturn, .spelling = "_Noreturn", .from = Extension::ClangC11Noreturn},
    {.keyword = ExtensionKeyword::C11ThreadLocal, .spelling = "__thread", .from = Extension::GnuThreadLocal},
    {.keyword = ExtensionKeyword::BitInt, .spelling = "_BitInt", .from = Extension::ClangBitInt},
    {.keyword = ExtensionKeyword::SourceLocation, .spelling = "__builtin_source_location", .from = Extension::ClangSourceLocation},
    {.keyword = ExtensionKeyword::SourceLocationValue, .spelling = "__builtin_FILE", .from = Extension::ClangSourceLocation},
    {.keyword = ExtensionKeyword::SourceLocationValue, .spelling = "__builtin_FILE_NAME", .from = Extension::ClangSourceLocation},
    {.keyword = ExtensionKeyword::SourceLocationValue, .spelling = "__builtin_FUNCTION", .from = Extension::ClangSourceLocation},
    {.keyword = ExtensionKeyword::SourceLocationValue, .spelling = "__builtin_FUNCSIG", .from = Extension::ClangSourceLocation},
    {.keyword = ExtensionKeyword::SourceLocationValue, .spelling = "__builtin_LINE", .from = Extension::ClangSourceLocation},
    {.keyword = ExtensionKeyword::SourceLocationValue, .spelling = "__builtin_COLUMN", .from = Extension::ClangSourceLocation},
    {.keyword = ExtensionKeyword::PredefinedName, .spelling = "__func__", .from = Extension::ClangPredefinedNames},
    {.keyword = ExtensionKeyword::PredefinedName, .spelling = "__FUNCTION__", .from = Extension::ClangPredefinedNames},
    {.keyword = ExtensionKeyword::PredefinedName, .spelling = "__PRETTY_FUNCTION__", .from = Extension::ClangPredefinedNames},
    {.keyword = ExtensionKeyword::PredefinedName, .spelling = "__FUNCSIG__", .from = Extension::ClangPredefinedNames},

    /* [ext:clang_type_traits] (clang Language Extensions, Type Trait
     * Primitives): an expression trait ( type-id, ... ) and a type
     * transformation ( type-id ); with clang_type_trait_names each is an
     * identifier when no ( follows it */
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__array_extent", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__array_rank", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_ge_synthesizes_from_spaceship", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_gt_synthesizes_from_spaceship", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_is_cpp_trivially_relocatable", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_is_implicit_lifetime", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_is_virtual_base_of", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_le_synthesizes_from_spaceship", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_lt_synthesizes_from_spaceship", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_structured_binding_size", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__builtin_vectorelements", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__can_pass_in_regs", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_nothrow_assign", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_nothrow_constructor", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_nothrow_copy", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_nothrow_move_assign", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_trivial_assign", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_trivial_constructor", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_trivial_copy", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_trivial_destructor", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_trivial_move_assign", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_trivial_move_constructor", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_unique_object_representations", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__has_virtual_destructor", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_abstract", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_aggregate", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_arithmetic", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_array", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_assignable", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_base_of", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_bitwise_cloneable", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_bounded_array", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_class", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_complete_type", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_compound", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_const", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_constructible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_convertible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_convertible_to", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_destructible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_empty", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_enum", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_final", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_floating_point", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_function", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_fundamental", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_integral", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_interface_class", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_layout_compatible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_literal", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_literal_type", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_lvalue_expr", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_lvalue_reference", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_member_function_pointer", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_member_object_pointer", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_member_pointer", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_nothrow_assignable", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_nothrow_constructible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_nothrow_convertible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_nothrow_destructible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_object", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_pod", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_pointer", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_pointer_interconvertible_base_of", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_polymorphic", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_reference", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_rvalue_expr", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_rvalue_reference", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_same", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_same_as", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_scalar", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_scoped_enum", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_sealed", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_signed", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_standard_layout", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_trivial", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_trivially_assignable", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_trivially_constructible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_trivially_copyable", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_trivially_destructible", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_trivially_equality_comparable", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_trivially_relocatable", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_unbounded_array", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_union", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_unsigned", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_void", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__is_volatile", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__reference_binds_to_temporary", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__reference_constructs_from_temporary", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTrait, .spelling = "__reference_converts_from_temporary", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__add_lvalue_reference", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__add_pointer", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__add_rvalue_reference", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__decay", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__make_signed", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__make_unsigned", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_all_extents", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_const", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_cv", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_cvref", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_extent", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_pointer", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_reference_t", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_restrict", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__remove_volatile", .from = Extension::ClangTypeTraits},
    {.keyword = ExtensionKeyword::TypeTransformation, .spelling = "__underlying_type", .from = Extension::ClangTypeTraits},
});
// clang-format on

} // namespace cplusplus
