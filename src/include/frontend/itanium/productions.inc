/*
 * The terminals of the mangling grammar the mangler writes, other than
 * the operators (operators.inc) and the builtin types (builtin-types.inc):
 * the one place each is spelled.  ITANIUM_TERMINAL(name, code), grouped by
 * the section of the ABI whose productions have them; the writer
 * (writer.h) writes them, the manglers name them.  A name starts with its
 * code, so a call shows the bytes it writes (terminal::R_lvalue_reference
 * is R); a leading _ of a code is spelled underscore_.
 *
 * [abi:mangling-structure]:
 *
 *     <mangled-name> ::= _Z <encoding>
 */
ITANIUM_TERMINAL(UnderscoreZMangledName, "_Z")
/*
 * E ends a <nested-name>, <template-args>, <local-name>'s function scope,
 * <function-type>, an <expr-primary>, a <template-arg> expression and the
 * expressions of a list; _ ends a <template-param>, <discriminator>,
 * <seq-id> and the numbers of several others.
 */
ITANIUM_TERMINAL(EEnd, "E")
ITANIUM_TERMINAL(Underscore, "_")
/*
 * [abi:mangle.name]:
 *
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <unqualified-name> E
 *     <unqualified-name> ::= DC <source-name>+ E
 */
ITANIUM_TERMINAL(NNestedName, "N")
/*
 * [abi:mangling.named]:
 *
 *     <class-enum-type> ::= <name>
 *     <class-enum-type> ::= Ts <name>
 *     <class-enum-type> ::= Tu <name>
 *     <class-enum-type> ::= Te <name>
 *
 * a dependent elaborated-type-specifier's class-key or enum
 */
ITANIUM_TERMINAL(TsElaboratedClass, "Ts")
ITANIUM_TERMINAL(TuElaboratedUnion, "Tu")
ITANIUM_TERMINAL(TeElaboratedEnum, "Te")
/* an explicit object member function (C++23): N H <prefix> <unqualified-name> E */
ITANIUM_TERMINAL(HExplicitObject, "H")
ITANIUM_TERMINAL(DCStructuredBinding, "DC")
/*
 * [abi:mangle.abi-tag]:
 *
 *     <abi-tag> ::= B <source-name>
 */
ITANIUM_TERMINAL(BAbiTag, "B")
/*
 * [abi:mangling-compression]:
 *
 *     <substitution> ::= S <seq-id> _
 *                    ::= S_
 *                    ::= St
 *                    ::= Sa
 *                    ::= Sb
 *                    ::= Ss
 *                    ::= Si
 *                    ::= So
 *                    ::= Sd
 */
ITANIUM_TERMINAL(SSubstitution, "S")
ITANIUM_TERMINAL(StStdPrefix, "St")
ITANIUM_TERMINAL(SaStdAllocator, "Sa")
ITANIUM_TERMINAL(SbStdBasicString, "Sb")
ITANIUM_TERMINAL(SsStdString, "Ss")
ITANIUM_TERMINAL(SiStdIstream, "Si")
ITANIUM_TERMINAL(SoStdOstream, "So")
ITANIUM_TERMINAL(SdStdIostream, "Sd")
/*
 * [abi:mangle.number]:
 *
 *     <number> ::= [n] <non-negative decimal integer>
 */
ITANIUM_TERMINAL(NNegative, "n")
/*
 * [abi:mangling-special-vtables]:
 *
 *     <special-name> ::= TV <type>
 *                    ::= TT <type>
 *                    ::= TI <type>
 *                    ::= TS <type>
 *
 * and [impl.clang]'s construction virtual table, TC <type> <offset> _
 * <base type>.
 */
ITANIUM_TERMINAL(TVVirtualTable, "TV")
ITANIUM_TERMINAL(TTVtt, "TT")
ITANIUM_TERMINAL(TITypeinfo, "TI")
ITANIUM_TERMINAL(TSTypeinfoName, "TS")
ITANIUM_TERMINAL(TCConstructionVirtualTable, "TC")
/*
 * [abi:mangling-special-thunks]:
 *
 *     <special-name> ::= T <call-offset> <base encoding>
 *     <call-offset> ::= h <nv-offset> _
 *                   ::= v <v-offset> _
 */
ITANIUM_TERMINAL(TThunk, "T")
ITANIUM_TERMINAL(HNonVirtualOffset, "h")
ITANIUM_TERMINAL(VVirtualOffset, "v")
ITANIUM_TERMINAL(CCovariant, "c")
/*
 * [abi:mangling-special-ctor-dtor]:
 *
 *     <ctor-dtor-name> ::= C1
 *                      ::= C2
 *                      ::= CI1 <base class type>
 *                      ::= CI2 <base class type>
 *                      ::= D0
 *                      ::= D1
 *                      ::= D2
 */
ITANIUM_TERMINAL(C1CompleteConstructor, "C1")
ITANIUM_TERMINAL(C2BaseConstructor, "C2")
ITANIUM_TERMINAL(CI1CompleteInheritingConstructor, "CI1")
ITANIUM_TERMINAL(CI2BaseInheritingConstructor, "CI2")
ITANIUM_TERMINAL(D0DeletingDestructor, "D0")
ITANIUM_TERMINAL(D1CompleteDestructor, "D1")
ITANIUM_TERMINAL(D2BaseDestructor, "D2")
/* [impl.clang] the COMDAT group of a complete object variant made an
   alias of the base object one (ELF): C5, CI5, D5 */
ITANIUM_TERMINAL(C5ComdatConstructor, "C5")
ITANIUM_TERMINAL(CI5ComdatInheritingConstructor, "CI5")
ITANIUM_TERMINAL(D5ComdatDestructor, "D5")
/*
 * [abi:mangling-special-guards]:
 *
 *     <special-name> ::= GV <object name>
 *
 * [abi:mangling-special-temporaries]:
 *
 *     <special-name> ::= GR <object name> _
 */
ITANIUM_TERMINAL(GVGuardVariable, "GV")
ITANIUM_TERMINAL(GRReferenceTemporary, "GR")
/*
 * [abi:mangling-operator]:
 *
 *     <operator-name> ::= cv <type>
 *                     ::= li <source-name>
 *
 * (cv the cast in an <expression> too)
 */
ITANIUM_TERMINAL(CvCast, "cv")
/*
 * [impl.clang] (the ABI's issue 47, not in its text): an expression for a
 * pointer to member converted to one of another class: mc, the parameter's
 * type, the expression, the offset between the classes unless it is 0, E
 */
ITANIUM_TERMINAL(McMemberConversion, "mc")
ITANIUM_TERMINAL(LiLiteralOperator, "li")
/*
 * [abi:mangling-type]:
 *
 *     <type> ::= P <type>
 *            ::= R <type>
 *            ::= O <type>
 *            ::= C <type>
 *
 * and the vendor extended type qualifier, U <source-name>.
 */
ITANIUM_TERMINAL(PPointer, "P")
ITANIUM_TERMINAL(RLvalueReference, "R")
ITANIUM_TERMINAL(ORvalueReference, "O")
ITANIUM_TERMINAL(CComplexPair, "C")
ITANIUM_TERMINAL(UVendorQualifier, "U")
/*
 * [abi:mangle.qualified-type]:
 *
 *     <CV-qualifiers> ::= [r] [V] [K]
 *     <ref-qualifier> ::= R
 *                     ::= O
 */
ITANIUM_TERMINAL(RRestrictQualifier, "r")
ITANIUM_TERMINAL(VVolatileQualifier, "V")
ITANIUM_TERMINAL(KConstQualifier, "K")
ITANIUM_TERMINAL(RLvalueRefQualifier, "R")
ITANIUM_TERMINAL(ORvalueRefQualifier, "O")
/*
 * [abi:mangling-builtin]:
 *
 *     <builtin-type> ::= z
 *                    ::= Da
 *                    ::= Dc
 *                    ::= DB <number> _
 *                    ::= DU <number> _
 *                    ::= u <source-name> [<template-args>]
 *
 * and [impl.clang]'s Dk and DK of a constrained auto and decltype(auto),
 * Dv of a vector.
 */
ITANIUM_TERMINAL(ZEllipsis, "z")
ITANIUM_TERMINAL(DaAutoType, "Da")
ITANIUM_TERMINAL(DcDecltypeAutoType, "Dc")
ITANIUM_TERMINAL(DkConstrainedAutoType, "Dk")
ITANIUM_TERMINAL(DKConstrainedDecltypeAutoType, "DK")
ITANIUM_TERMINAL(DBBitInt, "DB")
ITANIUM_TERMINAL(DUUnsignedBitInt, "DU")
ITANIUM_TERMINAL(DvVector, "Dv")
ITANIUM_TERMINAL(UVendorType, "u")
/*
 * [abi:mangle.function-type]:
 *
 *     <function-type> ::= [<CV-qualifiers>] [<exception-spec>] [Dx] F [Y] <bare-function-type> [<ref-qualifier>] E
 *     <exception-spec> ::= Do
 *     <type> ::= Dp <type>
 */
ITANIUM_TERMINAL(FFunctionType, "F")
ITANIUM_TERMINAL(DoNonThrowing, "Do")
ITANIUM_TERMINAL(DOComputedNoexcept, "DO")
ITANIUM_TERMINAL(DpPackExpansion, "Dp")
ITANIUM_TERMINAL(DyPackIndexing, "Dy")
/*
 * [abi:mangle.decltype]:
 *
 *     <decltype> ::= Dt <expression> E
 *                ::= DT <expression> E
 */
ITANIUM_TERMINAL(DtDecltypeEntity, "Dt")
ITANIUM_TERMINAL(DTDecltypeExpression, "DT")
/*
 * [abi:mangling.named]:
 *
 *     <unnamed-type-name> ::= Ut [ <nonnegative number> ] _
 */
ITANIUM_TERMINAL(UtUnnamedType, "Ut")
/*
 * [abi:mangle.array-type]:
 *
 *     <array-type> ::= A [<array bound number>] _ <element type>
 *
 * [abi:mangle.pointer-to-member-type]:
 *
 *     <pointer-to-member-type> ::= M <class type> <member type>
 */
ITANIUM_TERMINAL(AArrayType, "A")
ITANIUM_TERMINAL(MPointerToMember, "M")
/*
 * [abi:mangle.template-param]:
 *
 *     <template-param> ::= T_
 *                      ::= T <parameter-2 non-negative number> _
 *
 * and [impl.clang]'s TL of an enclosing level's, and the
 * template-param-decls of a later revision: Ty, Tn, Tp, Tk, Tt.
 */
ITANIUM_TERMINAL(TTemplateParam, "T")
ITANIUM_TERMINAL(TLLeveledTemplateParam, "TL")
ITANIUM_TERMINAL(TyTypeParameterDecl, "Ty")
ITANIUM_TERMINAL(TnNonTypeParameterDecl, "Tn")
ITANIUM_TERMINAL(TpPackParameterDecl, "Tp")
ITANIUM_TERMINAL(TkConstrainedParameterDecl, "Tk")
ITANIUM_TERMINAL(TtTemplateParameterDecl, "Tt")
/*
 * [abi:mangle.function-param]:
 *
 *     <function-param> ::= fp <top-level CV-qualifiers> _
 *                      ::= fL <L-1 non-negative number> p <top-level CV-qualifiers> _
 */
ITANIUM_TERMINAL(FpFunctionParam, "fp")
ITANIUM_TERMINAL(FpTThisParameter, "fpT")
ITANIUM_TERMINAL(FLOuterFunctionParam, "fL")
ITANIUM_TERMINAL(PParameterOfLevel, "p")
/*
 * [abi:mangle.template-arg]:
 *
 *     <template-args> ::= I <template-arg>+ E
 *     <template-arg> ::= X <expression> E
 *                    ::= J <template-arg>* E
 *
 * and [impl.clang]'s Q <requires-clause expression> before the E, and its
 * F before the name of a constrained friend.
 */
ITANIUM_TERMINAL(ITemplateArgs, "I")
ITANIUM_TERMINAL(XTemplateArgExpression, "X")
ITANIUM_TERMINAL(JTemplateArgPack, "J")
ITANIUM_TERMINAL(QRequiresClause, "Q")
ITANIUM_TERMINAL(FMemberLikeFriend, "F")
/*
 * [abi:expressions]:
 *
 *     <expression> ::= cv <type> _ <expression>* E
 *                  ::= dc <type> <expression>
 *                  ::= sc <type> <expression>
 *                  ::= cc <type> <expression>
 *                  ::= rc <type> <expression>
 *                  ::= tl <type> <braced-expression>* E
 *                  ::= st <type>
 *                  ::= sz <expression>
 *                  ::= at <type>
 *                  ::= az <expression>
 *                  ::= nx <expression>
 *                  ::= dt <expression> <unresolved-name>
 *                  ::= sZ <template-param>
 *                  ::= sp <expression>
 *                  ::= u <source-name> <template-arg>* E
 *     <unresolved-name> ::= [gs] sr <unresolved-qualifier-level>+ E <base-unresolved-name>
 *     <expr-primary> ::= L <type> <value number> E
 *                    ::= L _Z <encoding> E
 *
 * and the later revision's rq of a requires-expression, X of its
 * requirement, so of a subobject (clang's spelling of each).
 */
ITANIUM_TERMINAL(DcDynamicCast, "dc")
/* a throw-expression, a rethrow, typeid of a type and of an expression, a
   destructor's name */
ITANIUM_TERMINAL(TwThrow, "tw")
ITANIUM_TERMINAL(TrRethrow, "tr")
ITANIUM_TERMINAL(TiTypeidType, "ti")
ITANIUM_TERMINAL(TeTypeidExpression, "te")
ITANIUM_TERMINAL(DnDestructorName, "dn")
/* (name)(arguments), without argument-dependent lookup */
ITANIUM_TERMINAL(CpParenthesizedCall, "cp")
/* a designated member of a braced list */
ITANIUM_TERMINAL(DiDesignatedMember, "di")
ITANIUM_TERMINAL(ScStaticCast, "sc")
ITANIUM_TERMINAL(CcConstCast, "cc")
ITANIUM_TERMINAL(RcReinterpretCast, "rc")
ITANIUM_TERMINAL(TlBracedCast, "tl")
ITANIUM_TERMINAL(IlBracedList, "il")
ITANIUM_TERMINAL(StSizeofType, "st")
ITANIUM_TERMINAL(SzSizeofExpression, "sz")
ITANIUM_TERMINAL(AtAlignofType, "at")
ITANIUM_TERMINAL(AzAlignofExpression, "az")
ITANIUM_TERMINAL(NxNoexcept, "nx")
ITANIUM_TERMINAL(DtMemberAccess, "dt")
ITANIUM_TERMINAL(OnOperatorFunctionId, "on")
ITANIUM_TERMINAL(SZSizeofPack, "sZ")
ITANIUM_TERMINAL(SyPackIndexing, "sy")
ITANIUM_TERMINAL(SpPackExpansionExpression, "sp")
/* a unary fold: left and right */
ITANIUM_TERMINAL(FlLeftFold, "fl")
ITANIUM_TERMINAL(FrRightFold, "fr")
/* a binary fold: left and right */
ITANIUM_TERMINAL(FLBinaryLeftFold, "fL")
ITANIUM_TERMINAL(FRBinaryRightFold, "fR")
ITANIUM_TERMINAL(GsGlobalScope, "gs")
ITANIUM_TERMINAL(PiParenthesizedInitializer, "pi")
ITANIUM_TERMINAL(SrUnresolvedScope, "sr")
ITANIUM_TERMINAL(LExprPrimary, "L")
ITANIUM_TERMINAL(LZExternalName, "L_Z")
ITANIUM_TERMINAL(RqRequiresExpression, "rq")
ITANIUM_TERMINAL(RQRequiresParameters, "rQ")
ITANIUM_TERMINAL(XRequirement, "X")
ITANIUM_TERMINAL(TTypeRequirement, "T")
ITANIUM_TERMINAL(NNoexceptRequirement, "N")
ITANIUM_TERMINAL(RReturnTypeRequirement, "R")
ITANIUM_TERMINAL(SoSubobject, "so")
/* a designated braced-expression: a union's active member */
ITANIUM_TERMINAL(DiDesignator, "di")
/* [impl.clang] a template parameter object's special name, TA and its
   value as a template argument (a later revision of the ABI) */
ITANIUM_TERMINAL(TATemplateParameterObject, "TA")
/*
 * [abi:mangling-scope]:
 *
 *     <local-name> ::= Z <function encoding> E <entity name> [<discriminator>]
 *     <discriminator> ::= _ <non-negative number>
 *
 * [abi:closure-types]:
 *
 *     <closure-type-name> ::= Ul <lambda-sig> E [ <nonnegative number> ] _
 *     <local-name> ::= Z <function encoding> Ed [ <parameter number> ] _ <entity name>
 *     <closure-prefix> ::= [ <prefix> ] <variable or member unqualified-name> M
 */
ITANIUM_TERMINAL(ZLocalName, "Z")
ITANIUM_TERMINAL(LongDiscriminator, "__")
ITANIUM_TERMINAL(UlClosureType, "Ul")
ITANIUM_TERMINAL(DDefaultArgument, "d")
ITANIUM_TERMINAL(MClosurePrefix, "M")
/*
 * [impl.clang] internal linkage before a <source-name>, L; the unnamed
 * namespace's name _GLOBAL__N_1; the stand-in of a substituted pack.
 */
ITANIUM_TERMINAL(LInternalLinkage, "L")
ITANIUM_TERMINAL(UnderscoreSUBSTPACKSubstitutedPack, "_SUBSTPACK_")
/* [impl.clang] the vendor qualifier of enable_if(true, ...) is U, then
   clang's spelling of the attribute's name, with an a before its
   <source-name> */
ITANIUM_TERMINAL(A9enableIfAttribute, "a9enable_if")
