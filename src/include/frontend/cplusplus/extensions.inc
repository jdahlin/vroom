/*
 * The extensions ([intro.compliance]/8: "A conforming implementation may
 * have extensions ..., provided they do not alter the behavior of any
 * well-formed program") the front end has, each with the implementation it
 * comes from and where that one documents it.  Code that implements one is
 * in ext/VENDOR/ where it can be, and asks behavior.has(extension::NAME);
 * its comment cites the extension as [ext:NAME], which
 * vtest check spec-refs checks names a row here.  The syntax an extension
 * adds is in grammar.inc, and code that parses it quotes those productions
 * as it quotes the standard's.  Where the code cannot be moved out of the
 * standard's, a comment about the extension in general carries the tag
 * [ext.VENDOR].  A choice the standard leaves to the
 * implementation (implementation-defined or undefined behavior), made as
 * that implementation makes it, is no extension: its tag is [impl.VENDOR].
 *
 * EXTENSION(name, vendor, reference)
 */

/* GNU (GCC's preprocessor and compiler; clang has them too) */
EXTENSION(GnuLineMarker, "gnu_line_marker", Gnu,
          "GNU cpp manual 9, Preprocessor Output: # linenum filename flags")
EXTENSION(GnuIncludeNext, "gnu_include_next", Gnu, "GNU cpp manual 2.7, Wrapper Headers: #include_next")
EXTENSION(GnuNamedVariadicMacro, "gnu_named_variadic_macro", Gnu, "GCC manual 6.21, Variadic Macros: #define f(args...)")
EXTENSION(GnuCommaPaste, "gnu_comma_paste", Gnu,
          "GCC manual 6.21, Variadic Macros: , ## __VA_ARGS__ deletes the comma")
EXTENSION(GnuIdentDirective, "gnu_ident_directive", Gnu, "GNU cpp manual 11, Other Directives: #ident, #sccs")
EXTENSION(GnuPragmas, "gnu_pragmas", Gnu,
          "GNU cpp manual 7, Pragmas: GCC poison, GCC system_header, GCC warning, GCC error")
EXTENSION(GnuPushPopMacro, "gnu_push_pop_macro", Gnu,
          "GCC manual 6.62.13, Push/Pop Macro Pragmas (Microsoft's, in GCC too)")
EXTENSION(GnuPragmaMessage, "gnu_pragma_message", Gnu, "GCC manual 6.62.11, Diagnostic Pragmas: #pragma message")
EXTENSION(GnuCommonPredefinedMacros, "gnu_common_predefined_macros", Gnu,
          "GNU cpp manual 3.7.2: __COUNTER__, __INCLUDE_LEVEL__, __BASE_FILE__, __TIMESTAMP__")
/* GNU's C++ (ext/gnu/) */
EXTENSION(GnuAlternateKeywords, "gnu_alternate_keywords", Gnu,
          "GCC manual 6.48, Alternate Keywords: __inline__, __const__, __signed__, "
          "__volatile__, __asm__, __alignof__ for inline, const, signed, volatile, asm, alignof")
EXTENSION(GnuThreadLocal, "gnu_thread_local", Gnu,
          "GCC manual, Thread-Local Storage: __thread as a storage-class specifier")
EXTENSION(GnuAttributes, "gnu_attributes", Gnu,
          "GCC manual 6.39, Attribute Syntax: __attribute__ ((attribute-list))")
EXTENSION(GnuLibraryBuiltins, "gnu_library_builtins", Gnu,
          "GCC manual 6.63, Other Built-in Functions Provided by GCC: __builtin_ forms "
          "of the ISO C library functions")
EXTENSION(GnuAsmLabels, "gnu_asm_labels", Gnu,
          "GCC manual 6.47.4, Controlling Names Used in Assembler Code: T x asm (\"name\")")
EXTENSION(GnuAsmStatements, "gnu_asm_statements", Gnu,
          "GCC manual 6.47, Using Assembly Language with C: asm statements, basic and "
          "extended (asm volatile (\"...\" : outputs : inputs : clobbers))")
EXTENSION(GnuRestrict, "gnu_restrict", Gnu,
          "GCC manual 7.3, Restricting Pointer Aliasing: __restrict__ as a cv-qualifier")
EXTENSION(GnuExtensionKeyword, "gnu_extension_keyword", Gnu,
          "GCC manual 6.48, Alternate Keywords: __extension__ before a declaration or expression")
EXTENSION(GnuInt128, "gnu_int128", Gnu,
          "GCC manual 6.9, 128-bit Integers: __int128 and unsigned __int128, an extended "
          "integer type ([basic.fundamental]/2)")
EXTENSION(GnuFloat128, "gnu_float128", Gnu,
          "GCC manual 6.12, Additional Floating Types: __float128, IEEE binary128")
EXTENSION(ClangFloat16, "clang_float16", Clang,
          "clang Language Extensions, Half-Precision Floating Point: _Float16, __fp16 "
          "and __bf16, types of 16 bits")
EXTENSION(ClangCharTypeKeywords, "clang_char_type_keywords", Clang,
          "clang: __char16_t and __char32_t, the spellings of char16_t and char32_t that libc++ "
          "uses where the standard's keywords are off (C++03)")
EXTENSION(GnuComplex, "gnu_complex", Gnu,
          "GCC manual 6.12, Complex Numbers: _Complex, __complex__ and __complex with float, "
          "double and long double")
EXTENSION(GnuStaticFloatInit, "gnu_static_float_init", Gnu,
          "GCC (C++98): a const static data member of floating-point type initialized in its class")
EXTENSION(GnuVectorSize, "gnu_vector_size", Gnu,
          "GCC manual 6.37, Using Vector Instructions through Built-in Functions: "
          "__attribute__((vector_size(N))) on a typedef or variable, a vector of N bytes")
EXTENSION(GnuZeroLengthArray, "gnu_zero_length_array", Gnu,
          "GCC manual 6.18, Arrays of Length Zero: T[0], which clang's __is_array and "
          "__is_bounded_array do not count as an array")
EXTENSION(GnuTypeof, "gnu_typeof", Gnu,
          "GCC manual 6.7, Referring to a Type with typeof: typeof, __typeof and __typeof__ "
          "(expression) or (type-id), a type-specifier (glibc's <math.h> casts through it)")
EXTENSION(GnuAlignofExpression, "gnu_alignof_expression", Gnu,
          "GCC manual 6.46, Inquiring on Alignment of Types or Variables: alignof and "
          "__alignof__ of an expression, the alignment of its type")
EXTENSION(GnuLabelsAsValues, "gnu_labels_as_values", Gnu,
          "GCC manual 6.3, Labels as Values: &&label and goto *expression;")
EXTENSION(GnuLocalLabels, "gnu_local_labels", Gnu,
          "GCC manual 6.4, Locally Declared Labels: __label__ a, b; in a block")
EXTENSION(GnuConditionalOmitted, "gnu_conditional_omitted", Gnu,
          "GCC manual 6.8, Conditionals with Omitted Operands: x ? : y, x evaluated once")
EXTENSION(GnuDesignatedInitializers, "gnu_designated_initializers", Gnu,
          "GCC manual 6.29, Designated Initializers: C99's [index] =, .a.b =, a list that "
          "mixes clauses with designators, [first ... last] =, and the obsolete field:")
EXTENSION(GnuCompoundLiterals, "gnu_compound_literals", Gnu,
          "GCC manual 6.30, Compound Literals: C99's (type-id) { initializer-list } in C++")
EXTENSION(GnuOffsetof, "gnu_offsetof", Gnu,
          "GCC manual 6.53, Support for offsetof: __builtin_offsetof (type, member), "
          "<cstddef>'s offsetof ([support.types.layout]/1)")
EXTENSION(GnuVaArg, "gnu_va_arg", Gnu,
          "GCC manual 6.55 (Variable Arguments): __builtin_va_arg (va_list, type), "
          "<cstdarg>'s va_arg ([cstdarg.syn])")
EXTENSION(GnuStatementExpressions, "gnu_statement_expressions", Gnu,
          "GCC manual 6.1, Statements and Declarations in Expressions: ({ ... })")

/* clang */
EXTENSION(ClangFeatureChecks, "clang_feature_checks", Clang,
          "clang Language Extensions, Feature Checking Macros: __has_feature, __has_builtin, ...")
EXTENSION(ClangHasIncludeNext, "clang_has_include_next", Clang, "clang Language Extensions: __has_include_next")
EXTENSION(ClangTrailingPackOrdering, "clang_trailing_pack_ordering", Clang,
          "clang SemaTemplateDeduction.cpp, partial ordering's trailing pack tie-breaker (CWG1432, "
          "open): D<T> is more specialized than D<T, Ts...> though each is deduced from the other")
EXTENSION(ClangBuiltinTemplates, "clang_builtin_templates", Clang,
          "clang's BuiltinTemplates.td: __builtin_common_type, ...")
EXTENSION(ClangBuiltinFunctions, "clang_builtin_functions", Clang,
          "clang Language Extensions, Builtin Functions: __builtin_NAME functions that are not "
          "C library functions, such as __builtin_coro_resume")
EXTENSION(ClangFileNameMacro, "clang_file_name_macro", Clang, "clang Language Extensions: __FILE_NAME__")
EXTENSION(ClangFltEvalMethod, "clang_flt_eval_method", Clang,
          "__FLT_EVAL_METHOD__, as #pragma clang fp eval_method sets it (0 on this target)")
EXTENSION(ClangLaterEditionFeatures, "clang_later_edition_features", Clang,
          "a later edition's preprocessor in an earlier one, with a warning: #elifdef, #elifndef, "
          "#warning (C++23), omitted variable arguments (C++20), variadic macros (C++11); "
          "an alias-declaration as an init-statement (P2360R0, C++23); explicit ( constant-expression ) "
          "(P0892R2, C++20); static lambdas (P1169R4), explicit object member functions (P0847R7) and "
          "[[assume]] (P1774R8), all C++23; a using-enum-declaration naming an enumeration through "
          "a simple-template-id (CWG2621)")
EXTENSION(ClangImportDirective, "clang_import_directive", Clang, "Objective-C's #import, an include done once")
EXTENSION(ClangEmbed, "clang_embed", Clang,
          "C23 6.10.4 #embed and __has_embed (C++26's [cpp.embed], P1967R14) in C++")
EXTENSION(ClangPtrauthVtablePointer, "clang_ptrauth_vtable_pointer", Clang,
          "clang Attributes, ptrauth_vtable_pointer: how a polymorphic class's virtual table pointer is signed")
EXTENSION(ClangDiagnoseIf, "clang_diagnose_if", Clang,
          "clang Attributes, diagnose_if: an error or warning at a call whose arguments make the condition true")
EXTENSION(ClangInitializerList, "clang_initializer_list", Clang,
          "the backing array of a std::initializer_list evaluated in constant expressions, as clang does")
EXTENSION(ClangUnicodeWhiteSpace, "clang_unicode_white_space", Clang,
          "white space beyond [lex.charset]/1's (U+00A0, U+2000, ...), with a warning")

EXTENSION(ClangTypeTraitNames, "clang_type_trait_names", Clang,
          "clang Language Extensions, Type Trait Primitives: a type trait's keyword not "
          "followed by ( is an identifier (libstdc++ names templates __is_signed, "
          "__make_unsigned, ...)")
EXTENSION(ClangTypeTraits, "clang_type_traits", Clang,
          "clang Language Extensions, Type Trait Primitives: __is_same(T, U), "
          "__remove_cv(T), ... as expressions and type-specifiers")
EXTENSION(ClangNullability, "clang_nullability", Clang,
          "clang Language Extensions, Nullability: _Nonnull, _Nullable, _Nullable_result "
          "and _Null_unspecified as cv-qualifiers, which do not change the type; "
          "_Nullable also after a class-key")
EXTENSION(ClangPtrauthQualifier, "clang_ptrauth_qualifier", Clang,
          "clang Pointer Authentication, __ptrauth qualifier: __ptrauth(key, address, extra), "
          "how a pointer is signed in memory")
EXTENSION(ClangMusttail, "clang_musttail", Clang,
          "clang Attributes, musttail: [[clang::musttail]] return f(x); a call guaranteed to be a "
          "tail call")
EXTENSION(ClangDeletedFunctionMessage, "clang_deleted_function_message", Clang,
          "C++26's = delete(\"reason\") (P2573R2) in earlier editions, with a warning")
EXTENSION(ClangNoOperatorNames, "clang_no_operator_names", Clang,
          "-fno-operator-names: and, or, ... are identifiers ([lex.digraph]/2 off)")
EXTENSION(ClangAtomic, "clang_atomic", Clang,
          "clang Language Extensions, C11 _Atomic in C++: _Atomic(T) a type with C11's "
          "atomic type's layout (C23 6.2.5)")
EXTENSION(ClangC11Keywords, "clang_c11_keywords", Clang,
          "clang Language Extensions, C11 keywords in C++: _Static_assert, _Alignas and "
          "_Alignof, other spellings of static_assert, alignas and alignof with the same "
          "meaning (clang: -Wc11-extensions)")
EXTENSION(ClangDecltype, "clang_decltype", Clang,
          "clang Language Extensions, __decltype: another spelling of decltype, in every "
          "edition (C++98 too, with decltype's meaning)")
EXTENSION(ClangC11ThreadLocal, "clang_c11_thread_local", Clang,
          "clang Language Extensions, C11 _Thread_local in C++: a storage-class-specifier with "
          "C11's rules (constant initialization, trivial destruction, static or namespace "
          "scope), accessed directly, without thread_local's wrapper functions")
EXTENSION(ClangAvailability, "clang_availability", Clang,
          "clang Attributes, availability: availability(platform, introduced=version, ...), "
          "a version a pp-number such as 10.12.1")
EXTENSION(ClangPragmaAttribute, "clang_pragma_attribute", Clang,
          "clang Language Extensions, #pragma clang attribute: push and pop of a "
          "target(\"features\") attribute over the functions defined between them")
EXTENSION(ClangBitInt, "clang_bit_int", Clang,
          "clang Language Extensions, _BitInt (C23 6.2.5) in C++: _BitInt(N) a type-specifier")
EXTENSION(ClangPackIndexing, "clang_pack_indexing", Clang,
          "clang Language Extensions, Pack indexing: C++26's T...[I] and e...[I] "
          "(P2662R3) in every language mode (libc++'s tuple)")
EXTENSION(ClangAddressSpace, "clang_address_space", Clang,
          "clang: __attribute__((address_space(N))), a qualifier of a type: the "
          "numbered memory its objects are in")
EXTENSION(ClangExtVectorType, "clang_ext_vector_type", Clang,
          "clang Language Extensions, Vectors and Extended Vectors: "
          "__attribute__((ext_vector_type(N))) on an alias-declaration, a vector of N "
          "elements (libc++'s __algorithm/simd_utils.h)")
EXTENSION(ClangMatrixType, "clang_matrix_type", Clang,
          "clang Language Extensions, Matrices: __attribute__((matrix_type(R, C))) "
          "a matrix of R rows and C columns of an arithmetic type (-fenable-matrix)")
EXTENSION(ClangUsingDeclaratorAttributes, "clang_using_declarator_attributes", Clang,
          "clang: attributes after a using-declarator (abseil's [[clang::annotate]], "
          "libc++'s using_if_exists)")
EXTENSION(ClangAccessDeclarations, "clang_access_declarations", Clang,
          "C++03's access declaration (C++03 11.3/1, removed by C++11, "
          "[diff.cpp03]): a qualified-id ; in a class is the using-declaration of it, "
          "deprecated in C++98 and an error from C++11, as clang has it")
EXTENSION(ClangDeductionGuideAttributes, "clang_deduction_guide_attributes", Clang,
          "an attribute-specifier-seq before a deduction-guide (libc++'s "
          "_LIBCPP_CTAD_SUPPORTED_FOR_TYPE), which the attributes do not change")
EXTENSION(ClangEmptyStructuredBinding, "clang_empty_structured_binding", Clang,
          "clang: a structured binding declaration of no identifiers, auto [] = e, "
          "warned of (-Wempty-decomposition)")
EXTENSION(ClangStructuredBindingPacks, "clang_structured_binding_packs", Clang,
          "C++26's structured binding packs (P1061R10) before C++26: "
          "auto [x, ...rest] = e in a template, warned of (-Wc++26-extensions)")
EXTENSION(ClangForCoAwait, "clang_for_co_await", Clang,
          "the Coroutines TS (N4775) [stmt.ranged]: for co_await, a range-based for "
          "statement that awaits its begin-expr and each increment, deprecated")
EXTENSION(ClangBlocks, "clang_blocks", Clang,
          "clang Language Extensions, Blocks: ^ a ptr-operator, a block pointer to a "
          "function type (Darwin's SDK declares functions taking one under __BLOCKS__)")
EXTENSION(ClangSourceLocation, "clang_source_location", Clang,
          "clang Language Extensions, Source location builtins: __builtin_source_location(), "
          "std::source_location::current's primitive, and __builtin_FILE(), __builtin_FILE_NAME(), "
          "__builtin_FUNCTION(), __builtin_FUNCSIG() (with -fms-extensions), "
          "__builtin_LINE() and __builtin_COLUMN(), which in a default "
          "argument are the call's")
EXTENSION(ClangPredefinedNames, "clang_predefined_names", Clang,
          "[dcl.fct.def.general]/8's __func__ (a keyword here, as clang lexes it) and "
          "clang's __FUNCTION__, __PRETTY_FUNCTION__ and, with -fms-extensions, "
          "__FUNCSIG__: the function's name as a "
          "static const char array")
EXTENSION(ClangBitCast, "clang_bit_cast", Clang,
          "clang Language Extensions: __builtin_bit_cast (type, expression), "
          "std::bit_cast ([bit.cast]) as a primitive")
EXTENSION(ClangDatasizeof, "clang_datasizeof", Clang,
          "clang Language Extensions: __datasizeof (type-id) and __datasizeof expression, "
          "the size without the tail padding of a class ([abi:layout]'s data size)")
EXTENSION(ClangGenericSelection, "clang_generic_selection", Clang,
          "clang Language Extensions, C11 generic selections: C11 6.5.1.1's _Generic, an "
          "expression chosen by the type of another one or by a type-id")
EXTENSION(GnuAutoType, "gnu_auto_type", Gnu,
          "GCC manual 6.7, Referring to a Type with typeof: __auto_type, the type of a "
          "variable's initializer (clang takes it in C++ as auto)")
EXTENSION(ClangArrayBounds, "clang_array_bounds", Clang,
          "clang UndefinedBehaviorSanitizer: -fsanitize=array-bounds: an index outside an "
          "array whose bound is known, here with -fsanitize-trap; no_sanitize")
EXTENSION(ClangVla, "clang_vla", Clang,
          "clang Language Extensions: variable length arrays in C++ (C99's, GCC manual 6.20 "
          "Arrays of Variable Length): an automatic array whose bound is a run-time value")
EXTENSION(ClangUnnamedParenthesizedPack, "clang_unnamed_parenthesized_pack", Clang,
          "a function parameter pack without a name in parentheses, T (&...)[3]: no production "
          "of C++20's, taken with -Wanonymous-pack-parens (CWG1488)")
EXTENSION(ClangConvertvector, "clang_convertvector", Clang,
          "clang Language Extensions, Vector Operations: __builtin_convertvector (vector, type), "
          "each element converted to the vector type's element type")
EXTENSION(ClangLambdaTemplateParameters, "clang_lambda_template_parameters", Clang,
          "clang: a template-parameter-list after the lambda-introducer (P0428R2) is "
          "accepted before C++20 (libc++'s <__algorithm/simd_utils.h> uses it in C++17)")
EXTENSION(ClangLambdaAttributes, "clang_lambda_attributes", Clang,
          "clang: an attribute-specifier-seq before the lambda-declarator or compound-statement "
          "(P2173R1, C++23) is accepted in earlier editions (libc++'s <format> uses it)")

/* Microsoft (-fms-extensions) */
EXTENSION(MicrosoftDeclspec, "microsoft_declspec", Microsoft,
          "MSVC: __declspec(attribute-list) among the declaration specifiers (clang's "
          "ParseMicrosoftDeclSpecs)")
EXTENSION(MicrosoftUnaligned, "microsoft_unaligned", Microsoft,
          "MSVC: __unaligned, a cv-qualifier (clang's Qualifiers::Unaligned)")
EXTENSION(MicrosoftCallingConvention, "microsoft_calling_convention", Microsoft,
          "MSVC: __cdecl, __stdcall, __fastcall, __thiscall and __vectorcall, "
          "keywords that are attributes of a function type (clang's "
          "ParseMicrosoftTypeAttributes)")
EXTENSION(MicrosoftTypeKeywords, "microsoft_type_keywords", Microsoft,
          "MSVC: __int8 .. __int64 (__int64 is long long) and __nullptr")
EXTENSION(MicrosoftSeh, "microsoft_seh", Microsoft,
          "MSVC: structured exception handling: __try with an __except or "
          "__finally, __leave, and the builtins _exception_code and "
          "_exception_info (and their __ spellings), usable in an __except only")
EXTENSION(MicrosoftPragmaOperator, "microsoft_pragma_operator", Microsoft, "MSVC: __pragma(pp-tokens), the #pragma operator")
EXTENSION(MicrosoftOperatorNameMacros, "microsoft_operator_name_macros", Microsoft,
          "MSVC: and, or, ... can be macro names")
EXTENSION(MicrosoftInvalidPaste, "microsoft_invalid_paste", Microsoft,
          "MSVC: a ## that forms no token keeps both, with a warning")
EXTENSION(MicrosoftThrow, "microsoft_throw", Microsoft,
          "MSVC: a thrown object's ThrowInfo (type descriptors, catchable types, copy and destroy "
          "callbacks) is what cl.exe's runtime reads of a throw")
EXTENSION(MicrosoftGoto, "microsoft_goto", Microsoft,
          "MSVC (-fms-compatibility): a goto past a variable's initialization is a warning "
          "(-Wmicrosoft-goto)")
EXTENSION(MicrosoftNarrowing, "microsoft_narrowing", Microsoft,
          "MSVC (-fms-extensions on another target, or -fms-compatibility-version before 19.00): a "
          "narrowing conversion in a list initialization is accepted")
EXTENSION(MicrosoftInaccessibleDirectBase, "microsoft_inaccessible_direct_base", Microsoft,
          "MSVC (-fms-compatibility): a conversion to a direct base that is also an inherited "
          "one, ambiguous, reaches the direct base, with a warning")
