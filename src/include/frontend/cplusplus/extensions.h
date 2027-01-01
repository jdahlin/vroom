/*
 * extensions.h: the extensions ([intro.compliance]/8: "A conforming
 * implementation may have extensions ..., provided they do not alter the
 * behavior of any well-formed program") the front end has, each with the
 * implementation it comes from and where that one documents it.  Code that
 * implements one is in ext/VENDOR/ where it can be, and asks
 * behavior.has(Extension::NAME); its comment cites the extension as
 * [ext:NAME], the row's name, which vtest check spec-refs checks names a row
 * here (it reads the rows as text, one row a line).  The syntax an extension
 * adds is in parser/ext/grammar.h, and code that parses it quotes those
 * productions as it quotes the standard's.  Where the code cannot be moved
 * out of the standard's, a comment about the extension in general carries the
 * tag [ext.VENDOR].  A choice the standard leaves to the implementation
 * (implementation-defined or undefined behavior), made as that implementation
 * makes it, is no extension: its tag is [impl.VENDOR].
 *
 * An extension is an enumerator of Extension and the row of
 * extension_descriptions that names it, in the same order.
 */
#pragma once

#include <array>
#include <cstdint>

#include "frontend/cplusplus/enum-array.h"

namespace cplusplus
{

/* the implementation an extension comes from */
enum class ExtensionVendor : uint8_t { Gnu, Clang, Microsoft, Vcc };

enum class Extension : uint8_t {
    GnuLineMarker,
    GnuIncludeNext,
    GnuNamedVariadicMacro,
    GnuCommaPaste,
    GnuIdentDirective,
    GnuPragmas,
    GnuPushPopMacro,
    GnuPragmaMessage,
    GnuCommonPredefinedMacros,
    GnuAlternateKeywords,
    GnuThreadLocal,
    GnuAttributes,
    GnuCheckNew,
    GnuLibraryBuiltins,
    GnuAsmLabels,
    GnuAsmStatements,
    GnuRestrict,
    GnuExtensionKeyword,
    GnuInt128,
    GnuFloat128,
    ClangFloat16,
    ClangCharTypeKeywords,
    GnuComplex,
    GnuStaticFloatInit,
    GnuVectorSize,
    GnuZeroLengthArray,
    GnuTypeof,
    GnuAlignofExpression,
    GnuLabelsAsValues,
    GnuLocalLabels,
    GnuConditionalOmitted,
    GnuDesignatedInitializers,
    GnuCompoundLiterals,
    GnuOffsetof,
    GnuVaArg,
    GnuStatementExpressions,
    ClangFeatureChecks,
    ClangHasIncludeNext,
    ClangTrailingPackOrdering,
    ClangBuiltinTemplates,
    ClangBuiltinFunctions,
    ClangFileNameMacro,
    ClangFltEvalMethod,
    ClangLaterEditionFeatures,
    ClangImportDirective,
    ClangEmbed,
    ClangPtrauthVtablePointer,
    ClangDiagnoseIf,
    ClangInitializerList,
    ClangUnicodeWhiteSpace,
    ClangTypeTraitNames,
    ClangTypeTraits,
    ClangNullability,
    ClangPtrauthQualifier,
    ClangMusttail,
    ClangDeletedFunctionMessage,
    ClangNoOperatorNames,
    ClangAtomic,
    ClangC11Keywords,
    ClangDecltype,
    ClangNullptr,
    ClangC11ThreadLocal,
    ClangC11Noreturn,
    ClangAvailability,
    ClangWasmNames,
    ClangPragmaAttribute,
    ClangBitInt,
    ClangPackIndexing,
    ClangAddressSpace,
    ClangExtVectorType,
    ClangMatrixType,
    ClangUsingDeclaratorAttributes,
    ClangAccessDeclarations,
    ClangDeductionGuideAttributes,
    ClangEmptyStructuredBinding,
    ClangStructuredBindingPacks,
    ClangStructuredBindingAttributes,
    ClangForCoAwait,
    ClangBlocks,
    ClangObjectiveC,
    ClangSourceLocation,
    ClangPredefinedNames,
    ClangBitCast,
    ClangDatasizeof,
    ClangGenericSelection,
    GnuAutoType,
    ClangArrayBounds,
    ClangVla,
    ClangUnnamedParenthesizedPack,
    ClangConvertvector,
    ClangLambdaTemplateParameters,
    ClangLambdaAttributes,
    MicrosoftDeclspec,
    MicrosoftUnaligned,
    MicrosoftCallingConvention,
    MicrosoftTypeKeywords,
    MicrosoftSeh,
    MicrosoftUuidof,
    MicrosoftPragmaOperator,
    MicrosoftOperatorNameMacros,
    MicrosoftInvalidPaste,
    MicrosoftThrow,
    MicrosoftGoto,
    MicrosoftNarrowing,
    MicrosoftInaccessibleDirectBase,
    VccRequires,
    VccIteratorIncrement,
    VccIteratorLookup,
    Count
};

struct ExtensionDescription {
    Extension extension;
    const char *name;
    ExtensionVendor vendor;
    const char *reference;
};

// clang-format off
inline constexpr auto extension_descriptions = std::to_array<ExtensionDescription>({
    /* GNU (GCC's preprocessor and compiler; clang has them too) */
    {.extension = Extension::GnuLineMarker, .name = "gnu_line_marker", .vendor = ExtensionVendor::Gnu, .reference = "GNU cpp manual 9, Preprocessor Output: # linenum filename flags"},
    {.extension = Extension::GnuIncludeNext, .name = "gnu_include_next", .vendor = ExtensionVendor::Gnu, .reference = "GNU cpp manual 2.7, Wrapper Headers: #include_next"},
    {.extension = Extension::GnuNamedVariadicMacro, .name = "gnu_named_variadic_macro", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.21, Variadic Macros: #define f(args...)"},
    {.extension = Extension::GnuCommaPaste, .name = "gnu_comma_paste", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.21, Variadic Macros: , ## __VA_ARGS__ deletes the comma"},
    {.extension = Extension::GnuIdentDirective, .name = "gnu_ident_directive", .vendor = ExtensionVendor::Gnu, .reference = "GNU cpp manual 11, Other Directives: #ident, #sccs"},
    {.extension = Extension::GnuPragmas, .name = "gnu_pragmas", .vendor = ExtensionVendor::Gnu, .reference = "GNU cpp manual 7, Pragmas: GCC poison, GCC system_header, GCC warning, GCC error"},
    {.extension = Extension::GnuPushPopMacro, .name = "gnu_push_pop_macro", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.62.13, Push/Pop Macro Pragmas (Microsoft's, in GCC too)"},
    {.extension = Extension::GnuPragmaMessage, .name = "gnu_pragma_message", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.62.11, Diagnostic Pragmas: #pragma message"},
    {.extension = Extension::GnuCommonPredefinedMacros, .name = "gnu_common_predefined_macros", .vendor = ExtensionVendor::Gnu, .reference = "GNU cpp manual 3.7.2: __COUNTER__, __INCLUDE_LEVEL__, __BASE_FILE__, __TIMESTAMP__"},
    /* GNU's C++ (ext/gnu/) */
    {.extension = Extension::GnuAlternateKeywords, .name = "gnu_alternate_keywords", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.48, Alternate Keywords: __inline__, __const__, __signed__, __volatile__, __asm__, __alignof__ for inline, const, signed, volatile, asm, alignof"},
    {.extension = Extension::GnuThreadLocal, .name = "gnu_thread_local", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual, Thread-Local Storage: __thread as a storage-class specifier"},
    {.extension = Extension::GnuAttributes, .name = "gnu_attributes", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.39, Attribute Syntax: __attribute__ ((attribute-list))"},
    {.extension = Extension::GnuCheckNew, .name = "gnu_check_new", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 3.5, C++ Dialect Options: -fcheck-new, any operator new may return null"},
    {.extension = Extension::GnuLibraryBuiltins, .name = "gnu_library_builtins", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.63, Other Built-in Functions Provided by GCC: __builtin_ forms of the ISO C library functions"},
    {.extension = Extension::GnuAsmLabels, .name = "gnu_asm_labels", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.47.4, Controlling Names Used in Assembler Code: T x asm (\"name\")"},
    {.extension = Extension::GnuAsmStatements, .name = "gnu_asm_statements", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.47, Using Assembly Language with C: asm statements, basic and extended (asm volatile (\"...\" : outputs : inputs : clobbers))"},
    {.extension = Extension::GnuRestrict, .name = "gnu_restrict", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 7.3, Restricting Pointer Aliasing: __restrict__ as a cv-qualifier"},
    {.extension = Extension::GnuExtensionKeyword, .name = "gnu_extension_keyword", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.48, Alternate Keywords: __extension__ before a declaration or expression"},
    {.extension = Extension::GnuInt128, .name = "gnu_int128", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.9, 128-bit Integers: __int128 and unsigned __int128, an extended integer type ([basic.fundamental]/2)"},
    {.extension = Extension::GnuFloat128, .name = "gnu_float128", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.12, Additional Floating Types: __float128, IEEE binary128"},
    {.extension = Extension::ClangFloat16, .name = "clang_float16", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Half-Precision Floating Point: _Float16, __fp16 and __bf16, types of 16 bits"},
    {.extension = Extension::ClangCharTypeKeywords, .name = "clang_char_type_keywords", .vendor = ExtensionVendor::Clang, .reference = "clang: __char16_t and __char32_t, the spellings of char16_t and char32_t that libc++ uses where the standard's keywords are off (C++03)"},
    {.extension = Extension::GnuComplex, .name = "gnu_complex", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.12, Complex Numbers: _Complex, __complex__ and __complex with float, double and long double"},
    {.extension = Extension::GnuStaticFloatInit, .name = "gnu_static_float_init", .vendor = ExtensionVendor::Gnu, .reference = "GCC (C++98): a const static data member of floating-point type initialized in its class"},
    {.extension = Extension::GnuVectorSize, .name = "gnu_vector_size", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.37, Using Vector Instructions through Built-in Functions: __attribute__((vector_size(N))) on a typedef or variable, a vector of N bytes"},
    {.extension = Extension::GnuZeroLengthArray, .name = "gnu_zero_length_array", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.18, Arrays of Length Zero: T[0], which clang's __is_array and __is_bounded_array do not count as an array"},
    {.extension = Extension::GnuTypeof, .name = "gnu_typeof", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.7, Referring to a Type with typeof: typeof, __typeof and __typeof__ (expression) or (type-id), a type-specifier (glibc's <math.h> casts through it)"},
    {.extension = Extension::GnuAlignofExpression, .name = "gnu_alignof_expression", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.46, Inquiring on Alignment of Types or Variables: alignof and __alignof__ of an expression, the alignment of its type"},
    {.extension = Extension::GnuLabelsAsValues, .name = "gnu_labels_as_values", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.3, Labels as Values: &&label and goto *expression;"},
    {.extension = Extension::GnuLocalLabels, .name = "gnu_local_labels", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.4, Locally Declared Labels: __label__ a, b; in a block"},
    {.extension = Extension::GnuConditionalOmitted, .name = "gnu_conditional_omitted", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.8, Conditionals with Omitted Operands: x ? : y, x evaluated once"},
    {.extension = Extension::GnuDesignatedInitializers, .name = "gnu_designated_initializers", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.29, Designated Initializers: C99's [index] =, .a.b =, a list that mixes clauses with designators, [first ... last] =, and the obsolete field:"},
    {.extension = Extension::GnuCompoundLiterals, .name = "gnu_compound_literals", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.30, Compound Literals: C99's (type-id) { initializer-list } in C++"},
    {.extension = Extension::GnuOffsetof, .name = "gnu_offsetof", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.53, Support for offsetof: __builtin_offsetof (type, member), <cstddef>'s offsetof ([support.types.layout]/1)"},
    {.extension = Extension::GnuVaArg, .name = "gnu_va_arg", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.55 (Variable Arguments): __builtin_va_arg (va_list, type), <cstdarg>'s va_arg ([cstdarg.syn])"},
    {.extension = Extension::GnuStatementExpressions, .name = "gnu_statement_expressions", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.1, Statements and Declarations in Expressions: ({ ... })"},

    /* clang */
    {.extension = Extension::ClangFeatureChecks, .name = "clang_feature_checks", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Feature Checking Macros: __has_feature, __has_builtin, ..."},
    {.extension = Extension::ClangHasIncludeNext, .name = "clang_has_include_next", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions: __has_include_next"},
    {.extension = Extension::ClangTrailingPackOrdering, .name = "clang_trailing_pack_ordering", .vendor = ExtensionVendor::Clang, .reference = "clang SemaTemplateDeduction.cpp, partial ordering's trailing pack tie-breaker (CWG1432, open): D<T> is more specialized than D<T, Ts...> though each is deduced from the other"},
    {.extension = Extension::ClangBuiltinTemplates, .name = "clang_builtin_templates", .vendor = ExtensionVendor::Clang, .reference = "clang's BuiltinTemplates.td: __builtin_common_type, ..."},
    {.extension = Extension::ClangBuiltinFunctions, .name = "clang_builtin_functions", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Builtin Functions: __builtin_NAME functions that are not C library functions, such as __builtin_coro_resume"},
    {.extension = Extension::ClangFileNameMacro, .name = "clang_file_name_macro", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions: __FILE_NAME__"},
    {.extension = Extension::ClangFltEvalMethod, .name = "clang_flt_eval_method", .vendor = ExtensionVendor::Clang, .reference = "__FLT_EVAL_METHOD__, as #pragma clang fp eval_method sets it (0 on this target)"},
    {.extension = Extension::ClangLaterEditionFeatures, .name = "clang_later_edition_features", .vendor = ExtensionVendor::Clang, .reference = "a later edition's preprocessor in an earlier one, with a warning: #elifdef, #elifndef, #warning (C++23), omitted variable arguments (C++20), variadic macros (C++11); an alias-declaration as an init-statement (P2360R0, C++23); explicit ( constant-expression ) (P0892R2, C++20); static lambdas (P1169R4), explicit object member functions (P0847R7) and [[assume]] (P1774R8), all C++23; a using-enum-declaration naming an enumeration through a simple-template-id (CWG2621)"},
    {.extension = Extension::ClangImportDirective, .name = "clang_import_directive", .vendor = ExtensionVendor::Clang, .reference = "Objective-C's #import, an include done once"},
    {.extension = Extension::ClangEmbed, .name = "clang_embed", .vendor = ExtensionVendor::Clang, .reference = "C23 6.10.4 #embed and __has_embed (C++26's [cpp.embed], P1967R14) in C++"},
    {.extension = Extension::ClangPtrauthVtablePointer, .name = "clang_ptrauth_vtable_pointer", .vendor = ExtensionVendor::Clang, .reference = "clang Attributes, ptrauth_vtable_pointer: how a polymorphic class's virtual table pointer is signed"},
    {.extension = Extension::ClangDiagnoseIf, .name = "clang_diagnose_if", .vendor = ExtensionVendor::Clang, .reference = "clang Attributes, diagnose_if: an error or warning at a call whose arguments make the condition true"},
    {.extension = Extension::ClangInitializerList, .name = "clang_initializer_list", .vendor = ExtensionVendor::Clang, .reference = "the backing array of a std::initializer_list evaluated in constant expressions, as clang does"},
    {.extension = Extension::ClangUnicodeWhiteSpace, .name = "clang_unicode_white_space", .vendor = ExtensionVendor::Clang, .reference = "white space beyond [lex.charset]/1's (U+00A0, U+2000, ...), with a warning"},

    {.extension = Extension::ClangTypeTraitNames, .name = "clang_type_trait_names", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Type Trait Primitives: a type trait's keyword not followed by ( is an identifier (libstdc++ names templates __is_signed, __make_unsigned, ...)"},
    {.extension = Extension::ClangTypeTraits, .name = "clang_type_traits", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Type Trait Primitives: __is_same(T, U), __remove_cv(T), ... as expressions and type-specifiers"},
    {.extension = Extension::ClangNullability, .name = "clang_nullability", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Nullability: _Nonnull, _Nullable, _Nullable_result and _Null_unspecified as cv-qualifiers, which do not change the type; _Nullable also after a class-key"},
    {.extension = Extension::ClangPtrauthQualifier, .name = "clang_ptrauth_qualifier", .vendor = ExtensionVendor::Clang, .reference = "clang Pointer Authentication, __ptrauth qualifier: __ptrauth(key, address, extra), how a pointer is signed in memory"},
    {.extension = Extension::ClangMusttail, .name = "clang_musttail", .vendor = ExtensionVendor::Clang, .reference = "clang Attributes, musttail: [[clang::musttail]] return f(x); a call guaranteed to be a tail call"},
    {.extension = Extension::ClangDeletedFunctionMessage, .name = "clang_deleted_function_message", .vendor = ExtensionVendor::Clang, .reference = "C++26's = delete(\"reason\") (P2573R2) in earlier editions, with a warning"},
    {.extension = Extension::ClangNoOperatorNames, .name = "clang_no_operator_names", .vendor = ExtensionVendor::Clang, .reference = "-fno-operator-names: and, or, ... are identifiers ([lex.digraph]/2 off)"},
    {.extension = Extension::ClangAtomic, .name = "clang_atomic", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, C11 _Atomic in C++: _Atomic(T) a type with C11's atomic type's layout (C23 6.2.5)"},
    {.extension = Extension::ClangC11Keywords, .name = "clang_c11_keywords", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, C11 keywords in C++: _Static_assert, _Alignas and _Alignof, other spellings of static_assert, alignas and alignof with the same meaning (clang: -Wc11-extensions)"},
    {.extension = Extension::ClangDecltype, .name = "clang_decltype", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, __decltype: another spelling of decltype, in every edition (C++98 too, with decltype's meaning)"},
    {.extension = Extension::ClangNullptr, .name = "clang_nullptr", .vendor = ExtensionVendor::Clang, .reference = "clang's token kinds, __nullptr: another spelling of nullptr, in every edition (libc++ in C++98)"},
    {.extension = Extension::ClangC11ThreadLocal, .name = "clang_c11_thread_local", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, C11 _Thread_local in C++: a storage-class-specifier with C11's rules (constant initialization, trivial destruction, static or namespace scope), accessed directly, without thread_local's wrapper functions"},
    {.extension = Extension::ClangC11Noreturn, .name = "clang_c11_noreturn", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, C11 _Noreturn in C++: a function-specifier, the function does not return (clang: -Wc11-extensions); any declaration of the function may have it"},
    {.extension = Extension::ClangAvailability, .name = "clang_availability", .vendor = ExtensionVendor::Clang, .reference = "clang Attributes, availability: availability(platform, introduced=version, ...), a version a pp-number such as 10.12.1"},
    {.extension = Extension::ClangWasmNames, .name = "clang_wasm_names", .vendor = ExtensionVendor::Clang, .reference = "clang Attributes, import_module, import_name and export_name: a WebAssembly function's names outside the module"},
    {.extension = Extension::ClangPragmaAttribute, .name = "clang_pragma_attribute", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, #pragma clang attribute: push and pop of a target(\"features\") attribute over the functions defined between them"},
    {.extension = Extension::ClangBitInt, .name = "clang_bit_int", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, _BitInt (C23 6.2.5) in C++: _BitInt(N) a type-specifier"},
    {.extension = Extension::ClangPackIndexing, .name = "clang_pack_indexing", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Pack indexing: C++26's T...[I] and e...[I] (P2662R3) in every language mode (libc++'s tuple)"},
    {.extension = Extension::ClangAddressSpace, .name = "clang_address_space", .vendor = ExtensionVendor::Clang, .reference = "clang: __attribute__((address_space(N))), a qualifier of a type: the numbered memory its objects are in"},
    {.extension = Extension::ClangExtVectorType, .name = "clang_ext_vector_type", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Vectors and Extended Vectors: __attribute__((ext_vector_type(N))) on an alias-declaration, a vector of N elements (libc++'s __algorithm/simd_utils.h)"},
    {.extension = Extension::ClangMatrixType, .name = "clang_matrix_type", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Matrices: __attribute__((matrix_type(R, C))) a matrix of R rows and C columns of an arithmetic type (-fenable-matrix)"},
    {.extension = Extension::ClangUsingDeclaratorAttributes, .name = "clang_using_declarator_attributes", .vendor = ExtensionVendor::Clang, .reference = "clang: attributes after a using-declarator (abseil's [[clang::annotate]], libc++'s using_if_exists)"},
    {.extension = Extension::ClangAccessDeclarations, .name = "clang_access_declarations", .vendor = ExtensionVendor::Clang, .reference = "C++03's access declaration (C++03 11.3/1, removed by C++11, [diff.cpp03]): a qualified-id ; in a class is the using-declaration of it, deprecated in C++98 and an error from C++11, as clang has it"},
    {.extension = Extension::ClangDeductionGuideAttributes, .name = "clang_deduction_guide_attributes", .vendor = ExtensionVendor::Clang, .reference = "an attribute-specifier-seq before a deduction-guide (libc++'s _LIBCPP_CTAD_SUPPORTED_FOR_TYPE), which the attributes do not change"},
    {.extension = Extension::ClangEmptyStructuredBinding, .name = "clang_empty_structured_binding", .vendor = ExtensionVendor::Clang, .reference = "clang: a structured binding declaration of no identifiers, auto [] = e, warned of (-Wempty-decomposition)"},
    {.extension = Extension::ClangStructuredBindingPacks, .name = "clang_structured_binding_packs", .vendor = ExtensionVendor::Clang, .reference = "C++26's structured binding packs (P1061R10) before C++26: auto [x, ...rest] = e in a template, warned of (-Wc++26-extensions)"},
    {.extension = Extension::ClangStructuredBindingAttributes, .name = "clang_structured_binding_attributes", .vendor = ExtensionVendor::Clang, .reference = "C++26's attributes of structured bindings (P0609R3) before C++26: auto [a [[maybe_unused]], b] = e, warned of (-Wc++26-extensions)"},
    {.extension = Extension::ClangForCoAwait, .name = "clang_for_co_await", .vendor = ExtensionVendor::Clang, .reference = "the Coroutines TS (N4775) [stmt.ranged]: for co_await, a range-based for statement that awaits its begin-expr and each increment, deprecated"},
    {.extension = Extension::ClangBlocks, .name = "clang_blocks", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Blocks: ^ a ptr-operator, a block pointer to a function type (Darwin's SDK declares functions taking one under __BLOCKS__)"},
    {.extension = Extension::ClangObjectiveC, .name = "clang_objective_c", .vendor = ExtensionVendor::Clang, .reference = "The Objective-C Programming Language, in Objective-C++ (-x objective-c++): @interface of a class without members, and the predeclared typedef-names id, Class and SEL"},
    {.extension = Extension::ClangSourceLocation, .name = "clang_source_location", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Source location builtins: __builtin_source_location(), std::source_location::current's primitive, and __builtin_FILE(), __builtin_FILE_NAME(), __builtin_FUNCTION(), __builtin_FUNCSIG() (with -fms-extensions), __builtin_LINE() and __builtin_COLUMN(), which in a default argument are the call's"},
    {.extension = Extension::ClangPredefinedNames, .name = "clang_predefined_names", .vendor = ExtensionVendor::Clang, .reference = "[dcl.fct.def.general]/8's __func__ (a keyword here, as clang lexes it) and clang's __FUNCTION__, __PRETTY_FUNCTION__ and, with -fms-extensions, __FUNCSIG__: the function's name as a static const char array"},
    {.extension = Extension::ClangBitCast, .name = "clang_bit_cast", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions: __builtin_bit_cast (type, expression), std::bit_cast ([bit.cast]) as a primitive"},
    {.extension = Extension::ClangDatasizeof, .name = "clang_datasizeof", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions: __datasizeof (type-id) and __datasizeof expression, the size without the tail padding of a class ([abi:layout]'s data size)"},
    {.extension = Extension::ClangGenericSelection, .name = "clang_generic_selection", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, C11 generic selections: C11 6.5.1.1's _Generic, an expression chosen by the type of another one or by a type-id"},
    {.extension = Extension::GnuAutoType, .name = "gnu_auto_type", .vendor = ExtensionVendor::Gnu, .reference = "GCC manual 6.7, Referring to a Type with typeof: __auto_type, the type of a variable's initializer (clang takes it in C++ as auto)"},
    {.extension = Extension::ClangArrayBounds, .name = "clang_array_bounds", .vendor = ExtensionVendor::Clang, .reference = "clang UndefinedBehaviorSanitizer: -fsanitize=array-bounds: an index outside an array whose bound is known, here with -fsanitize-trap; no_sanitize"},
    {.extension = Extension::ClangVla, .name = "clang_vla", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions: variable length arrays in C++ (C99's, GCC manual 6.20 Arrays of Variable Length): an automatic array whose bound is a run-time value"},
    {.extension = Extension::ClangUnnamedParenthesizedPack, .name = "clang_unnamed_parenthesized_pack", .vendor = ExtensionVendor::Clang, .reference = "a function parameter pack without a name in parentheses, T (&...)[3]: no production of C++20's, taken with -Wanonymous-pack-parens (CWG1488)"},
    {.extension = Extension::ClangConvertvector, .name = "clang_convertvector", .vendor = ExtensionVendor::Clang, .reference = "clang Language Extensions, Vector Operations: __builtin_convertvector (vector, type), each element converted to the vector type's element type"},
    {.extension = Extension::ClangLambdaTemplateParameters, .name = "clang_lambda_template_parameters", .vendor = ExtensionVendor::Clang, .reference = "clang: a template-parameter-list after the lambda-introducer (P0428R2) is accepted before C++20 (libc++'s <__algorithm/simd_utils.h> uses it in C++17)"},
    {.extension = Extension::ClangLambdaAttributes, .name = "clang_lambda_attributes", .vendor = ExtensionVendor::Clang, .reference = "clang: an attribute-specifier-seq before the lambda-declarator or compound-statement (P2173R1, C++23) is accepted in earlier editions (libc++'s <format> uses it)"},

    /* Microsoft (-fms-extensions) */
    {.extension = Extension::MicrosoftDeclspec, .name = "microsoft_declspec", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: __declspec(attribute-list) among the declaration specifiers (clang's ParseMicrosoftDeclSpecs)"},
    {.extension = Extension::MicrosoftUnaligned, .name = "microsoft_unaligned", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: __unaligned, a cv-qualifier (clang's Qualifiers::Unaligned)"},
    {.extension = Extension::MicrosoftCallingConvention, .name = "microsoft_calling_convention", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: __cdecl, __stdcall, __fastcall, __thiscall and __vectorcall, keywords that are attributes of a function type (clang's ParseMicrosoftTypeAttributes)"},
    {.extension = Extension::MicrosoftTypeKeywords, .name = "microsoft_type_keywords", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: __int8 .. __int64 (__int64 is long long) and __nullptr"},
    {.extension = Extension::MicrosoftSeh, .name = "microsoft_seh", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: structured exception handling: __try with an __except or __finally, __leave, and the builtins _exception_code and _exception_info (and their __ spellings), usable in an __except only"},
    {.extension = Extension::MicrosoftUuidof, .name = "microsoft_uuidof", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: __uuidof(type-id) and __uuidof(expression), the GUID that __declspec(uuid(\"...\")) gives a class: an lvalue of const _GUID"},
    {.extension = Extension::MicrosoftPragmaOperator, .name = "microsoft_pragma_operator", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: __pragma(pp-tokens), the #pragma operator"},
    {.extension = Extension::MicrosoftOperatorNameMacros, .name = "microsoft_operator_name_macros", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: and, or, ... can be macro names"},
    {.extension = Extension::MicrosoftInvalidPaste, .name = "microsoft_invalid_paste", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: a ## that forms no token keeps both, with a warning"},
    {.extension = Extension::MicrosoftThrow, .name = "microsoft_throw", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC: a thrown object's ThrowInfo (type descriptors, catchable types, copy and destroy callbacks) is what cl.exe's runtime reads of a throw"},
    {.extension = Extension::MicrosoftGoto, .name = "microsoft_goto", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC (-fms-compatibility): a goto past a variable's initialization is a warning (-Wmicrosoft-goto)"},
    {.extension = Extension::MicrosoftNarrowing, .name = "microsoft_narrowing", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC (-fms-extensions on another target, or -fms-compatibility-version before 19.00): a narrowing conversion in a list initialization is accepted"},
    {.extension = Extension::MicrosoftInaccessibleDirectBase, .name = "microsoft_inaccessible_direct_base", .vendor = ExtensionVendor::Microsoft, .reference = "MSVC (-fms-compatibility): a conversion to a direct base that is also an inherited one, ambiguous, reaches the direct base, with a warning"},

    /* vroom's own, for its library's headers */
    {.extension = Extension::VccRequires, .name = "vcc_requires", .vendor = ExtensionVendor::Vcc, .reference = "doc/manual/extensions.md: __requires, another spelling of requires, in every edition: a class template whose special member functions are trivial or deleted by its arguments needs no base classes for it before C++20"},
    {.extension = Extension::VccIteratorIncrement, .name = "vcc_iterator_increment", .vendor = ExtensionVendor::Vcc, .reference = "doc/manual/options/cxx-library.md: with vroom's library, whose iterators are pointers, ++ and -- of a pointer that a function returns: ++v.begin(), which other libraries' classes allow"},
    {.extension = Extension::VccIteratorLookup, .name = "vcc_iterator_lookup", .vendor = ExtensionVendor::Vcc, .reference = "doc/manual/options/cxx-library.md: with vroom's library, an unqualified call that has a pointer among its arguments and finds nothing is looked up in std: sort(v.begin(), v.end()), which other libraries' classes allow"},
});
// clang-format on

static_assert(rows_follow_enumerators(extension_descriptions,
                                      &ExtensionDescription::extension),
              "extension_descriptions has a row per Extension, in its order");

} // namespace cplusplus
