/*
 * The terminals of the mangling grammar the mangler writes, other than
 * the operators (operators.h) and the builtin types (builtin-types.h):
 * the one place each is spelled.  A row is a name and its code, grouped by
 * the section of the ABI whose productions have them; the writer
 * (writer.h) writes them, the manglers name them.  A name starts with its
 * code, so a call shows the bytes it writes (Terminal::RLvalueReference
 * is R); a leading _ of a code is spelled Underscore.
 */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace itanium
{

/* the terminals */
enum class Terminal : uint8_t {
    UnderscoreZMangledName,
    EEnd,
    Underscore,
    NNestedName,
    TsElaboratedClass,
    TuElaboratedUnion,
    TeElaboratedEnum,
    HExplicitObject,
    DCStructuredBinding,
    BAbiTag,
    SSubstitution,
    StStdPrefix,
    SaStdAllocator,
    SbStdBasicString,
    SsStdString,
    SiStdIstream,
    SoStdOstream,
    SdStdIostream,
    NNegative,
    TVVirtualTable,
    TTVtt,
    TITypeinfo,
    TSTypeinfoName,
    TCConstructionVirtualTable,
    TThunk,
    HNonVirtualOffset,
    VVirtualOffset,
    CCovariant,
    C1CompleteConstructor,
    C2BaseConstructor,
    CI1CompleteInheritingConstructor,
    CI2BaseInheritingConstructor,
    D0DeletingDestructor,
    D1CompleteDestructor,
    D2BaseDestructor,
    C5ComdatConstructor,
    CI5ComdatInheritingConstructor,
    D5ComdatDestructor,
    GVGuardVariable,
    GRReferenceTemporary,
    CvCast,
    McMemberConversion,
    LiLiteralOperator,
    PPointer,
    RLvalueReference,
    ORvalueReference,
    CComplexPair,
    UVendorQualifier,
    RRestrictQualifier,
    VVolatileQualifier,
    KConstQualifier,
    RLvalueRefQualifier,
    ORvalueRefQualifier,
    ZEllipsis,
    DaAutoType,
    DcDecltypeAutoType,
    DkConstrainedAutoType,
    DKConstrainedDecltypeAutoType,
    DBBitInt,
    DUUnsignedBitInt,
    DvVector,
    UVendorType,
    FFunctionType,
    DoNonThrowing,
    DOComputedNoexcept,
    DpPackExpansion,
    DyPackIndexing,
    DtDecltypeEntity,
    DTDecltypeExpression,
    UtUnnamedType,
    AArrayType,
    MPointerToMember,
    TTemplateParam,
    TLLeveledTemplateParam,
    TyTypeParameterDecl,
    TnNonTypeParameterDecl,
    TpPackParameterDecl,
    TkConstrainedParameterDecl,
    TtTemplateParameterDecl,
    FpFunctionParam,
    FpTThisParameter,
    FLOuterFunctionParam,
    PParameterOfLevel,
    ITemplateArgs,
    XTemplateArgExpression,
    JTemplateArgPack,
    QRequiresClause,
    FMemberLikeFriend,
    DcDynamicCast,
    TwThrow,
    TrRethrow,
    TiTypeidType,
    TeTypeidExpression,
    DnDestructorName,
    CpParenthesizedCall,
    DiDesignatedMember,
    ScStaticCast,
    CcConstCast,
    RcReinterpretCast,
    TlBracedCast,
    IlBracedList,
    StSizeofType,
    SzSizeofExpression,
    AtAlignofType,
    AzAlignofExpression,
    NxNoexcept,
    DtMemberAccess,
    OnOperatorFunctionId,
    SZSizeofPack,
    SPSizeofCapturedPack,
    SyPackIndexing,
    SpPackExpansionExpression,
    FlLeftFold,
    FrRightFold,
    FLBinaryLeftFold,
    FRBinaryRightFold,
    GsGlobalScope,
    PiParenthesizedInitializer,
    SrUnresolvedScope,
    LExprPrimary,
    LZExternalName,
    RqRequiresExpression,
    RQRequiresParameters,
    XRequirement,
    TTypeRequirement,
    NNoexceptRequirement,
    RReturnTypeRequirement,
    SoSubobject,
    DiDesignator,
    TATemplateParameterObject,
    ZLocalName,
    LongDiscriminator,
    UlClosureType,
    DDefaultArgument,
    MClosurePrefix,
    LInternalLinkage,
    WModuleName,
    WPModulePartition,
    UnderscoreSUBSTPACKSubstitutedPack,
    A9enableIfAttribute,
};

struct TerminalEncoding {
    Terminal kind;
    const char *encoding;
};

/* in Terminal's order: code(Terminal) reads it by index */
inline constexpr auto terminal_encodings = std::to_array<TerminalEncoding>({
    /*
     * [abi:mangling-structure]:
     *
     *     <mangled-name> ::= _Z <encoding>
     */
    {.kind = Terminal::UnderscoreZMangledName, .encoding = "_Z"},
    /*
     * E ends a <nested-name>, <template-args>, <local-name>'s function scope,
     * <function-type>, an <expr-primary>, a <template-arg> expression and the
     * expressions of a list; _ ends a <template-param>, <discriminator>,
     * <seq-id> and the numbers of several others.
     */
    {.kind = Terminal::EEnd, .encoding = "E"},
    {.kind = Terminal::Underscore, .encoding = "_"},
    /*
     * [abi:mangle.name]:
     *
     *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <unqualified-name> E
     *     <unqualified-name> ::= DC <source-name>+ E
     */
    {.kind = Terminal::NNestedName, .encoding = "N"},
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
    {.kind = Terminal::TsElaboratedClass, .encoding = "Ts"},
    {.kind = Terminal::TuElaboratedUnion, .encoding = "Tu"},
    {.kind = Terminal::TeElaboratedEnum, .encoding = "Te"},
    /* an explicit object member function (C++23): N H <prefix> <unqualified-name> E */
    {.kind = Terminal::HExplicitObject, .encoding = "H"},
    {.kind = Terminal::DCStructuredBinding, .encoding = "DC"},
    /*
     * [abi:mangle.abi-tag]:
     *
     *     <abi-tag> ::= B <source-name>
     */
    {.kind = Terminal::BAbiTag, .encoding = "B"},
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
    {.kind = Terminal::SSubstitution, .encoding = "S"},
    {.kind = Terminal::StStdPrefix, .encoding = "St"},
    {.kind = Terminal::SaStdAllocator, .encoding = "Sa"},
    {.kind = Terminal::SbStdBasicString, .encoding = "Sb"},
    {.kind = Terminal::SsStdString, .encoding = "Ss"},
    {.kind = Terminal::SiStdIstream, .encoding = "Si"},
    {.kind = Terminal::SoStdOstream, .encoding = "So"},
    {.kind = Terminal::SdStdIostream, .encoding = "Sd"},
    /*
     * [abi:mangle.number]:
     *
     *     <number> ::= [n] <non-negative decimal integer>
     */
    {.kind = Terminal::NNegative, .encoding = "n"},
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
    {.kind = Terminal::TVVirtualTable, .encoding = "TV"},
    {.kind = Terminal::TTVtt, .encoding = "TT"},
    {.kind = Terminal::TITypeinfo, .encoding = "TI"},
    {.kind = Terminal::TSTypeinfoName, .encoding = "TS"},
    {.kind = Terminal::TCConstructionVirtualTable, .encoding = "TC"},
    /*
     * [abi:mangling-special-thunks]:
     *
     *     <special-name> ::= T <call-offset> <base encoding>
     *     <call-offset> ::= h <nv-offset> _
     *                   ::= v <v-offset> _
     */
    {.kind = Terminal::TThunk, .encoding = "T"},
    {.kind = Terminal::HNonVirtualOffset, .encoding = "h"},
    {.kind = Terminal::VVirtualOffset, .encoding = "v"},
    {.kind = Terminal::CCovariant, .encoding = "c"},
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
    {.kind = Terminal::C1CompleteConstructor, .encoding = "C1"},
    {.kind = Terminal::C2BaseConstructor, .encoding = "C2"},
    {.kind = Terminal::CI1CompleteInheritingConstructor, .encoding = "CI1"},
    {.kind = Terminal::CI2BaseInheritingConstructor, .encoding = "CI2"},
    {.kind = Terminal::D0DeletingDestructor, .encoding = "D0"},
    {.kind = Terminal::D1CompleteDestructor, .encoding = "D1"},
    {.kind = Terminal::D2BaseDestructor, .encoding = "D2"},
    /* [impl.clang] the COMDAT group of a complete object variant made an
       alias of the base object one (ELF): C5, CI5, D5 */
    {.kind = Terminal::C5ComdatConstructor, .encoding = "C5"},
    {.kind = Terminal::CI5ComdatInheritingConstructor, .encoding = "CI5"},
    {.kind = Terminal::D5ComdatDestructor, .encoding = "D5"},
    /*
     * [abi:mangling-special-guards]:
     *
     *     <special-name> ::= GV <object name>
     *
     * [abi:mangling-special-temporaries]:
     *
     *     <special-name> ::= GR <object name> _
     */
    {.kind = Terminal::GVGuardVariable, .encoding = "GV"},
    {.kind = Terminal::GRReferenceTemporary, .encoding = "GR"},
    /*
     * [abi:mangling-operator]:
     *
     *     <operator-name> ::= cv <type>
     *                     ::= li <source-name>
     *
     * (cv the cast in an <expression> too)
     */
    {.kind = Terminal::CvCast, .encoding = "cv"},
    /*
     * [impl.clang] (the ABI's issue 47, not in its text): an expression for a
     * pointer to member converted to one of another class: mc, the parameter's
     * type, the expression, the offset between the classes unless it is 0, E
     */
    {.kind = Terminal::McMemberConversion, .encoding = "mc"},
    {.kind = Terminal::LiLiteralOperator, .encoding = "li"},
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
    {.kind = Terminal::PPointer, .encoding = "P"},
    {.kind = Terminal::RLvalueReference, .encoding = "R"},
    {.kind = Terminal::ORvalueReference, .encoding = "O"},
    {.kind = Terminal::CComplexPair, .encoding = "C"},
    {.kind = Terminal::UVendorQualifier, .encoding = "U"},
    /*
     * [abi:mangle.qualified-type]:
     *
     *     <CV-qualifiers> ::= [r] [V] [K]
     *     <ref-qualifier> ::= R
     *                     ::= O
     */
    {.kind = Terminal::RRestrictQualifier, .encoding = "r"},
    {.kind = Terminal::VVolatileQualifier, .encoding = "V"},
    {.kind = Terminal::KConstQualifier, .encoding = "K"},
    {.kind = Terminal::RLvalueRefQualifier, .encoding = "R"},
    {.kind = Terminal::ORvalueRefQualifier, .encoding = "O"},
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
    {.kind = Terminal::ZEllipsis, .encoding = "z"},
    {.kind = Terminal::DaAutoType, .encoding = "Da"},
    {.kind = Terminal::DcDecltypeAutoType, .encoding = "Dc"},
    {.kind = Terminal::DkConstrainedAutoType, .encoding = "Dk"},
    {.kind = Terminal::DKConstrainedDecltypeAutoType, .encoding = "DK"},
    {.kind = Terminal::DBBitInt, .encoding = "DB"},
    {.kind = Terminal::DUUnsignedBitInt, .encoding = "DU"},
    {.kind = Terminal::DvVector, .encoding = "Dv"},
    {.kind = Terminal::UVendorType, .encoding = "u"},
    /*
     * [abi:mangle.function-type]:
     *
     *     <function-type> ::= [<CV-qualifiers>] [<exception-spec>] [Dx] F [Y] <bare-function-type> [<ref-qualifier>] E
     *     <exception-spec> ::= Do
     *     <type> ::= Dp <type>
     */
    {.kind = Terminal::FFunctionType, .encoding = "F"},
    {.kind = Terminal::DoNonThrowing, .encoding = "Do"},
    {.kind = Terminal::DOComputedNoexcept, .encoding = "DO"},
    {.kind = Terminal::DpPackExpansion, .encoding = "Dp"},
    {.kind = Terminal::DyPackIndexing, .encoding = "Dy"},
    /*
     * [abi:mangle.decltype]:
     *
     *     <decltype> ::= Dt <expression> E
     *                ::= DT <expression> E
     */
    {.kind = Terminal::DtDecltypeEntity, .encoding = "Dt"},
    {.kind = Terminal::DTDecltypeExpression, .encoding = "DT"},
    /*
     * [abi:mangling.named]:
     *
     *     <unnamed-type-name> ::= Ut [ <nonnegative number> ] _
     */
    {.kind = Terminal::UtUnnamedType, .encoding = "Ut"},
    /*
     * [abi:mangle.array-type]:
     *
     *     <array-type> ::= A [<array bound number>] _ <element type>
     *
     * [abi:mangle.pointer-to-member-type]:
     *
     *     <pointer-to-member-type> ::= M <class type> <member type>
     */
    {.kind = Terminal::AArrayType, .encoding = "A"},
    {.kind = Terminal::MPointerToMember, .encoding = "M"},
    /*
     * [abi:mangle.template-param]:
     *
     *     <template-param> ::= T_
     *                      ::= T <parameter-2 non-negative number> _
     *
     * and [impl.clang]'s TL of an enclosing level's, and the
     * template-param-decls of a later revision: Ty, Tn, Tp, Tk, Tt.
     */
    {.kind = Terminal::TTemplateParam, .encoding = "T"},
    {.kind = Terminal::TLLeveledTemplateParam, .encoding = "TL"},
    {.kind = Terminal::TyTypeParameterDecl, .encoding = "Ty"},
    {.kind = Terminal::TnNonTypeParameterDecl, .encoding = "Tn"},
    {.kind = Terminal::TpPackParameterDecl, .encoding = "Tp"},
    {.kind = Terminal::TkConstrainedParameterDecl, .encoding = "Tk"},
    {.kind = Terminal::TtTemplateParameterDecl, .encoding = "Tt"},
    /*
     * [abi:mangle.function-param]:
     *
     *     <function-param> ::= fp <top-level CV-qualifiers> _
     *                      ::= fL <L-1 non-negative number> p <top-level CV-qualifiers> _
     */
    {.kind = Terminal::FpFunctionParam, .encoding = "fp"},
    {.kind = Terminal::FpTThisParameter, .encoding = "fpT"},
    {.kind = Terminal::FLOuterFunctionParam, .encoding = "fL"},
    {.kind = Terminal::PParameterOfLevel, .encoding = "p"},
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
    {.kind = Terminal::ITemplateArgs, .encoding = "I"},
    {.kind = Terminal::XTemplateArgExpression, .encoding = "X"},
    {.kind = Terminal::JTemplateArgPack, .encoding = "J"},
    {.kind = Terminal::QRequiresClause, .encoding = "Q"},
    {.kind = Terminal::FMemberLikeFriend, .encoding = "F"},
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
    {.kind = Terminal::DcDynamicCast, .encoding = "dc"},
    /* a throw-expression, a rethrow, typeid of a type and of an expression, a
       destructor's name */
    {.kind = Terminal::TwThrow, .encoding = "tw"},
    {.kind = Terminal::TrRethrow, .encoding = "tr"},
    {.kind = Terminal::TiTypeidType, .encoding = "ti"},
    {.kind = Terminal::TeTypeidExpression, .encoding = "te"},
    {.kind = Terminal::DnDestructorName, .encoding = "dn"},
    /* (name)(arguments), without argument-dependent lookup */
    {.kind = Terminal::CpParenthesizedCall, .encoding = "cp"},
    /* a designated member of a braced list */
    {.kind = Terminal::DiDesignatedMember, .encoding = "di"},
    {.kind = Terminal::ScStaticCast, .encoding = "sc"},
    {.kind = Terminal::CcConstCast, .encoding = "cc"},
    {.kind = Terminal::RcReinterpretCast, .encoding = "rc"},
    {.kind = Terminal::TlBracedCast, .encoding = "tl"},
    {.kind = Terminal::IlBracedList, .encoding = "il"},
    {.kind = Terminal::StSizeofType, .encoding = "st"},
    {.kind = Terminal::SzSizeofExpression, .encoding = "sz"},
    {.kind = Terminal::AtAlignofType, .encoding = "at"},
    {.kind = Terminal::AzAlignofExpression, .encoding = "az"},
    {.kind = Terminal::NxNoexcept, .encoding = "nx"},
    {.kind = Terminal::DtMemberAccess, .encoding = "dt"},
    {.kind = Terminal::OnOperatorFunctionId, .encoding = "on"},
    {.kind = Terminal::SZSizeofPack, .encoding = "sZ"},
    {.kind = Terminal::SPSizeofCapturedPack, .encoding = "sP"},
    {.kind = Terminal::SyPackIndexing, .encoding = "sy"},
    {.kind = Terminal::SpPackExpansionExpression, .encoding = "sp"},
    /* a unary fold: left and right */
    {.kind = Terminal::FlLeftFold, .encoding = "fl"},
    {.kind = Terminal::FrRightFold, .encoding = "fr"},
    /* a binary fold: left and right */
    {.kind = Terminal::FLBinaryLeftFold, .encoding = "fL"},
    {.kind = Terminal::FRBinaryRightFold, .encoding = "fR"},
    {.kind = Terminal::GsGlobalScope, .encoding = "gs"},
    {.kind = Terminal::PiParenthesizedInitializer, .encoding = "pi"},
    {.kind = Terminal::SrUnresolvedScope, .encoding = "sr"},
    {.kind = Terminal::LExprPrimary, .encoding = "L"},
    {.kind = Terminal::LZExternalName, .encoding = "L_Z"},
    {.kind = Terminal::RqRequiresExpression, .encoding = "rq"},
    {.kind = Terminal::RQRequiresParameters, .encoding = "rQ"},
    {.kind = Terminal::XRequirement, .encoding = "X"},
    {.kind = Terminal::TTypeRequirement, .encoding = "T"},
    {.kind = Terminal::NNoexceptRequirement, .encoding = "N"},
    {.kind = Terminal::RReturnTypeRequirement, .encoding = "R"},
    {.kind = Terminal::SoSubobject, .encoding = "so"},
    /* a designated braced-expression: a union's active member */
    {.kind = Terminal::DiDesignator, .encoding = "di"},
    /* [impl.clang] a template parameter object's special name, TA and its
       value as a template argument (a later revision of the ABI) */
    {.kind = Terminal::TATemplateParameterObject, .encoding = "TA"},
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
    {.kind = Terminal::ZLocalName, .encoding = "Z"},
    {.kind = Terminal::LongDiscriminator, .encoding = "__"},
    {.kind = Terminal::UlClosureType, .encoding = "Ul"},
    {.kind = Terminal::DDefaultArgument, .encoding = "d"},
    {.kind = Terminal::MClosurePrefix, .encoding = "M"},
    /*
     * [impl.clang] internal linkage before a <source-name>, L; the unnamed
     * namespace's name _GLOBAL__N_1; the stand-in of a substituted pack.
     */
    {.kind = Terminal::LInternalLinkage, .encoding = "L"},
    {.kind = Terminal::WModuleName, .encoding = "W"},
    {.kind = Terminal::WPModulePartition, .encoding = "WP"},
    {.kind = Terminal::UnderscoreSUBSTPACKSubstitutedPack,
     .encoding = "_SUBSTPACK_"},
    /* [impl.clang] the vendor qualifier of enable_if(true, ...) is U, then
       clang's spelling of the attribute's name, with an a before its
       <source-name> */
    {.kind = Terminal::A9enableIfAttribute, .encoding = "a9enable_if"},
});

/* row i is the row of the enumerator of value i, and no enumerator lacks
   one */
consteval bool terminal_encodings_in_order()
{
    for (size_t i = 0; i < terminal_encodings.size(); i++)
        if (static_cast<size_t>(terminal_encodings[i].kind) != i)
            return false;
    return true;
}
static_assert(terminal_encodings_in_order(),
              "terminal_encodings: a row out of Terminal's order");
static_assert(terminal_encodings.size() ==
                  static_cast<size_t>(Terminal::A9enableIfAttribute) + 1,
              "terminal_encodings: a row for each enumerator of Terminal");

constexpr const char *code(Terminal kind)
{
    return terminal_encodings[static_cast<size_t>(kind)].encoding;
}

} // namespace itanium
