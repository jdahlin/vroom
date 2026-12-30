/*
 * grammar.h: the grammar the extensions of extensions.h add, in the notation
 * of [syntax]: a nonterminal, an alternative of it, terminals as they are
 * spelled, _opt for the subscript.  This is the extensions' counterpart of
 * the standard's bnf blocks (work/spec/cxx-spec) and of the ABI's mangling
 * grammar (work/spec/itanium-abi-grammar.tsv): code that parses an extension
 * cites it as [ext:NAME] and quotes its productions, and
 * vtest check spec-refs checks each quote against these rows, as it
 * checks the standard's.  It and vtest --gen syntax-views read the rows as
 * text, one row a line; no code of the front end reads the table.
 *
 * A row with .alternative
 *     A standard nonterminal: an alternative the extension adds to it (not
 *     one the standard has).  Any other nonterminal is the extension's own
 *     and begins with its vendor (gnu-, clang-, microsoft-), so that it is
 *     never taken for the standard's.  Every nonterminal an alternative
 *     uses is the standard's or one defined here.
 * A row with .terminals
 *     A nonterminal whose alternatives are keywords listed elsewhere: where.
 *
 * An extension that adds no syntax (another spelling of a keyword, a
 * pragma's meaning, a predefined macro) has no rows.
 */
#pragma once

namespace cplusplus
{

struct ExtensionProduction {
    Extension extension;
    const char *nonterminal;
    const char *alternative = ""; /* "" in a row with .terminals */
    const char *terminals = "";   /* "" in a row with .alternative */
};

// clang-format off
inline constexpr auto extension_productions = std::to_array<ExtensionProduction>({
    /* ---- the preprocessing directives ([cpp.pre]/1's control-line) ---- */

    /* GNU cpp manual 9, Preprocessor Output; flags 1 to 4 */
    {.extension = Extension::GnuLineMarker, .nonterminal = "control-line", .alternative = "# digit-sequence \" s-char-sequence_opt \" pp-tokens_opt new-line"},
    /* GNU cpp manual 2.7, Wrapper Headers */
    {.extension = Extension::GnuIncludeNext, .nonterminal = "control-line", .alternative = "# include_next pp-tokens new-line"},
    /* GNU cpp manual 11, Other Directives */
    {.extension = Extension::GnuIdentDirective, .nonterminal = "control-line", .alternative = "# ident pp-tokens new-line"},
    {.extension = Extension::GnuIdentDirective, .nonterminal = "control-line", .alternative = "# sccs pp-tokens new-line"},
    /* GCC manual 6.21, Variadic Macros: #define f(args...) */
    {.extension = Extension::GnuNamedVariadicMacro, .nonterminal = "control-line", .alternative = "# define identifier lparen identifier ... ) replacement-list new-line"},
    {.extension = Extension::GnuNamedVariadicMacro, .nonterminal = "control-line", .alternative = "# define identifier lparen identifier-list , identifier ... ) replacement-list new-line"},
    /* Objective-C's #import */
    {.extension = Extension::ClangImportDirective, .nonterminal = "control-line", .alternative = "# import pp-tokens new-line"},
    /* C23 6.10.4 (C++26's [cpp.embed]) */
    {.extension = Extension::ClangEmbed, .nonterminal = "control-line", .alternative = "# embed pp-tokens new-line"},
    /* (MSVC's __pragma ( pp-tokens_opt ) is an operator like _Pragma, which
       no production has either: [cpp.pragma.op]) */

    /* clang, P2173R1 (C++23): attributes after the lambda-introducer or its
       template-parameter-list */
    {.extension = Extension::ClangLambdaAttributes, .nonterminal = "lambda-expression", .alternative = "lambda-introducer attribute-specifier-seq lambda-declarator_opt compound-statement"},
    {.extension = Extension::ClangObjectiveC, .nonterminal = "declaration", .alternative = "clang-objective-c-interface"},
    {.extension = Extension::ClangObjectiveC, .nonterminal = "clang-objective-c-interface", .alternative = "@ interface identifier @ end"},
    {.extension = Extension::ClangObjectiveC, .nonterminal = "clang-objective-c-interface", .alternative = "@ interface identifier ; @ end"},
    {.extension = Extension::ClangLambdaAttributes, .nonterminal = "lambda-expression", .alternative = "lambda-introducer < template-parameter-list > requires-clause_opt attribute-specifier-seq lambda-declarator_opt compound-statement"},

    /* ---- GCC's attributes (GCC manual 6.39, Attribute Syntax) ---- */

    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute-specifier", .alternative = "__attribute__ ( ( gnu-attribute-list ) )"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute-specifier-seq", .alternative = "gnu-attribute-specifier-seq_opt gnu-attribute-specifier"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute-list", .alternative = "gnu-attribute_opt"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute-list", .alternative = "gnu-attribute-list , gnu-attribute_opt"},
    /* (a keyword is an identifier there, as in [dcl.attr.grammar]/5) */
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute", .alternative = "identifier"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute", .alternative = "identifier ( gnu-attribute-arguments_opt )"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute-arguments", .alternative = "identifier"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute-arguments", .alternative = "identifier , expression-list"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute-arguments", .alternative = "expression-list"},
    /* the gnu:: (__gnu__::) spelling in the standard's syntax, parsed as the
       same node where it has an effect */
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-attribute-specifier", .alternative = "[ [ attribute-using-prefix_opt gnu-scoped-attribute-list ] ]"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-scoped-attribute-list", .alternative = "gnu-scoped-attribute_opt"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-scoped-attribute-list", .alternative = "gnu-scoped-attribute-list , gnu-scoped-attribute_opt"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-scoped-attribute", .alternative = "attribute"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-scoped-attribute", .alternative = "attribute-namespace :: gnu-attribute"},
    {.extension = Extension::GnuAttributes, .nonterminal = "gnu-scoped-attribute", .alternative = "gnu-attribute"},
    /* where the standard's attribute-specifiers go, and the places only
       GCC's syntax has: among the decl-specifiers, after a declarator (with a
       declarator-id), after a namespace's name */
    {.extension = Extension::GnuAttributes, .nonterminal = "attribute-specifier", .alternative = "gnu-attribute-specifier"},
    {.extension = Extension::GnuAttributes, .nonterminal = "decl-specifier", .alternative = "gnu-attribute-specifier"},
    /* after a bit-field's width */
    {.extension = Extension::GnuAttributes, .nonterminal = "member-declarator", .alternative = "identifier_opt attribute-specifier-seq_opt : constant-expression gnu-attribute-specifier-seq brace-or-equal-initializer_opt"},
    /* after a member's virt-specifiers */
    {.extension = Extension::GnuAttributes, .nonterminal = "virt-specifier-seq", .alternative = "virt-specifier-seq gnu-attribute-specifier"},
    /* MSVC's (clang's ParseMicrosoftDeclSpecs), where GCC's attributes go; the
       parser's node is gnu-attribute-specifier's */
    {.extension = Extension::MicrosoftDeclspec, .nonterminal = "microsoft-declspec", .alternative = "__declspec ( gnu-attribute-list )"},
    {.extension = Extension::MicrosoftDeclspec, .nonterminal = "attribute-specifier", .alternative = "microsoft-declspec"},
    {.extension = Extension::MicrosoftDeclspec, .nonterminal = "decl-specifier", .alternative = "microsoft-declspec"},
    /* MSVC's __unaligned (clang's ParseMicrosoftTypeAttributes) */
    {.extension = Extension::MicrosoftUnaligned, .nonterminal = "cv-qualifier", .alternative = "__unaligned"},
    /* MSVC's __uuidof (clang's ParseCXXUuidof) */
    {.extension = Extension::MicrosoftUuidof, .nonterminal = "primary-expression", .alternative = "microsoft-uuidof-expression"},
    {.extension = Extension::MicrosoftUuidof, .nonterminal = "microsoft-uuidof-expression", .alternative = "__uuidof ( type-id )"},
    {.extension = Extension::MicrosoftUuidof, .nonterminal = "microsoft-uuidof-expression", .alternative = "__uuidof ( expression )"},
    /* MSVC's structured exception handling (clang's ParseSEHTryBlock,
       ParseSEHLeaveStatement); __except is an identifier, not a keyword */
    {.extension = Extension::MicrosoftSeh, .nonterminal = "statement", .alternative = "microsoft-seh-try-statement"},
    {.extension = Extension::MicrosoftSeh, .nonterminal = "microsoft-seh-try-statement", .alternative = "__try compound-statement microsoft-seh-handler"},
    {.extension = Extension::MicrosoftSeh, .nonterminal = "microsoft-seh-handler", .alternative = "__except ( expression ) compound-statement"},
    {.extension = Extension::MicrosoftSeh, .nonterminal = "microsoft-seh-handler", .alternative = "__finally compound-statement"},
    {.extension = Extension::MicrosoftSeh, .nonterminal = "jump-statement", .alternative = "microsoft-seh-leave-statement"},
    {.extension = Extension::MicrosoftSeh, .nonterminal = "microsoft-seh-leave-statement", .alternative = "__leave ;"},
    {.extension = Extension::GnuAttributes, .nonterminal = "declarator", .alternative = "ptr-declarator gnu-attribute-specifier-seq"},
    /* at the start of a parenthesized declarator (clang's ParseParenDeclarator) */
    {.extension = Extension::GnuAttributes, .nonterminal = "declarator", .alternative = "gnu-attribute-specifier-seq declarator"},
    {.extension = Extension::GnuAttributes, .nonterminal = "noptr-declarator", .alternative = "( gnu-attribute-specifier-seq ptr-declarator )"},
    {.extension = Extension::GnuAttributes, .nonterminal = "declarator", .alternative = "noptr-declarator parameters-and-qualifiers trailing-return-type gnu-attribute-specifier-seq"},
    {.extension = Extension::GnuAttributes, .nonterminal = "named-namespace-definition", .alternative = "inline_opt namespace attribute-specifier-seq_opt identifier gnu-attribute-specifier-seq { namespace-body }"},
    {.extension = Extension::GnuAttributes, .nonterminal = "using-directive", .alternative = "attribute-specifier-seq_opt using namespace nested-name-specifier_opt namespace-name gnu-attribute-specifier-seq ;"},
    {.extension = Extension::GnuAttributes, .nonterminal = "unnamed-namespace-definition", .alternative = "inline_opt namespace attribute-specifier-seq_opt gnu-attribute-specifier-seq { namespace-body }"},

    /* clang Attributes, availability: a gnu-attribute whose identifier is
       availability (or __availability__), in any gnu-attribute-list (which
       these rows cannot say: an extension adds no alternative to another's
       nonterminal) */
    {.extension = Extension::ClangAvailability, .nonterminal = "attribute-specifier", .alternative = "__attribute__ ( ( clang-availability-attribute ) )"},
    {.extension = Extension::ClangAvailability, .nonterminal = "clang-availability-attribute", .alternative = "identifier ( identifier , clang-availability-clause-list )"},
    {.extension = Extension::ClangAvailability, .nonterminal = "clang-availability-clause-list", .alternative = "clang-availability-clause"},
    {.extension = Extension::ClangAvailability, .nonterminal = "clang-availability-clause-list", .alternative = "clang-availability-clause-list , clang-availability-clause"},
    {.extension = Extension::ClangAvailability, .nonterminal = "clang-availability-clause", .alternative = "identifier"},
    {.extension = Extension::ClangAvailability, .nonterminal = "clang-availability-clause", .alternative = "identifier = pp-number"},
    {.extension = Extension::ClangAvailability, .nonterminal = "clang-availability-clause", .alternative = "identifier = string-literal"},

    /* ---- GCC manual 6.47.4, Controlling Names Used in Assembler Code ---- */

    {.extension = Extension::GnuAsmLabels, .nonterminal = "gnu-asm-label", .alternative = "asm ( string-literal )"},
    {.extension = Extension::GnuAsmLabels, .nonterminal = "declarator", .alternative = "ptr-declarator gnu-asm-label gnu-attribute-specifier-seq_opt"},
    {.extension = Extension::GnuAsmLabels, .nonterminal = "declarator", .alternative = "noptr-declarator parameters-and-qualifiers trailing-return-type gnu-asm-label gnu-attribute-specifier-seq_opt"},

    /* ---- GCC manual 7.3, Restricting Pointer Aliasing ---- */

    {.extension = Extension::GnuRestrict, .nonterminal = "cv-qualifier", .alternative = "__restrict"},
    {.extension = Extension::GnuRestrict, .nonterminal = "cv-qualifier", .alternative = "__restrict__"},

    /* ---- clang Language Extensions, Nullability ---- */

    {.extension = Extension::ClangNullability, .nonterminal = "cv-qualifier", .alternative = "_Nonnull"},
    {.extension = Extension::ClangNullability, .nonterminal = "cv-qualifier", .alternative = "_Nullable"},
    {.extension = Extension::ClangNullability, .nonterminal = "cv-qualifier", .alternative = "_Nullable_result"},
    {.extension = Extension::ClangNullability, .nonterminal = "cv-qualifier", .alternative = "_Null_unspecified"},
    {.extension = Extension::ClangNullability, .nonterminal = "class-key", .alternative = "class-key _Nullable"},

    /* ---- clang Pointer Authentication, __ptrauth qualifier ---- */

    {.extension = Extension::ClangPtrauthQualifier, .nonterminal = "decl-specifier", .alternative = "clang-ptrauth-qualifier"},
    {.extension = Extension::ClangPtrauthQualifier, .nonterminal = "ptr-operator", .alternative = "* attribute-specifier-seq_opt cv-qualifier-seq_opt clang-ptrauth-qualifier cv-qualifier-seq_opt"},
    {.extension = Extension::ClangPtrauthQualifier, .nonterminal = "clang-ptrauth-qualifier", .alternative = "__ptrauth ( expression-list )"},

    /* ---- GCC manual 6.48, Alternate Keywords: __extension__ ---- */

    {.extension = Extension::GnuExtensionKeyword, .nonterminal = "declaration", .alternative = "__extension__ declaration"},
    {.extension = Extension::GnuExtensionKeyword, .nonterminal = "block-declaration", .alternative = "__extension__ block-declaration"},
    {.extension = Extension::GnuExtensionKeyword, .nonterminal = "member-declaration", .alternative = "__extension__ member-declaration"},
    {.extension = Extension::GnuExtensionKeyword, .nonterminal = "unary-expression", .alternative = "__extension__ cast-expression"},

    /* ---- GCC manual 6.9, 128-bit Integers ---- */

    {.extension = Extension::GnuInt128, .nonterminal = "simple-type-specifier", .alternative = "__int128"},

    /* ---- GCC manual 6.12, Additional Floating Types ---- */

    {.extension = Extension::GnuFloat128, .nonterminal = "simple-type-specifier", .alternative = "__float128"},

    {.extension = Extension::ClangFloat16, .nonterminal = "simple-type-specifier", .alternative = "_Float16"},
    {.extension = Extension::ClangFloat16, .nonterminal = "simple-type-specifier", .alternative = "__bf16"},
    {.extension = Extension::ClangFloat16, .nonterminal = "simple-type-specifier", .alternative = "__fp16"},

    /* ---- GCC manual 6.7, Referring to a Type with typeof ---- */

    {.extension = Extension::GnuTypeof, .nonterminal = "simple-type-specifier", .alternative = "gnu-typeof-specifier"},
    {.extension = Extension::GnuTypeof, .nonterminal = "gnu-typeof-specifier", .alternative = "typeof ( expression )"},
    {.extension = Extension::GnuTypeof, .nonterminal = "gnu-typeof-specifier", .alternative = "typeof ( type-id )"},
    {.extension = Extension::GnuTypeof, .nonterminal = "gnu-typeof-specifier", .alternative = "typeof unary-expression"},

    /* ---- GCC manual 6.46, Inquiring on Alignment of Types or Variables ---- */

    {.extension = Extension::GnuAlignofExpression, .nonterminal = "unary-expression", .alternative = "alignof unary-expression"},

    /* ---- clang Language Extensions, __datasizeof ---- */

    {.extension = Extension::ClangDatasizeof, .nonterminal = "unary-expression", .alternative = "__datasizeof unary-expression"},
    {.extension = Extension::ClangDatasizeof, .nonterminal = "unary-expression", .alternative = "__datasizeof ( type-id )"},

    /* ---- GCC manual 6.47, Using Assembly Language with C ---- */

    /* "::" counts as two ":" (an empty section).  An operand is
       [ symbolic-name ] constraint ( expression ); the clobbers are string
       literals, the labels of asm goto identifiers */
    {.extension = Extension::GnuAsmStatements, .nonterminal = "statement", .alternative = "gnu-asm-statement"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-statement", .alternative = "asm gnu-asm-qualifier-seq_opt ( string-literal ) ;"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-statement", .alternative = "asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt ) ;"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-statement", .alternative = "asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt ) ;"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-statement", .alternative = "asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt : gnu-asm-clobber-list_opt ) ;"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-statement", .alternative = "asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt : gnu-asm-clobber-list_opt : gnu-asm-label-list_opt ) ;"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-qualifier-seq", .alternative = "gnu-asm-qualifier-seq_opt gnu-asm-qualifier"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-qualifier", .alternative = "volatile"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-qualifier", .alternative = "inline"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-qualifier", .alternative = "goto"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-operand-list", .alternative = "gnu-asm-operand"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-operand-list", .alternative = "gnu-asm-operand-list , gnu-asm-operand"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-operand", .alternative = "string-literal ( expression )"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-operand", .alternative = "[ identifier ] string-literal ( expression )"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-clobber-list", .alternative = "string-literal"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-clobber-list", .alternative = "gnu-asm-clobber-list , string-literal"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-label-list", .alternative = "identifier"},
    {.extension = Extension::GnuAsmStatements, .nonterminal = "gnu-asm-label-list", .alternative = "gnu-asm-label-list , identifier"},

    /* ---- GCC manual 6.12, Complex Numbers ---- */

    {.extension = Extension::GnuComplex, .nonterminal = "simple-type-specifier", .alternative = "_Complex"},
    {.extension = Extension::GnuComplex, .nonterminal = "unary-expression", .alternative = "__real__ cast-expression"},
    {.extension = Extension::GnuComplex, .nonterminal = "unary-expression", .alternative = "__imag__ cast-expression"},

    /* ---- GCC manual 6.3, Labels as Values ---- */

    {.extension = Extension::GnuLabelsAsValues, .nonterminal = "unary-expression", .alternative = "gnu-label-address"},
    {.extension = Extension::GnuLabelsAsValues, .nonterminal = "gnu-label-address", .alternative = "&& identifier"},
    {.extension = Extension::GnuLabelsAsValues, .nonterminal = "jump-statement", .alternative = "gnu-computed-goto"},
    {.extension = Extension::GnuLabelsAsValues, .nonterminal = "gnu-computed-goto", .alternative = "goto * expression ;"},

    /* ---- GCC manual 6.4, Locally Declared Labels ---- */

    {.extension = Extension::GnuLocalLabels, .nonterminal = "statement", .alternative = "gnu-local-label-declaration"},
    {.extension = Extension::GnuLocalLabels, .nonterminal = "gnu-local-label-declaration", .alternative = "__label__ gnu-local-label-list ;"},
    {.extension = Extension::GnuLocalLabels, .nonterminal = "gnu-local-label-list", .alternative = "identifier"},
    {.extension = Extension::GnuLocalLabels, .nonterminal = "gnu-local-label-list", .alternative = "gnu-local-label-list , identifier"},

    /* ---- GCC manual 6.8, Conditionals with Omitted Operands ---- */

    {.extension = Extension::GnuConditionalOmitted, .nonterminal = "conditional-expression", .alternative = "logical-or-expression ? : assignment-expression"},

    /* ---- GCC manual 6.29, Designated Initializers ---- */

    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "braced-init-list", .alternative = "{ gnu-initializer-list ,_opt }"},
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "gnu-initializer-list", .alternative = "gnu-designation_opt initializer-clause"},
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "gnu-initializer-list", .alternative = "gnu-initializer-list , gnu-designation_opt initializer-clause"},
    /* (the second only before a braced-init-list, as C++20's .a{1}) */
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "gnu-designation", .alternative = "gnu-designator-list ="},
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "gnu-designation", .alternative = "gnu-designator-list"},
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "gnu-designation", .alternative = "identifier :"},
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "gnu-designator-list", .alternative = "designator"},
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "gnu-designator-list", .alternative = "gnu-designator-list designator"},
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "designator", .alternative = "[ constant-expression ]"},
    {.extension = Extension::GnuDesignatedInitializers, .nonterminal = "designator", .alternative = "[ constant-expression ... constant-expression ]"},

    /* ---- GCC manual 6.30, Compound Literals ---- */

    {.extension = Extension::GnuCompoundLiterals, .nonterminal = "postfix-expression", .alternative = "gnu-compound-literal"},
    {.extension = Extension::GnuCompoundLiterals, .nonterminal = "gnu-compound-literal", .alternative = "( type-id ) braced-init-list"},

    /* ---- GCC manual 6.53, Support for offsetof ---- */

    {.extension = Extension::GnuOffsetof, .nonterminal = "primary-expression", .alternative = "gnu-offsetof-expression"},
    {.extension = Extension::GnuOffsetof, .nonterminal = "gnu-offsetof-expression", .alternative = "__builtin_offsetof ( type-id , gnu-offsetof-member-designator )"},
    {.extension = Extension::GnuOffsetof, .nonterminal = "gnu-offsetof-member-designator", .alternative = "identifier"},
    {.extension = Extension::GnuOffsetof, .nonterminal = "gnu-offsetof-member-designator", .alternative = "gnu-offsetof-member-designator . identifier"},
    {.extension = Extension::GnuOffsetof, .nonterminal = "gnu-offsetof-member-designator", .alternative = "gnu-offsetof-member-designator [ expression ]"},

    /* ---- GCC manual, Variable Arguments: __builtin_va_arg ---- */

    {.extension = Extension::GnuVaArg, .nonterminal = "primary-expression", .alternative = "gnu-va-arg-expression"},
    {.extension = Extension::GnuVaArg, .nonterminal = "gnu-va-arg-expression", .alternative = "__builtin_va_arg ( assignment-expression , type-id )"},

    /* ---- GCC manual 6.1, Statements and Declarations in Expressions ---- */

    {.extension = Extension::GnuStatementExpressions, .nonterminal = "primary-expression", .alternative = "( compound-statement )"},

    /* ---- clang Language Extensions, __builtin_bit_cast ---- */

    {.extension = Extension::ClangBitCast, .nonterminal = "primary-expression", .alternative = "clang-bit-cast-expression"},
    {.extension = Extension::ClangBitCast, .nonterminal = "clang-bit-cast-expression", .alternative = "__builtin_bit_cast ( type-id , assignment-expression )"},

    /* ---- clang Language Extensions, __builtin_convertvector ---- */

    {.extension = Extension::ClangConvertvector, .nonterminal = "primary-expression", .alternative = "clang-convertvector-expression"},
    {.extension = Extension::ClangConvertvector, .nonterminal = "clang-convertvector-expression", .alternative = "__builtin_convertvector ( assignment-expression , type-id )"},

    /* ---- clang Language Extensions, C11 generic selections ---- */

    {.extension = Extension::ClangGenericSelection, .nonterminal = "primary-expression", .alternative = "clang-generic-selection"},
    /* clang: auto [] = e; */
    {.extension = Extension::ClangEmptyStructuredBinding, .nonterminal = "simple-declaration", .alternative = "attribute-specifier-seq_opt decl-specifier-seq ref-qualifier_opt [ ] initializer ;"},
    /* P1061R10 [dcl.pre] sb-identifier */
    {.extension = Extension::ClangStructuredBindingPacks, .nonterminal = "identifier-list", .alternative = "... identifier"},
    {.extension = Extension::ClangStructuredBindingPacks, .nonterminal = "identifier-list", .alternative = "identifier-list , ... identifier"},
    /* P0609R3 [dcl.pre] attributed-identifier */
    {.extension = Extension::ClangStructuredBindingAttributes, .nonterminal = "identifier-list", .alternative = "identifier attribute-specifier-seq"},
    {.extension = Extension::ClangStructuredBindingAttributes, .nonterminal = "identifier-list", .alternative = "identifier-list , identifier attribute-specifier-seq"},
    /* N4775 [stmt.ranged] */
    {.extension = Extension::ClangForCoAwait, .nonterminal = "iteration-statement", .alternative = "for co_await ( init-statement_opt for-range-declaration : for-range-initializer ) statement"},
    {.extension = Extension::ClangGenericSelection, .nonterminal = "clang-generic-selection", .alternative = "_Generic ( assignment-expression , clang-generic-association-list )"},
    {.extension = Extension::ClangGenericSelection, .nonterminal = "clang-generic-selection", .alternative = "_Generic ( type-id , clang-generic-association-list )"},
    {.extension = Extension::ClangGenericSelection, .nonterminal = "clang-generic-association-list", .alternative = "clang-generic-association"},
    {.extension = Extension::ClangGenericSelection, .nonterminal = "clang-generic-association-list", .alternative = "clang-generic-association-list , clang-generic-association"},
    {.extension = Extension::ClangGenericSelection, .nonterminal = "clang-generic-association", .alternative = "type-id : assignment-expression"},
    {.extension = Extension::ClangGenericSelection, .nonterminal = "clang-generic-association", .alternative = "default : assignment-expression"},

    /* ---- clang's -Wanonymous-pack-parens: T (&...)[3] ---- */

    {.extension = Extension::ClangUnnamedParenthesizedPack, .nonterminal = "ptr-abstract-declarator", .alternative = "ptr-operator ..."},

    /* ---- clang Language Extensions, C11 _Atomic in C++ ---- */

    {.extension = Extension::ClangAtomic, .nonterminal = "simple-type-specifier", .alternative = "clang-atomic-type-specifier"},
    {.extension = Extension::ClangAtomic, .nonterminal = "clang-atomic-type-specifier", .alternative = "_Atomic ( type-id )"},
    {.extension = Extension::ClangAtomic, .nonterminal = "decl-specifier", .alternative = "_Atomic"},
    {.extension = Extension::ClangAtomic, .nonterminal = "cv-qualifier", .alternative = "_Atomic"},

    /* ---- clang Language Extensions, C11 _Thread_local in C++ ---- */

    {.extension = Extension::ClangC11ThreadLocal, .nonterminal = "storage-class-specifier", .alternative = "_Thread_local"},
    {.extension = Extension::ClangC11Noreturn, .nonterminal = "function-specifier", .alternative = "_Noreturn"},
    {.extension = Extension::GnuThreadLocal, .nonterminal = "storage-class-specifier", .alternative = "__thread"},

    /* ---- clang Language Extensions, _BitInt in C++ ---- */

    {.extension = Extension::ClangUsingDeclaratorAttributes, .nonterminal = "using-declaration", .alternative = "using using-declarator-list attribute-specifier-seq ;"},
    {.extension = Extension::ClangUsingDeclaratorAttributes, .nonterminal = "using-declaration", .alternative = "attribute-specifier-seq using using-declarator-list ;"},
    {.extension = Extension::ClangUsingDeclaratorAttributes, .nonterminal = "using-declarator-list", .alternative = "using-declarator-list attribute-specifier-seq"},
    {.extension = Extension::ClangAccessDeclarations, .nonterminal = "using-declaration", .alternative = "using-declarator ;"},
    {.extension = Extension::ClangDeductionGuideAttributes, .nonterminal = "deduction-guide", .alternative = "attribute-specifier-seq explicit-specifier_opt template-name ( parameter-declaration-clause ) -> simple-template-id ;"},
    {.extension = Extension::ClangBlocks, .nonterminal = "ptr-operator", .alternative = "^ attribute-specifier-seq_opt cv-qualifier-seq_opt"},
    {.extension = Extension::ClangBlocks, .nonterminal = "primary-expression", .alternative = "clang-block-literal"},
    {.extension = Extension::ClangBlocks, .nonterminal = "clang-block-literal", .alternative = "^ attribute-specifier-seq_opt lambda-declarator_opt compound-statement"},
    {.extension = Extension::ClangBitInt, .nonterminal = "simple-type-specifier", .alternative = "clang-bit-int-type-specifier"},
    {.extension = Extension::ClangBitInt, .nonterminal = "clang-bit-int-type-specifier", .alternative = "_BitInt ( constant-expression )"},

    /* ---- C++26's pack indexing (P2662R3) in every mode, as clang ---- */

    {.extension = Extension::ClangPackIndexing, .nonterminal = "simple-type-specifier", .alternative = "clang-pack-index-specifier"},
    {.extension = Extension::ClangPackIndexing, .nonterminal = "clang-pack-index-specifier", .alternative = "identifier ... [ constant-expression ]"},
    {.extension = Extension::ClangPackIndexing, .nonterminal = "primary-expression", .alternative = "clang-pack-index-expression"},
    {.extension = Extension::ClangPackIndexing, .nonterminal = "clang-pack-index-expression", .alternative = "identifier ... [ constant-expression ]"},

    /* ---- clang Language Extensions, Source location builtins ---- */

    {.extension = Extension::ClangSourceLocation, .nonterminal = "primary-expression", .alternative = "clang-source-location-expression"},
    {.extension = Extension::ClangSourceLocation, .nonterminal = "clang-source-location-expression", .alternative = "__builtin_source_location ( )"},
    {.extension = Extension::ClangSourceLocation, .nonterminal = "clang-source-location-expression", .alternative = "__builtin_FILE ( )"},
    {.extension = Extension::ClangSourceLocation, .nonterminal = "clang-source-location-expression", .alternative = "__builtin_FILE_NAME ( )"},
    {.extension = Extension::ClangSourceLocation, .nonterminal = "clang-source-location-expression", .alternative = "__builtin_FUNCTION ( )"},
    {.extension = Extension::ClangSourceLocation, .nonterminal = "clang-source-location-expression", .alternative = "__builtin_FUNCSIG ( )"},
    {.extension = Extension::ClangSourceLocation, .nonterminal = "clang-source-location-expression", .alternative = "__builtin_LINE ( )"},
    {.extension = Extension::ClangSourceLocation, .nonterminal = "clang-source-location-expression", .alternative = "__builtin_COLUMN ( )"},

    /* ---- [dcl.fct.def.general]/8 predefined names ---- */

    {.extension = Extension::ClangPredefinedNames, .nonterminal = "primary-expression", .alternative = "__func__"},
    {.extension = Extension::ClangPredefinedNames, .nonterminal = "primary-expression", .alternative = "__FUNCTION__"},
    {.extension = Extension::ClangPredefinedNames, .nonterminal = "primary-expression", .alternative = "__PRETTY_FUNCTION__"},
    {.extension = Extension::ClangPredefinedNames, .nonterminal = "primary-expression", .alternative = "__FUNCSIG__"},

    /* ---- clang Language Extensions, Type Trait Primitives ---- */

    {.extension = Extension::ClangTypeTraits, .nonterminal = "primary-expression", .alternative = "clang-type-trait-expression"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-trait-expression", .alternative = "clang-type-trait ( clang-type-trait-argument-list )"},
    /* __is_lvalue_expr and __is_rvalue_expr: an expression, commas too */
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-trait-expression", .alternative = "clang-type-trait ( expression )"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-trait-argument-list", .alternative = "clang-type-trait-argument"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-trait-argument-list", .alternative = "clang-type-trait-argument-list , clang-type-trait-argument"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-trait-argument", .alternative = "type-id ..._opt"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-trait-argument", .alternative = "assignment-expression ..._opt"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "simple-type-specifier", .alternative = "clang-type-transformation"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-transformation", .alternative = "clang-type-transformation-keyword ( type-id )"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-trait", .terminals = "extension-keywords.h: the rows of ExtensionKeyword::TypeTrait"},
    {.extension = Extension::ClangTypeTraits, .nonterminal = "clang-type-transformation-keyword", .terminals = "extension-keywords.h: the rows of ExtensionKeyword::TypeTransformation"},

    /* ---- C++26's = delete ( string-literal ) (P2573R2) before C++26 ---- */

    {.extension = Extension::ClangDeletedFunctionMessage, .nonterminal = "function-body", .alternative = "= delete ( string-literal ) ;"},
    /* C++23's [[assume]] (P1774R8): its argument is an expression, not a
       balanced-token-seq */
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "attribute-argument-clause", .alternative = "( conditional-expression )"},
    /* CWG2621: a using-enum-declaration names an enumeration through an alias
       template's specialization */
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "elaborated-enum-specifier", .alternative = "enum nested-name-specifier_opt simple-template-id"},
    /* CWG2363: after an error */
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "elaborated-enum-specifier", .alternative = "enum-key nested-name-specifier_opt identifier"},
    /* CWG2428: attributes of a concept */
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "concept-definition", .alternative = "concept concept-name attribute-specifier-seq = constraint-expression ;"},
    /* CWG2707: a deduction guide's constraint */
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "deduction-guide", .alternative = "attribute-specifier-seq_opt explicit-specifier_opt template-name ( parameter-declaration-clause ) -> simple-template-id requires-clause ;"},
    /* C++26's friend-type-declaration (P2893R3); `friend` is the first's */
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "member-declaration", .alternative = "clang-friend-type-declaration"},
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "clang-friend-type-declaration", .alternative = "clang-friend-type-specifier-list ;"},
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "clang-friend-type-specifier-list", .alternative = "decl-specifier-seq ..._opt"},
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "clang-friend-type-specifier-list", .alternative = "clang-friend-type-specifier-list , decl-specifier-seq ..._opt"},
    /* CWG2450 */
    {.extension = Extension::ClangLaterEditionFeatures, .nonterminal = "template-argument", .alternative = "braced-init-list"},
});
// clang-format on

/* whether every row has its alternative or says where its terminals are
   listed, and not both */
consteval bool extension_productions_have_one_form()
{
    for (const ExtensionProduction &row : extension_productions)
        if ((row.alternative[0] != 0) == (row.terminals[0] != 0))
            return false;
    return true;
}
static_assert(extension_productions_have_one_form(),
              "a row of extension_productions has .alternative or .terminals");

} // namespace cplusplus
