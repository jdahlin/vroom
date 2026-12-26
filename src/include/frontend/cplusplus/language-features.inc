/*
 * The changes between editions that the front end asks about, each with
 * the edition that brought it, the edition that removed it (never: none), and
 * where it is recorded: Annex C ([diff]) when it changed the meaning of an
 * earlier edition's program, else the paper that added it.
 *
 * LANGUAGE_FEATURE(name, since, until, reference)
 */

/* C++11 */
LANGUAGE_FEATURE(UnicodeAndRawStringLiterals, "unicode_and_raw_string_literals", Cplusplus11, Never,
                 "[diff.cpp03.lex]/1: New kinds of string-literals")
LANGUAGE_FEATURE(UserDefinedLiterals, "user_defined_literals", Cplusplus11, Never,
                 "[diff.cpp03.lex]/2: User-defined literal string support")
LANGUAGE_FEATURE(Cplusplus11Keywords, "cplusplus_11_keywords", Cplusplus11, Never, "[diff.cpp03.lex]/3: New keywords")
LANGUAGE_FEATURE(LessColonColonIsLess, "less_colon_colon_is_less", Cplusplus11, Never,
                 "[lex.pptoken]/3.2: <:: not followed by : or > is < ::, new in C++11")
LANGUAGE_FEATURE(UniversalCharacterNamesForBasicCharactersInLiterals, "universal_character_names_for_basic_characters_in_literals", Cplusplus11, Never,
                 "[lex.charset]/2: allowed inside literals; C++03 forbade them everywhere")
/* C++14 */
LANGUAGE_FEATURE(AggregatesWithDefaultMemberInitializers, "aggregates_with_default_member_initializers", Cplusplus14, Never,
                 "[diff.cpp11.dcl.dcl]/2: classes with default member initializers can "
                 "be aggregates")
LANGUAGE_FEATURE(DigitSeparators, "digit_separators", Cplusplus14, Never,
                 "[diff.cpp11.lex]/1: pp-number can contain one or more single quotes")
LANGUAGE_FEATURE(BinaryLiterals, "binary_literals", Cplusplus14, Never, "N3472: binary-literal")
LANGUAGE_FEATURE(LibraryUdSuffixes, "library_ud_suffixes", Cplusplus14, Never,
                 "N3642, N3660: the library's s, h, min, ms, us, ns, i, il, if")
/* C++17 */
LANGUAGE_FEATURE(Trigraphs, "trigraphs", Cplusplus98, Cplusplus17,
                 "[diff.cpp14.lex]/1: Removal of trigraph support as a required feature")
LANGUAGE_FEATURE(HexadecimalFloatingPointLiterals, "hexadecimal_floating_point_literals", Cplusplus17, Never,
                 "[diff.cpp14.lex]/2: pp-number can contain p sign and P sign")
LANGUAGE_FEATURE(Utf8CharacterLiterals, "utf8_character_literals", Cplusplus17, Never, "N4267: u8 character-literal")
/* C++20 */
LANGUAGE_FEATURE(Cplusplus20Keywords, "cplusplus_20_keywords", Cplusplus20, Never, "[diff.cpp17.lex]/3: New keywords")
LANGUAGE_FEATURE(ThreeWayComparisonOperator, "three_way_comparison_operator", Cplusplus20, Never, "[diff.cpp17.lex]/4: New operator <=>")
LANGUAGE_FEATURE(Char8TType, "char8_t_type", Cplusplus20, Never,
                 "[diff.cpp17.lex]/5: Type of UTF-8 string and character literals")
LANGUAGE_FEATURE(ChronoUdSuffixes, "chrono_ud_suffixes", Cplusplus20, Never, "P0355R7: the library's d and y")
/* C++23 */
LANGUAGE_FEATURE(SizeTSuffix, "size_t_suffix", Cplusplus23, Never, "P0330R8: literal suffix for size_t")
LANGUAGE_FEATURE(NamedUniversalCharacterNames, "named_universal_character_names", Cplusplus23, Never,
                 "P2071R2: named universal character escapes")
LANGUAGE_FEATURE(DelimitedEscapeSequences, "delimited_escape_sequences", Cplusplus23, Never, "P2290R3: delimited escape sequences")
LANGUAGE_FEATURE(SimplerImplicitMove, "simpler_implicit_move", Cplusplus23, Never,
                 "P2266R3: a returned implicitly movable entity is an xvalue")
/* C++26 */
LANGUAGE_FEATURE(RawStringDelimiterDollarAtGrave, "raw_string_delimiter_dollar_at_grave", Cplusplus26, Never,
                 "P2558R2: $ @ ` in the basic character set")
LANGUAGE_FEATURE(DeletedFunctionMessage, "deleted_function_message", Cplusplus26, Never,
                 "P2573R2: = delete(\"should have a reason\")")
LANGUAGE_FEATURE(DeleteOfIncompleteTypeIllFormed, "delete_of_incomplete_type_ill_formed", Cplusplus26, Never,
                 "P3144R2: deleting a pointer to an incomplete type (void too) is ill-formed")
/* [dcl.spec] */
LANGUAGE_FEATURE(AutoTypeSpecifier, "auto_type_specifier", Cplusplus11, Never,
                 "[diff.cpp03.dcl.dcl]/1: Remove auto as a storage class specifier")
LANGUAGE_FEATURE(ReturnTypeDeduction, "return_type_deduction", Cplusplus14, Never,
                 "N3638: a function's return type deduced; decltype(auto)")
/* [dcl.decl] */
LANGUAGE_FEATURE(RvalueReferences, "rvalue_references", Cplusplus11, Never, "N2118: the ptr-operator &&")
LANGUAGE_FEATURE(GeneralizedConstantExpressions, "generalized_constant_expressions", Cplusplus11, Never,
                 "N2235: a reference bound to a static object is usable in constant expressions")
/* [dcl.init] */
LANGUAGE_FEATURE(ListInitialization, "list_initialization", Cplusplus11, Never,
                 "N2672: a braced-init-list outside = { }")
LANGUAGE_FEATURE(AggregatesWithoutUserDeclaredConstructors, "aggregates_without_user_declared_constructors", Cplusplus20, Never,
                 "[diff.cpp17.dcl.dcl]/3: a class with user-declared constructors is "
                 "never an aggregate")
LANGUAGE_FEATURE(DesignatedInitializers, "designated_initializers", Cplusplus20, Never,
                 "P0329R4: designated-initializer-list")
LANGUAGE_FEATURE(ParenthesizedAggregateInitialization, "parenthesized_aggregate_initialization", Cplusplus20, Never,
                 "P0960R3: an aggregate (an array too) initialized from a "
                 "parenthesized expression-list")
/* [dcl.struct.bind], [dcl.fct.spec] */
LANGUAGE_FEATURE(InlineVariables, "inline_variables", Cplusplus17, Never,
                 "P0386R2: inline variables, a constexpr static data member one")
LANGUAGE_FEATURE(StructuredBindings, "structured_bindings", Cplusplus17, Never, "P0217R3: structured bindings")
LANGUAGE_FEATURE(AggregatesWithBases, "aggregates_with_bases", Cplusplus17, Never,
                 "[diff.cpp14.dcl.dcl]/4: an aggregate may have base classes")
LANGUAGE_FEATURE(ConditionalExplicit, "conditional_explicit", Cplusplus20, Never,
                 "P0892R2: explicit ( constant-expression )")
/* [class] */
LANGUAGE_FEATURE(DefaultMemberInitializers, "default_member_initializers", Cplusplus11, Never,
                 "N2756: a brace-or-equal-initializer of a non-static data member")
LANGUAGE_FEATURE(OverrideControl, "override_control", Cplusplus11, Never,
                 "N3272: the virt-specifiers override and final, class-virt-specifier final")
LANGUAGE_FEATURE(BitFieldDefaultMemberInitializers, "bit_field_default_member_initializers", Cplusplus20, Never,
                 "P0683R1: a default member initializer of a bit-field")
/* [expr.prim.lambda] */
LANGUAGE_FEATURE(LambdaExpressions, "lambda_expressions", Cplusplus11, Never, "N2927: lambda-expression")
LANGUAGE_FEATURE(InitCaptures, "init_captures", Cplusplus14, Never, "N3648: init-capture")
LANGUAGE_FEATURE(ConstexprLambdas, "constexpr_lambdas", Cplusplus17, Never, "P0170R1: constexpr in a lambda-declarator")
LANGUAGE_FEATURE(StarThisCapture, "star_this_capture", Cplusplus17, Never, "P0018R3: the simple-capture * this")
LANGUAGE_FEATURE(UnevaluatedLambdas, "unevaluated_lambdas", Cplusplus20, Never,
                 "P0315R4: a lambda-expression in an unevaluated operand")
/* [dcl.stc] */
LANGUAGE_FEATURE(RegisterStorageClass, "register_storage_class", Cplusplus98, Cplusplus17,
                 "[diff.cpp14.dcl.dcl]/1: Removal of register storage-class-specifier")
/* [except.spec] */
LANGUAGE_FEATURE(DynamicExceptionSpecifications, "dynamic_exception_specifications", Cplusplus98, Cplusplus17,
                 "[diff.cpp14.except]/1: Remove dynamic exception specifications")
LANGUAGE_FEATURE(ExceptionSpecificationInType, "exception_specification_in_type", Cplusplus17, Never,
                 "P0012R1: exception specifications part of the type system")
/* [temp.names] */
LANGUAGE_FEATURE(FunctionNamesBeforeLess, "function_names_before_less", Cplusplus20, Never,
                 "P0846R0: an unqualified-id that names functions before < is a template-name")
/* [stmt] */
LANGUAGE_FEATURE(RangeBasedFor, "range_based_for", Cplusplus11, Never, "N2930: the range-based for statement")
LANGUAGE_FEATURE(SelectionInitStatement, "selection_init_statement", Cplusplus17, Never,
                 "P0305R1: an init-statement in if and switch")
LANGUAGE_FEATURE(ConstexprIf, "constexpr_if", Cplusplus17, Never, "P0292R2: if constexpr")
LANGUAGE_FEATURE(RelaxedConstexpr, "relaxed_constexpr", Cplusplus14, Never,
                 "N3652: a constexpr function's body may have loops, expression statements and a void return type")
LANGUAGE_FEATURE(ConstexprWithoutConstantResult, "constexpr_without_constant_result", Cplusplus23, Never,
                 "P2448R2: a constexpr function need not be able to produce a constant expression")
LANGUAGE_FEATURE(ConstexprDestructors, "constexpr_destructors", Cplusplus20, Never,
                 "P0784R7: a destructor may be constexpr")
LANGUAGE_FEATURE(NonLiteralConstexprVariables, "non_literal_constexpr_variables", Cplusplus23, Never,
                 "P2242R3: a constexpr function may define a variable of non-literal type")
LANGUAGE_FEATURE(UnknownReferencesInConstantExpressions, "unknown_references_in_constant_expressions", Cplusplus23, Never,
                 "P2280R4: a reference whose referent is unknown may be named in a constant expression")
LANGUAGE_FEATURE(RangeForInitStatement, "range_for_init_statement", Cplusplus20, Never,
                 "P0614R1: an init-statement in the range-based for statement")
LANGUAGE_FEATURE(RangeForTemporaries, "range_for_temporaries", Cplusplus23, Never,
                 "P2718R0: the temporaries of a for-range-initializer live as long as the loop")
LANGUAGE_FEATURE(LabelsAnywhere, "labels_anywhere", Cplusplus23, Never,
                 "P2324R2: a label at the end of a compound-statement")
/* [expr] */
LANGUAGE_FEATURE(BoolIncrement, "bool_increment", Cplusplus98, Cplusplus17,
                 "[diff.cpp14.expr]/1: Remove increment operator with bool operand")
LANGUAGE_FEATURE(ModularLeftShift, "modular_left_shift", Cplusplus20, Never,
                 "P1236R1: signed integers are two's complement; E1 << E2 is E1 x 2^E2 modulo 2^N")
LANGUAGE_FEATURE(DecayCopy, "decay_copy", Cplusplus23, Never,
                 "P0849R8: auto(x) and auto{x}")
LANGUAGE_FEATURE(ExplicitObjectParameters, "explicit_object_parameters", Cplusplus23, Never,
                 "P0847R7: a member function's explicit object parameter, this T self")
LANGUAGE_FEATURE(MultidimensionalSubscript, "multidimensional_subscript", Cplusplus23, Never,
                 "P2128R6: postfix-expression [ expression-list_opt ]")
LANGUAGE_FEATURE(SizedDeallocation, "sized_deallocation", Cplusplus14, Never,
                 "N3778: operator delete(void*, std::size_t) ([basic.stc.dynamic]/2)")
LANGUAGE_FEATURE(AlignedAllocation, "aligned_allocation", Cplusplus17, Never,
                 "P0035R4: operator new(std::size_t, std::align_val_t) for new-extended alignment ([expr.new]/19)")
/* [cpp] */
LANGUAGE_FEATURE(LongLong, "long_long", Cplusplus11, Never, "N1811: long long, in #if too ([cpp.cond]/12)")
LANGUAGE_FEATURE(VariadicMacros, "variadic_macros", Cplusplus11, Never,
                 "N1653: C99's preprocessor: variadic macros, empty macro arguments")
LANGUAGE_FEATURE(Modules, "modules", Cplusplus20, Never,
                 "[diff.cpp17.lex]/1: New identifiers with special meaning (module, import)")
LANGUAGE_FEATURE(VaOpt, "va_opt", Cplusplus20, Never, "P0306R4, P1042R1: __VA_OPT__ ([cpp.subst])")
LANGUAGE_FEATURE(VariadicArgumentsMayBeOmitted, "variadic_arguments_may_be_omitted", Cplusplus20, Never,
                 "[cpp.replace]/5: at least as many arguments as parameters excluding the ... (P1042R1)")
LANGUAGE_FEATURE(WarningDirective, "warning_directive", Cplusplus23, Never, "P2437R1: #warning ([cpp.error])")
LANGUAGE_FEATURE(ElifdefDirectives, "elifdef_directives", Cplusplus23, Never, "P2334R1: #elifdef and #elifndef ([cpp.cond])")
/* templates (P7 of doc/PLAN-cxx-parse.md) */
LANGUAGE_FEATURE(RightAngleBrackets, "right_angle_brackets", Cplusplus11, Never,
                 "[diff.cpp03.temp]/1: >> ends two template-argument-lists (N1757)")
LANGUAGE_FEATURE(VariadicTemplates, "variadic_templates", Cplusplus11, Never, "N2242: parameter packs and pack expansions")
LANGUAGE_FEATURE(AliasTemplates, "alias_templates", Cplusplus11, Never, "N2258: alias templates")
LANGUAGE_FEATURE(ExternTemplates, "extern_templates", Cplusplus11, Never, "N1987: extern template")
LANGUAGE_FEATURE(VariableTemplates, "variable_templates", Cplusplus14, Never, "N3651: variable templates")
LANGUAGE_FEATURE(FoldExpressions, "fold_expressions", Cplusplus17, Never, "N4295: fold-expression")
LANGUAGE_FEATURE(TemplateAutoParameters, "template_auto_parameters", Cplusplus17, Never,
                 "P0127R2: a template-parameter of placeholder type")
LANGUAGE_FEATURE(TypenameTemplateTemplateParameters, "typename_template_template_parameters", Cplusplus17, Never,
                 "N4051: typename in a template template parameter")
LANGUAGE_FEATURE(DeductionGuides, "deduction_guides", Cplusplus17, Never, "P0091R3: deduction-guide")
LANGUAGE_FEATURE(GuaranteedCopyElision, "guaranteed_copy_elision", Cplusplus17, Never,
                 "P0135R1: a prvalue initializes its result object directly")
LANGUAGE_FEATURE(Concepts, "concepts", Cplusplus20, Never,
                 "P0734R0: concept-definition, requires-clause, requires-expression")
LANGUAGE_FEATURE(AbbreviatedFunctionTemplates, "abbreviated_function_templates", Cplusplus20, Never,
                 "P1141R2: placeholders with a type-constraint, abbreviated function templates")
LANGUAGE_FEATURE(LambdaTemplateParameters, "lambda_template_parameters", Cplusplus20, Never,
                 "P0428R2: a template-parameter-list after the lambda-introducer")
LANGUAGE_FEATURE(ImplicitTypename, "implicit_typename", Cplusplus20, Never,
                 "P0634R3: [temp.res]/5, contexts where a qualified-id names a type")
LANGUAGE_FEATURE(DefaultConstructibleLambdas, "default_constructible_lambdas", Cplusplus20, Never,
                 "P0624R2: a closure type without a lambda-capture has a "
                 "default constructor and copy assignment operator")
LANGUAGE_FEATURE(InitCapturePacks, "init_capture_packs", Cplusplus20, Never,
                 "P0780R2: an init-capture pack, ...identifier initializer")
LANGUAGE_FEATURE(ConstexprPlacementNew, "constexpr_placement_new", Cplusplus26, Never,
                 "P2747R2: a placement new-expression in a constant expression")
LANGUAGE_FEATURE(ConstantCastFromVoidPointer, "constant_cast_from_void_pointer", Cplusplus26, Never,
                 "P2738R1: a cast from cv void* to a pointer to object is allowed in a "
                 "constant expression")
