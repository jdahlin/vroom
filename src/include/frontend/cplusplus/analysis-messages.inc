/*
 * Semantic analysis's diagnostics: our own, not
 * clang's.  [intro.compliance]/2.2 asks for "at least one diagnostic
 * message" for an ill-formed program; each message says the rule that was
 * not met and names its subclause.
 *
 * DIAGNOSTIC(name, class, default mapping, -W group or "", format)
 */
DIAGNOSTIC(SemaViolation, "sema_violation", Error, Error, "", "%0 ([%1])")
/* what overload resolution says of each candidate, after its error */
DIAGNOSTIC(SemaCandidateConversion, "sema_candidate_conversion", Note, None, "",
           "candidate not viable: no conversion from '%0' to '%1' for argument %2")
DIAGNOSTIC(SemaCandidateArity, "sema_candidate_arity", Note, None, "",
           "candidate not viable: takes %0 parameters, got %1")
DIAGNOSTIC(SemaCandidateConstraints, "sema_candidate_constraints", Note, None,
           "", "candidate not viable: constraints not satisfied")
DIAGNOSTIC(SemaCandidate, "sema_candidate", Note, None, "",
           "candidate not viable")
/* [impl.clang] -Wpsabi: the code generator's text (codegen/psabi-warnings.cpp) */
DIAGNOSTIC(SemaPsabi, "sema_psabi", Warning, Warning, "psabi", "%0")
/* [impl.clang] diagnose_if(..., "warning"): the attribute's message */
DIAGNOSTIC(SemaUserWarning, "sema_user_warning", Warning, Warning, "user-defined-warnings", "%0")
/* rules clang does not hold a program to unless asked (-pedantic,
   -pedantic-errors): its extensions, mapped as its own diagnostics are */
DIAGNOSTIC(SemaDuplicateSpecifier, "sema_duplicate_specifier", ExtensionWarning, Warning, "duplicate-decl-specifier",
           "'%0' appears more than once in the decl-specifier-seq ([dcl.spec]/2)")
/* [impl.clang] a namespace member's declarator-id qualified by its own
   namespace: clang's -Wextra-qualification, on by default */
DIAGNOSTIC(SemaExtraQualification, "sema_extra_qualification", Warning, Warning, "extra-qualification",
           "extra qualification on member '%0'")
/* [impl.clang] typename C::template C<T>: the injected-class-name after
   C:: names C's constructor ([class.qual]/2), which clang takes as the
   class after typename, -Winjected-class-name */
DIAGNOSTIC(SemaInjectedClassNameAfterTypename, "sema_injected_class_name_after_typename", ExtensionWarning, Warning, "injected-class-name",
           "ISO C++ specifies that qualified reference to '%0' is a constructor name rather than a template name in this context, despite preceding 'template' keyword ([class.qual]/2)")
DIAGNOSTIC(SemaUsingScopedEnumerator, "sema_using_scoped_enumerator", ExtensionWarning, Warning, "c++20-extensions",
           "using declaration naming a scoped enumerator is a C++20 extension ([namespace.udecl])")
DIAGNOSTIC(SemaDynamicExceptionSpecification, "sema_dynamic_exception_specification", ExtensionWarning, Error, "dynamic-exception-spec",
           "ISO C++17 does not allow dynamic exception specifications ([except.spec])")
/* [impl.clang] the address of a class prvalue: an error clang makes a
   warning, -Waddress-of-temporary, an error by default */
DIAGNOSTIC(SemaAddressOfTemporary, "sema_address_of_temporary", ExtensionWarning, Error, "address-of-temporary",
           "taking the address of a temporary object of class type ([expr.unary.op]/3)")
/* [ext:clang_access_declarations] C++03's access declaration: clang's
   -Wdeprecated, on by default */
DIAGNOSTIC(SemaDeprecatedAccessDeclaration, "sema_deprecated_access_declaration", Warning, Warning, "deprecated",
           "access declarations are deprecated; use using declarations instead ([diff.cpp03])")
DIAGNOSTIC(SemaConstexprFunctionTryBlock, "sema_constexpr_function_try_block", ExtensionWarning, Warning, "c++20-extensions",
           "before C++20 the function-body of a constexpr function shall not be a function-try-block ([dcl.constexpr]/3)")
/* [temp.res]/5 of C++20 (P0634): a qualified name in the decl-specifier-seq
   of a member's out-of-class definition names a type without typename;
   before C++20 clang's -Wc++20-extensions */
DIAGNOSTIC(SemaMissingTypename, "sema_missing_typename", ExtensionWarning, Warning, "c++20-extensions",
           "missing 'typename' prior to a dependent type name is a C++20 extension ([temp.res]/5)")
/* [temp.names]/2 of C++20 (P0846R0): an undeclared unqualified name before
   < in a call is a template-name for argument-dependent lookup; before
   C++20 clang's -Wc++20-extensions */
DIAGNOSTIC(SemaAdlOnlyTemplateId, "sema_adl_only_template_id", ExtensionWarning, Warning, "c++20-extensions",
           "use of function template name with no prior declaration in function call with explicit template arguments is a C++20 extension ([temp.names]/2)")
DIAGNOSTIC(SemaRemovedRegister, "sema_removed_register", ExtensionWarning, Error, "register",
           "ISO C++17 does not allow the '%0' storage class specifier ([dcl.stc])")
DIAGNOSTIC(SemaDeprecatedRegister, "sema_deprecated_register", ExtensionWarning, Warning, "deprecated-register",
           "the '%0' storage class specifier is deprecated ([dcl.stc])")
DIAGNOSTIC(SemaZeroLengthArray, "sema_zero_length_array", Extension, Ignore, "zero-length-array",
           "an array bound shall be greater than zero ([dcl.array]/1)")
/* [ext:clang_vla] clang's -Wvla-cxx-extension, off unless asked */
DIAGNOSTIC(SemaVariableLengthArray, "sema_variable_length_array", Extension, Ignore, "vla-cxx-extension",
           "variable length arrays in C++ are a Clang extension")
/* [ext:clang_vla] clang's folding of a bound that is no constant expression */
DIAGNOSTIC(SemaFoldedArrayBound, "sema_folded_array_bound", ExtensionWarning, Warning, "gnu-folding-constant",
           "variable length array folded to constant array as an extension")
DIAGNOSTIC(SemaNoDeclarator, "sema_no_declarator", ExtensionWarning, Warning, "missing-declarations",
           "the declaration declares nothing: the init-declarator-list can be omitted only when declaring a class or enumeration ([dcl.pre]/5)")
DIAGNOSTIC(SemaUnnamedEnumerationNoDeclarator, "sema_unnamed_enumeration_no_declarator", ExtensionWarning, Warning, "missing-declarations",
           "the declaration declares nothing: an unnamed enumeration needs a declarator ([dcl.pre]/5)")
/* [intro.compliance]/8: Microsoft's extensions (-fms-extensions) */
DIAGNOSTIC(SemaMismatchedExceptionSpecification, "sema_mismatched_exception_specification", ExtensionWarning, Warning, "microsoft-exception-spec",
           "all declarations of a function shall have a compatible exception specification ([except.spec]/4)")
DIAGNOSTIC(SemaStaticAfterNonStatic, "sema_static_after_non_static", ExtensionWarning, Warning, "microsoft-redeclare-static",
           "a name declared static after a declaration with external linkage: the linkages implied by successive declarations shall agree ([dcl.stc]/6)")
DIAGNOSTIC(SemaMicrosoftGoto, "sema_microsoft_goto", ExtensionWarning, Warning, "microsoft-goto",
           "jump from this goto statement to its label is a Microsoft extension: it bypasses a declaration with initialization ([stmt.dcl]/3)")
/* [dcl.init.list]/7: an error by default in C++11 and later, as clang's
   -Wc++11-narrowing (none before C++11) */
/* [dcl.init.aggr]/19: an error by default, as clang's
   -Winitializer-overrides ("initializer partially overrides prior
   initialization of this subobject") */
DIAGNOSTIC(SemaInitializerOverrides, "sema_initializer_overrides", ExtensionWarning, Error, "initializer-overrides",
           "a union initialized with an initializer list shall not have more than one explicitly initialized element ([dcl.init.aggr]/19)")
/* [ext:gnu_designated_initializers] a designator of an element initialized
   already, and designators out of the declaration order: clang's warnings */
DIAGNOSTIC(SemaInitializerRepeated, "sema_initializer_repeated", ExtensionWarning, Warning, "initializer-overrides",
           "a designator names an element that an earlier clause initializes ([dcl.init.aggr]/3.1)")
DIAGNOSTIC(SemaDesignatorsReordered, "sema_designators_reordered", ExtensionWarning, Warning, "reorder-init-list",
           "the designators of a list shall appear in declaration order ([dcl.init.aggr]/3.1)")
/* [dcl.enum]/7: "If no integral type can represent all the enumerator
   values, the enumeration is ill-formed": clang's -Wenum-too-large, a
   warning, with long long or unsigned long long as the underlying type and
   the values wrapped in it */
DIAGNOSTIC(SemaEnumTooLarge, "sema_enum_too_large", ExtensionWarning, Warning, "enum-too-large",
           "no integral type can represent all the enumerator values ([dcl.enum]/7)")
DIAGNOSTIC(SemaEnumeratorIncrementTooLarge, "sema_enumerator_increment_too_large", ExtensionWarning, Warning, "enum-too-large",
           "an incremented enumerator value is not representable in the largest integer type ([dcl.enum]/5)")
DIAGNOSTIC(SemaNarrowing, "sema_narrowing", ExtensionWarning, Error, "c++11-narrowing",
           "a narrowing conversion is required: it is ill-formed in a list-initialization ([dcl.init.list]/3)")
/* [diff.lex]/3: a string literal to a pointer to non-const characters,
   clang's -Wwritable-strings from C++11 on */
DIAGNOSTIC(SemaWritableString, "sema_writable_string", ExtensionWarning, Warning, "writable-strings",
           "a string literal converts to a pointer to const characters: the conversion to char * was removed in C++11 ([diff.lex]/3)")
/* [dcl.constexpr]/6's "no diagnostic required": clang's
   -Winvalid-constexpr, an error by default (until C++23) */
DIAGNOSTIC(SemaConstexprNeverConstant, "sema_constexpr_never_constant", ExtensionWarning, Error, "invalid-constexpr",
           "no invocation of this constexpr function is a constant expression, whatever its arguments ([dcl.constexpr]/6)")
/* [expr.call] of C++03: a non-POD class through the ellipsis, undefined
   behaviour; clang's -Wnon-pod-varargs, an error by default */
DIAGNOSTIC(SemaNonPodVarargs, "sema_non_pod_varargs", Warning, Error, "non-pod-varargs",
           "an object of non-POD class type passed through a variadic function has undefined behaviour before C++11 ([expr.call])")
/* [expr.call]/12: a class that is not trivially copyable through the
   ellipsis, conditionally-supported; [impl.clang] clang's call aborts at
   run time, -Wnon-pod-varargs, an error by default */
DIAGNOSTIC(SemaNonTrivialVarargs, "sema_non_trivial_varargs", Warning, Error, "non-pod-varargs",
           "an object of a class that is not trivially copyable passed through a variadic function is not supported: the call aborts at run time ([expr.call])")
/* [impl.clang] a GNU attribute clang does not know (its __has_attribute is
   0): ignored, -Wunknown-attributes */
DIAGNOSTIC(SemaUnknownAttributeIgnored, "sema_unknown_attribute_ignored", Warning, Warning, "unknown-attributes",
           "unknown attribute '%0' ignored")
/* [ext:clang_later_edition_features] a C++11 construct clang accepts before
   C++11 with -Wc++11-extensions (an error under -pedantic-errors) */
DIAGNOSTIC(SemaCxx11Extension, "sema_cxx11_extension", ExtensionWarning, Warning, "c++11-extensions",
           "%0 are a C++11 extension")
/* [class.static.data]/4 before C++11: a const static data member of
   floating-point type initialized in the class, clang's GNU extension */
DIAGNOSTIC(SemaGnuStaticFloatInit, "sema_gnu_static_float_init", ExtensionWarning, Warning, "gnu-static-float-init",
           "an in-class initializer for a static data member of floating-point type is a GNU extension")
/* the same since C++11: clang's error by default (-Wstatic-float-init) */
DIAGNOSTIC(SemaStaticFloatInit, "sema_static_float_init", ExtensionWarning, Error, "static-float-init",
           "an in-class initializer for a static data member of floating-point type requires constexpr")
/* [expr.new] before C++11: an array bound of class type converted by its
   conversion function, clang's extension shown under -pedantic */
DIAGNOSTIC(SemaArraySizeConversion, "sema_array_size_conversion", Extension, Ignore, "c++11-extensions",
           "the implicit conversion of an array size expression of class type to an integral type is a C++11 extension")
/* [expr.delete]/1 before C++26: void is no object type, so delete of a
   void * is undefined; clang's -Wdelete-incomplete warning (P3144R2 makes
   it ill-formed) */
DIAGNOSTIC(SemaDeleteVoidPointer, "sema_delete_void_pointer", ExtensionWarning, Warning, "delete-incomplete",
           "the operand of delete is a pointer to void, which is no object type ([expr.delete]/1)")
/* [stmt.return]/2: clang's -Wreturn-mismatch, an error by default */
DIAGNOSTIC(SemaReturnWithoutValue, "sema_return_without_value", ExtensionWarning, Error, "return-mismatch",
           "a return statement with no operand shall be used only in a function whose return type is cv void ([stmt.return]/2)")
DIAGNOSTIC(SemaReturnWithValue, "sema_return_with_value", ExtensionWarning, Error, "return-mismatch",
           "a return statement with an operand that is not of type void shall be used only in a function whose return type is not cv void ([stmt.return]/2)")
/* [impl.clang] a C-style cast to a type but cv void: clang's -Wold-style-cast,
   ignored unless asked for */
DIAGNOSTIC(SemaOldStyleCast, "sema_old_style_cast", Warning, Ignore, "old-style-cast",
           "use of old-style cast")
/* [impl.vcc] vcc's style rule 15: a lambda that captures by
   reference does not outlive its scope; ignored unless asked for */
DIAGNOSTIC(SemaLambdaEscape, "sema_lambda_escape", Warning, Ignore, "lambda-escape",
           "a lambda that captures by reference escapes its scope: %0")
/* [impl.clang] a variable of static storage duration initialized or
   destroyed by code, ignored unless asked for: clang's -Wglobal-constructors
   and -Wexit-time-destructors */
DIAGNOSTIC(SemaGlobalConstructor, "sema_global_constructor", Warning, Ignore, "global-constructors",
           "declaration requires a global constructor")
DIAGNOSTIC(SemaExitTimeDestructor, "sema_exit_time_destructor", Warning, Ignore, "exit-time-destructors",
           "declaration requires an exit-time destructor")
DIAGNOSTIC(SemaGlobalDestructor, "sema_global_destructor", Warning, Ignore, "global-constructors",
           "declaration requires a global destructor")
/* [ext:gnu_pragmas] visibility, weak and redefine_extname: clang's words */
DIAGNOSTIC(PragmaExpectedIdentifier, "warn_pragma_expected_identifier", Warning, Warning, "ignored-pragmas",
           "expected identifier in '#pragma %0' - ignored")
DIAGNOSTIC(PragmaExpectedLparen, "warn_pragma_expected_lparen", Warning, Warning, "ignored-pragmas",
           "missing '(' after '#pragma %0' - ignoring")
DIAGNOSTIC(PragmaExpectedRparen, "warn_pragma_expected_rparen", Warning, Warning, "ignored-pragmas",
           "missing ')' after '#pragma %0' - ignoring")
DIAGNOSTIC(PragmaExtraTokens, "warn_pragma_extra_tokens_at_eol", Warning, Warning, "ignored-pragmas",
           "extra tokens at end of '#pragma %0' - ignored")
DIAGNOSTIC(PragmaExpectedInteger, "warn_pragma_expected_integer", Warning, Warning, "ignored-pragmas",
           "expected integer between %0 and %1 inclusive in '#pragma %2' - ignored")
DIAGNOSTIC(PragmaExpectedPunctuator, "warn_pragma_expected_punc", Warning, Warning, "ignored-pragmas",
           "expected ')' or ',' in '#pragma %0'")
DIAGNOSTIC(PragmaInvalidAction, "warn_pragma_invalid_action", Warning, Warning, "ignored-pragmas",
           "unknown action for '#pragma %0' - ignored")
DIAGNOSTIC(PragmaPackInvalidAlignment, "warn_pragma_pack_invalid_alignment", Warning, Warning, "ignored-pragmas",
           "expected #pragma pack parameter to be '1', '2', '4', '8', or '16'")
DIAGNOSTIC(PragmaPackMalformed, "warn_pragma_pack_malformed", Warning, Warning, "ignored-pragmas",
           "expected integer or identifier in '#pragma pack' - ignored")
DIAGNOSTIC(PragmaPopFailed, "warn_pragma_pop_failed", Warning, Warning, "ignored-pragmas",
           "#pragma %0(pop, ...) failed: %1")
DIAGNOSTIC(PragmaPopVisibilityMismatch, "err_pragma_pop_visibility_mismatch", Error, Error, "",
           "#pragma visibility pop with no matching #pragma visibility push")
DIAGNOSTIC(AttributeUnknownVisibility, "warn_attribute_unknown_visibility", Warning, Warning, "ignored-attributes",
           "unknown visibility '%0'")
DIAGNOSTIC(WeakIdentifierUndeclared, "warn_weak_identifier_undeclared", Warning, Warning, "",
           "weak identifier '%0' never declared")
DIAGNOSTIC(RedefineExtnameNotApplied, "warn_redefine_extname_not_applied", Warning, Warning, "pragmas",
           "#pragma redefine_extname is applicable to external C declarations only; not applied to %select{function|variable}0 '%1'")
DIAGNOSTIC(AttributeWeakStatic, "err_attribute_weak_static", Error, Error, "",
           "weak declaration cannot have internal linkage")
DIAGNOSTIC(PragmaWeakAliasNotSupported, "pragma_weak_alias_not_supported", Error, Error, "",
           "a weak alias ('#pragma weak %0 = ...') is not supported yet")
