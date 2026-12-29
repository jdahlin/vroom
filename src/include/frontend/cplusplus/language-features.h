/*
 * language-features.h: [diff]: the changes between editions that the front
 * end asks about, each with the edition that brought it, the edition that
 * removed it (never: none), and where it is recorded: Annex C ([diff]) when
 * it changed the meaning of an earlier edition's program, else the paper
 * that added it.
 */
#pragma once

#include <array>
#include <cstdint>

#include "frontend/cplusplus/enum-array.h"

namespace cplusplus
{

/* [intro.scope]/1: "This document specifies requirements for implementations
   of the C++ programming language."  The editions, by year of publication. */
enum class StandardEdition : uint16_t {
    Cplusplus98 = 1998,
    Cplusplus11 = 2011,
    Cplusplus14 = 2014,
    Cplusplus17 = 2017,
    Cplusplus20 = 2020,
    Cplusplus23 = 2023,
    Cplusplus26 = 2026,
    Never = 0xFFFF,
};

enum class LanguageFeature : uint8_t {
    UnicodeAndRawStringLiterals,
    UserDefinedLiterals,
    Cplusplus11Keywords,
    LessColonColonIsLess,
    DestructorsWithImplicitExceptionSpecification,
    UniversalCharacterNamesForBasicCharactersInLiterals,
    AggregatesWithDefaultMemberInitializers,
    DigitSeparators,
    BinaryLiterals,
    LibraryUdSuffixes,
    Trigraphs,
    HexadecimalFloatingPointLiterals,
    Utf8CharacterLiterals,
    Cplusplus20Keywords,
    ThreeWayComparisonOperator,
    Char8TType,
    ChronoUdSuffixes,
    SizeTSuffix,
    NamedUniversalCharacterNames,
    DelimitedEscapeSequences,
    SimplerImplicitMove,
    RawStringDelimiterDollarAtGrave,
    DeletedFunctionMessage,
    DeleteOfIncompleteTypeIllFormed,
    AutoTypeSpecifier,
    ReturnTypeDeduction,
    RvalueReferences,
    GeneralizedConstantExpressions,
    ListInitialization,
    AggregatesWithoutUserDeclaredConstructors,
    DesignatedInitializers,
    ParenthesizedAggregateInitialization,
    InlineVariables,
    StructuredBindings,
    AggregatesWithBases,
    ConditionalExplicit,
    DefaultMemberInitializers,
    OverrideControl,
    BitFieldDefaultMemberInitializers,
    LambdaExpressions,
    InitCaptures,
    ConstexprLambdas,
    StarThisCapture,
    UnevaluatedLambdas,
    RegisterStorageClass,
    DynamicExceptionSpecifications,
    ExceptionSpecificationInType,
    FunctionNamesBeforeLess,
    RangeBasedFor,
    SelectionInitStatement,
    ConstexprIf,
    RelaxedConstexpr,
    ConstexprWithoutConstantResult,
    ConstexprDestructors,
    NonLiteralConstexprVariables,
    UnknownReferencesInConstantExpressions,
    RangeForInitStatement,
    RangeForTemporaries,
    LabelsAnywhere,
    BoolIncrement,
    ModularLeftShift,
    DecayCopy,
    ExplicitObjectParameters,
    MultidimensionalSubscript,
    SizedDeallocation,
    AlignedAllocation,
    LongLong,
    VariadicMacros,
    Modules,
    VaOpt,
    VariadicArgumentsMayBeOmitted,
    WarningDirective,
    ElifdefDirectives,
    RightAngleBrackets,
    ImplicitlyDeletedCopies,
    ConstexprSpecifier,
    VariadicTemplates,
    AliasTemplates,
    ExternTemplates,
    VariableTemplates,
    FoldExpressions,
    TemplateAutoParameters,
    TypenameTemplateTemplateParameters,
    DeductionGuides,
    GuaranteedCopyElision,
    Concepts,
    AbbreviatedFunctionTemplates,
    LambdaTemplateParameters,
    ImplicitTypename,
    DefaultConstructibleLambdas,
    InitCapturePacks,
    ConstexprPlacementNew,
    ConstantCastFromVoidPointer,
    StaticCallOperator,
    PackIndexing,
    ReturnedTemporaryIllFormed,
    VariadicFriends,
    PlaceholderVariables,
    StructuredBindingPacks,
    StructuredBindingAttributes,
    Count
};

struct LanguageFeatureDescription {
    LanguageFeature feature;
    const char *name;
    StandardEdition since;
    StandardEdition until; /* never: still in the language */
    const char *reference;
};

// clang-format off
inline constexpr auto language_features = std::to_array<LanguageFeatureDescription>({
    /* C++11 */
    {.feature = LanguageFeature::UnicodeAndRawStringLiterals, .name = "unicode_and_raw_string_literals", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[diff.cpp03.lex]/1: New kinds of string-literals"},
    {.feature = LanguageFeature::UserDefinedLiterals, .name = "user_defined_literals", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[diff.cpp03.lex]/2: User-defined literal string support"},
    {.feature = LanguageFeature::Cplusplus11Keywords, .name = "cplusplus_11_keywords", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[diff.cpp03.lex]/3: New keywords"},
    {.feature = LanguageFeature::LessColonColonIsLess, .name = "less_colon_colon_is_less", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[lex.pptoken]/3.2: <:: not followed by : or > is < ::, new in C++11"},
    {.feature = LanguageFeature::DestructorsWithImplicitExceptionSpecification, .name = "destructors_with_implicit_exception_specification", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[diff.cpp03.class]/2: User-declared destructors have an implicit exception specification"},
    {.feature = LanguageFeature::UniversalCharacterNamesForBasicCharactersInLiterals, .name = "universal_character_names_for_basic_characters_in_literals", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[lex.charset]/2: allowed inside literals; C++03 forbade them everywhere"},
    /* C++14 */
    {.feature = LanguageFeature::AggregatesWithDefaultMemberInitializers, .name = "aggregates_with_default_member_initializers", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "[diff.cpp11.dcl.dcl]/2: classes with default member initializers can be aggregates"},
    {.feature = LanguageFeature::DigitSeparators, .name = "digit_separators", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "[diff.cpp11.lex]/1: pp-number can contain one or more single quotes"},
    {.feature = LanguageFeature::BinaryLiterals, .name = "binary_literals", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "N3472: binary-literal"},
    {.feature = LanguageFeature::LibraryUdSuffixes, .name = "library_ud_suffixes", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "N3642, N3660: the library's s, h, min, ms, us, ns, i, il, if"},
    /* C++17 */
    {.feature = LanguageFeature::Trigraphs, .name = "trigraphs", .since = StandardEdition::Cplusplus98, .until = StandardEdition::Cplusplus17, .reference = "[diff.cpp14.lex]/1: Removal of trigraph support as a required feature"},
    {.feature = LanguageFeature::HexadecimalFloatingPointLiterals, .name = "hexadecimal_floating_point_literals", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "[diff.cpp14.lex]/2: pp-number can contain p sign and P sign"},
    {.feature = LanguageFeature::Utf8CharacterLiterals, .name = "utf8_character_literals", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "N4267: u8 character-literal"},
    /* C++20 */
    {.feature = LanguageFeature::Cplusplus20Keywords, .name = "cplusplus_20_keywords", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "[diff.cpp17.lex]/3: New keywords"},
    {.feature = LanguageFeature::ThreeWayComparisonOperator, .name = "three_way_comparison_operator", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "[diff.cpp17.lex]/4: New operator <=>"},
    {.feature = LanguageFeature::Char8TType, .name = "char8_t_type", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "[diff.cpp17.lex]/5: Type of UTF-8 string and character literals"},
    {.feature = LanguageFeature::ChronoUdSuffixes, .name = "chrono_ud_suffixes", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0355R7: the library's d and y"},
    /* C++23 */
    {.feature = LanguageFeature::SizeTSuffix, .name = "size_t_suffix", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P0330R8: literal suffix for size_t"},
    {.feature = LanguageFeature::NamedUniversalCharacterNames, .name = "named_universal_character_names", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2071R2: named universal character escapes"},
    {.feature = LanguageFeature::DelimitedEscapeSequences, .name = "delimited_escape_sequences", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2290R3: delimited escape sequences"},
    {.feature = LanguageFeature::SimplerImplicitMove, .name = "simpler_implicit_move", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2266R3: a returned implicitly movable entity is an xvalue"},
    /* C++26 */
    {.feature = LanguageFeature::RawStringDelimiterDollarAtGrave, .name = "raw_string_delimiter_dollar_at_grave", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P2558R2: $ @ ` in the basic character set"},
    {.feature = LanguageFeature::DeletedFunctionMessage, .name = "deleted_function_message", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P2573R2: = delete(\"should have a reason\")"},
    {.feature = LanguageFeature::DeleteOfIncompleteTypeIllFormed, .name = "delete_of_incomplete_type_ill_formed", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P3144R2: deleting a pointer to an incomplete type (void too) is ill-formed"},
    /* [dcl.spec] */
    {.feature = LanguageFeature::AutoTypeSpecifier, .name = "auto_type_specifier", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[diff.cpp03.dcl.dcl]/1: Remove auto as a storage class specifier"},
    {.feature = LanguageFeature::ReturnTypeDeduction, .name = "return_type_deduction", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "N3638: a function's return type deduced; decltype(auto)"},
    /* [dcl.decl] */
    {.feature = LanguageFeature::RvalueReferences, .name = "rvalue_references", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2118: the ptr-operator &&"},
    {.feature = LanguageFeature::GeneralizedConstantExpressions, .name = "generalized_constant_expressions", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2235: a reference bound to a static object is usable in constant expressions"},
    /* [dcl.init] */
    {.feature = LanguageFeature::ListInitialization, .name = "list_initialization", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2672: a braced-init-list outside = { }"},
    {.feature = LanguageFeature::AggregatesWithoutUserDeclaredConstructors, .name = "aggregates_without_user_declared_constructors", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "[diff.cpp17.dcl.dcl]/3: a class with user-declared constructors is never an aggregate"},
    {.feature = LanguageFeature::DesignatedInitializers, .name = "designated_initializers", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0329R4: designated-initializer-list"},
    {.feature = LanguageFeature::ParenthesizedAggregateInitialization, .name = "parenthesized_aggregate_initialization", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0960R3: an aggregate (an array too) initialized from a parenthesized expression-list"},
    /* [dcl.struct.bind], [dcl.fct.spec] */
    {.feature = LanguageFeature::InlineVariables, .name = "inline_variables", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0386R2: inline variables, a constexpr static data member one"},
    {.feature = LanguageFeature::StructuredBindings, .name = "structured_bindings", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0217R3: structured bindings"},
    {.feature = LanguageFeature::AggregatesWithBases, .name = "aggregates_with_bases", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "[diff.cpp14.dcl.dcl]/4: an aggregate may have base classes"},
    {.feature = LanguageFeature::ConditionalExplicit, .name = "conditional_explicit", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0892R2: explicit ( constant-expression )"},
    /* [class] */
    {.feature = LanguageFeature::DefaultMemberInitializers, .name = "default_member_initializers", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2756: a brace-or-equal-initializer of a non-static data member"},
    {.feature = LanguageFeature::OverrideControl, .name = "override_control", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N3272: the virt-specifiers override and final, class-virt-specifier final"},
    {.feature = LanguageFeature::BitFieldDefaultMemberInitializers, .name = "bit_field_default_member_initializers", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0683R1: a default member initializer of a bit-field"},
    /* [expr.prim.lambda] */
    {.feature = LanguageFeature::LambdaExpressions, .name = "lambda_expressions", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2927: lambda-expression"},
    {.feature = LanguageFeature::InitCaptures, .name = "init_captures", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "N3648: init-capture"},
    {.feature = LanguageFeature::ConstexprLambdas, .name = "constexpr_lambdas", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0170R1: constexpr in a lambda-declarator"},
    {.feature = LanguageFeature::StarThisCapture, .name = "star_this_capture", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0018R3: the simple-capture * this"},
    {.feature = LanguageFeature::UnevaluatedLambdas, .name = "unevaluated_lambdas", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0315R4: a lambda-expression in an unevaluated operand"},
    /* [dcl.stc] */
    {.feature = LanguageFeature::RegisterStorageClass, .name = "register_storage_class", .since = StandardEdition::Cplusplus98, .until = StandardEdition::Cplusplus17, .reference = "[diff.cpp14.dcl.dcl]/1: Removal of register storage-class-specifier"},
    /* [except.spec] */
    {.feature = LanguageFeature::DynamicExceptionSpecifications, .name = "dynamic_exception_specifications", .since = StandardEdition::Cplusplus98, .until = StandardEdition::Cplusplus17, .reference = "[diff.cpp14.except]/1: Remove dynamic exception specifications"},
    {.feature = LanguageFeature::ExceptionSpecificationInType, .name = "exception_specification_in_type", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0012R1: exception specifications part of the type system"},
    /* [temp.names] */
    {.feature = LanguageFeature::FunctionNamesBeforeLess, .name = "function_names_before_less", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0846R0: an unqualified-id that names functions before < is a template-name"},
    /* [stmt] */
    {.feature = LanguageFeature::RangeBasedFor, .name = "range_based_for", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2930: the range-based for statement"},
    {.feature = LanguageFeature::SelectionInitStatement, .name = "selection_init_statement", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0305R1: an init-statement in if and switch"},
    {.feature = LanguageFeature::ConstexprIf, .name = "constexpr_if", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0292R2: if constexpr"},
    {.feature = LanguageFeature::RelaxedConstexpr, .name = "relaxed_constexpr", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "N3652: a constexpr function's body may have loops, expression statements and a void return type"},
    {.feature = LanguageFeature::ConstexprWithoutConstantResult, .name = "constexpr_without_constant_result", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2448R2: a constexpr function need not be able to produce a constant expression"},
    {.feature = LanguageFeature::ConstexprDestructors, .name = "constexpr_destructors", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0784R7: a destructor may be constexpr"},
    {.feature = LanguageFeature::NonLiteralConstexprVariables, .name = "non_literal_constexpr_variables", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2242R3: a constexpr function may define a variable of non-literal type"},
    {.feature = LanguageFeature::UnknownReferencesInConstantExpressions, .name = "unknown_references_in_constant_expressions", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2280R4: a reference whose referent is unknown may be named in a constant expression"},
    {.feature = LanguageFeature::RangeForInitStatement, .name = "range_for_init_statement", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0614R1: an init-statement in the range-based for statement"},
    {.feature = LanguageFeature::RangeForTemporaries, .name = "range_for_temporaries", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2718R0: the temporaries of a for-range-initializer live as long as the loop"},
    {.feature = LanguageFeature::LabelsAnywhere, .name = "labels_anywhere", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2324R2: a label at the end of a compound-statement"},
    /* [expr] */
    {.feature = LanguageFeature::BoolIncrement, .name = "bool_increment", .since = StandardEdition::Cplusplus98, .until = StandardEdition::Cplusplus17, .reference = "[diff.cpp14.expr]/1: Remove increment operator with bool operand"},
    {.feature = LanguageFeature::ModularLeftShift, .name = "modular_left_shift", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P1236R1: signed integers are two's complement; E1 << E2 is E1 x 2^E2 modulo 2^N"},
    {.feature = LanguageFeature::DecayCopy, .name = "decay_copy", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P0849R8: auto(x) and auto{x}"},
    {.feature = LanguageFeature::ExplicitObjectParameters, .name = "explicit_object_parameters", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P0847R7: a member function's explicit object parameter, this T self"},
    {.feature = LanguageFeature::MultidimensionalSubscript, .name = "multidimensional_subscript", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2128R6: postfix-expression [ expression-list_opt ]"},
    {.feature = LanguageFeature::SizedDeallocation, .name = "sized_deallocation", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "N3778: operator delete(void*, std::size_t) ([basic.stc.dynamic]/2)"},
    {.feature = LanguageFeature::AlignedAllocation, .name = "aligned_allocation", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0035R4: operator new(std::size_t, std::align_val_t) for new-extended alignment ([expr.new]/19)"},
    /* [cpp] */
    {.feature = LanguageFeature::LongLong, .name = "long_long", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N1811: long long, in #if too ([cpp.cond]/12)"},
    {.feature = LanguageFeature::VariadicMacros, .name = "variadic_macros", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N1653: C99's preprocessor: variadic macros, empty macro arguments"},
    {.feature = LanguageFeature::Modules, .name = "modules", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "[diff.cpp17.lex]/1: New identifiers with special meaning (module, import)"},
    {.feature = LanguageFeature::VaOpt, .name = "va_opt", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0306R4, P1042R1: __VA_OPT__ ([cpp.subst])"},
    {.feature = LanguageFeature::VariadicArgumentsMayBeOmitted, .name = "variadic_arguments_may_be_omitted", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "[cpp.replace]/5: at least as many arguments as parameters excluding the ... (P1042R1)"},
    {.feature = LanguageFeature::WarningDirective, .name = "warning_directive", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2437R1: #warning ([cpp.error])"},
    {.feature = LanguageFeature::ElifdefDirectives, .name = "elifdef_directives", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P2334R1: #elifdef and #elifndef ([cpp.cond])"},
    /* templates (P7 of doc/PLAN-cxx-parse.md) */
    {.feature = LanguageFeature::RightAngleBrackets, .name = "right_angle_brackets", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[diff.cpp03.temp]/1: >> ends two template-argument-lists (N1757)"},
    {.feature = LanguageFeature::ImplicitlyDeletedCopies, .name = "implicitly_deleted_copies", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "[class.copy.ctor]/6: a move member deletes the implicit copy members (N3053)"},
    {.feature = LanguageFeature::ConstexprSpecifier, .name = "constexpr_specifier", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2235: constexpr functions and constructors, implicit ones too"},
    {.feature = LanguageFeature::VariadicTemplates, .name = "variadic_templates", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2242: parameter packs and pack expansions"},
    {.feature = LanguageFeature::AliasTemplates, .name = "alias_templates", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N2258: alias templates"},
    {.feature = LanguageFeature::ExternTemplates, .name = "extern_templates", .since = StandardEdition::Cplusplus11, .until = StandardEdition::Never, .reference = "N1987: extern template"},
    {.feature = LanguageFeature::VariableTemplates, .name = "variable_templates", .since = StandardEdition::Cplusplus14, .until = StandardEdition::Never, .reference = "N3651: variable templates"},
    {.feature = LanguageFeature::FoldExpressions, .name = "fold_expressions", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "N4295: fold-expression"},
    {.feature = LanguageFeature::TemplateAutoParameters, .name = "template_auto_parameters", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0127R2: a template-parameter of placeholder type"},
    {.feature = LanguageFeature::TypenameTemplateTemplateParameters, .name = "typename_template_template_parameters", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "N4051: typename in a template template parameter"},
    {.feature = LanguageFeature::DeductionGuides, .name = "deduction_guides", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0091R3: deduction-guide"},
    {.feature = LanguageFeature::GuaranteedCopyElision, .name = "guaranteed_copy_elision", .since = StandardEdition::Cplusplus17, .until = StandardEdition::Never, .reference = "P0135R1: a prvalue initializes its result object directly"},
    {.feature = LanguageFeature::Concepts, .name = "concepts", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0734R0: concept-definition, requires-clause, requires-expression"},
    {.feature = LanguageFeature::AbbreviatedFunctionTemplates, .name = "abbreviated_function_templates", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P1141R2: placeholders with a type-constraint, abbreviated function templates"},
    {.feature = LanguageFeature::LambdaTemplateParameters, .name = "lambda_template_parameters", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0428R2: a template-parameter-list after the lambda-introducer"},
    {.feature = LanguageFeature::ImplicitTypename, .name = "implicit_typename", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0634R3: [temp.res]/5, contexts where a qualified-id names a type"},
    {.feature = LanguageFeature::DefaultConstructibleLambdas, .name = "default_constructible_lambdas", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0624R2: a closure type without a lambda-capture has a default constructor and copy assignment operator"},
    {.feature = LanguageFeature::InitCapturePacks, .name = "init_capture_packs", .since = StandardEdition::Cplusplus20, .until = StandardEdition::Never, .reference = "P0780R2: an init-capture pack, ...identifier initializer"},
    {.feature = LanguageFeature::ConstexprPlacementNew, .name = "constexpr_placement_new", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P2747R2: a placement new-expression in a constant expression"},
    {.feature = LanguageFeature::ConstantCastFromVoidPointer, .name = "constant_cast_from_void_pointer", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P2738R1: a cast from cv void* to a pointer to object is allowed in a constant expression"},
    {.feature = LanguageFeature::StaticCallOperator, .name = "static_call_operator", .since = StandardEdition::Cplusplus23, .until = StandardEdition::Never, .reference = "P1169R4, P2589R1: a static operator() or operator[], a static lambda"},
    {.feature = LanguageFeature::PackIndexing, .name = "pack_indexing", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P2662R3: pack-index-expression and pack-index-specifier"},
    {.feature = LanguageFeature::ReturnedTemporaryIllFormed, .name = "returned_temporary_ill_formed", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P2748R5: a returned reference bound to a temporary expression is ill-formed"},
    {.feature = LanguageFeature::VariadicFriends, .name = "variadic_friends", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P2893R3: a friend-type-specifier-list, pack expansions among them"},
    {.feature = LanguageFeature::PlaceholderVariables, .name = "placeholder_variables", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P2169R4: a name-independent declaration, of '_' again"},
    {.feature = LanguageFeature::StructuredBindingPacks, .name = "structured_binding_packs", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P1061R10: a structured binding pack"},
    {.feature = LanguageFeature::StructuredBindingAttributes, .name = "structured_binding_attributes", .since = StandardEdition::Cplusplus26, .until = StandardEdition::Never, .reference = "P0609R3: an attribute-specifier-seq after a structured binding's identifier"},
});
// clang-format on

static_assert(rows_follow_enumerators(language_features,
                                      &LanguageFeatureDescription::feature),
              "language_features has a row per LanguageFeature, in its order");

} // namespace cplusplus
