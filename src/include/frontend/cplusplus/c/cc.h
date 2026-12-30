#ifndef VCC_FRONTEND_C_CC_H
#define VCC_FRONTEND_C_CC_H
/*
 * vcc front end: parser + semantic analysis for GNU C11 (what the kernel
 * and its host tools use), one TU at a time, pulling tokens from pp.h.
 *
 * Everything lives in per-TU arenas and is addressed by 32-bit indices:
 *
 *   types   interned (two equal types are one index); a qualified type is
 *           (index << 3) | qualifiers, like clang's QualType.  Typedefs are
 *           not kept as sugar, except that an aligned(N) typedef makes a
 *           variant whose canonical type is the original (sizeof unchanged,
 *           _Alignof and field placement use N).
 *   records struct/union definitions with their clang (Itanium/AAPCS64)
 *           layout, computed when the definition is complete.
 *   syms    every declared object, function, typedef and enumerator; the
 *           scope chain is an id-indexed table (two-level, like pp's macro
 *           table) of the innermost binding, with the shadowed one linked.
 *   nodes   expressions and statements, 24 bytes each; lists of node
 *           indices live in a separate u32 array.
 *
 * Semantic analysis runs while parsing: every expression gets its type,
 * implicit conversions are explicit nodes, and constant expressions are
 * evaluated on demand (array sizes, bit-field widths, case labels, enum
 * values, static asserts, __builtin_choose_expr, static initializers).
 */
#include <stdbool.h>
#include <stdint.h>

#include <algorithm>
#include <array>
#include <type_traits>

#include "frontend/cplusplus/c/builtin-ids.h"
#include "frontend/pp/pp.h"
#include "frontend/vector-conversions.h"
#include "arch/x64/tuning.h"
#include "arch/x64/x86features.h"
#include "common/span.h"

namespace cc
{

/* ---------------- types ---------------- */

enum class AstTypeKind : uint8_t {
    Void,
    Bool,
    Char,
    SignedChar,
    UnsignedChar,
    Short,
    UnsignedShort,
    Int,
    UnsignedInt,
    Long,
    UnsignedLong,
    LongLong,
    UnsignedLongLong,
    Int128,
    Uint128,
    Bfloat16,
    Float16,
    Float,
    Double,
    LongDouble,
    Float128, /* __float128 (x86-64): binary128 */
    Pointer,
    Array,
    Function,
    Struct,
    Union,
    Enum,
    Vector, /* GNU vector_size: base element, n lanes */
    SveBuiltin, /* AArch64 builtin scalable type: sizeless; aux is its interned name */
    Bitint,
    UnsignedBitint, /* bit-precise integers wider than 128 bits */
};
inline constexpr int AstTypeKindCount =
    static_cast<int>(AstTypeKind::UnsignedBitint) + 1;
/* the kinds before it are the basic types, each at the index of its kind */
inline constexpr uint32_t AstBasicTypeCount =
    static_cast<uint32_t>(AstTypeKind::Pointer);

inline constexpr int AstQualifierConst = 1;
inline constexpr int AstQualifierVolatile = 2;
inline constexpr int AstQualifierRestrict = 4;
inline constexpr int AstQualifierMask = 7;

using AstQualifiedType = uint32_t; /* (type index << 3) | Q_* */
template <class Index, class Qualifiers>
constexpr AstQualifiedType ast_qualified_type(Index index,
                                              Qualifiers qualifiers)
{
    return static_cast<AstQualifiedType>(index) << 3 |
           static_cast<AstQualifiedType>(qualifiers);
}
constexpr uint32_t ast_type_index(AstQualifiedType t)
{
    return t >> 3;
}
constexpr int ast_type_qualifiers(AstQualifiedType t)
{
    return static_cast<int>(t & AstQualifierMask);
}
constexpr AstQualifiedType ast_type_unqualified(AstQualifiedType t)
{
    return t & ~static_cast<AstQualifiedType>(AstQualifierMask);
}

inline constexpr int AstTypeFlagVariadic = 1;    /* function */
inline constexpr int AstTypeFlagNoPrototype = 2; /* function: K&R "()" */
inline constexpr int AstTypeFlagIncomplete = 4;  /* array of unknown size */
/* variable length array (size in node n) */
inline constexpr int AstTypeFlagVla = 8;
inline constexpr int AstTypeFlagAligned = 16;     /* aligned typedef variant */
inline constexpr int AstTypeFlagTransparent = 32; /* transparent_union */
/* pointer: a block pointer (^, Darwin SDK prototypes only) */
inline constexpr int AstTypeFlagBlock = 64;
/* _Atomic(T): n is T's index; clang's layout (cc_type_atomic) */
inline constexpr int AstTypeFlagAtomic = 128;

struct Ctype {
    AstTypeKind kind;
    uint8_t flags;
    uint16_t
        ext; /* vector: ext_vector_type's element count (a distinct type, as clang), 0: GNU */
    uint32_t align;        /* bytes */
    uint64_t size;         /* bytes; arrays: elem size * n */
    AstQualifiedType base; /* pointee / element / return / enum underlying */
    uint32_t
        n; /* integer: _BitInt precision (0: standard); array length; function: params; VLA: size node */
    uint32_t aux; /* function: index into params; record/enum: tag index */
    uint32_t
        canon; /* canonical type index (itself unless an aligned variant) */
};

/*
 * x86-64 calling conventions.  A function type's `ext` is 0 for the target's own convention (System V
 * on Linux, Microsoft x64 on Windows) or the other one, written as ms_abi or sysv_abi; it is part of
 * the type (clang: incompatible function pointer types).  func_abi (unit.h) gives the effective
 * one.  The va_list kinds: __builtin_va_list (System V: struct __va_list_tag[1]; Windows: char *) and
 * __builtin_ms_va_list (char *, every x86-64 OS); cc_valist_is_ms tells them apart.
 */
enum class FunctionAbi : uint8_t { Default, Ms, Sysv };
/* dllimport / dllexport on a declaration (attrs.dll) */
inline constexpr int CcDllimport = 1;
inline constexpr int CcDllexport = 2;

/* ---------------- records and enums ---------------- */

/* -g: what a C++ construct lowered to C's was (a field's debug_kind, a symbol's attrs) */
enum class AstDebugKind : uint8_t {
    Plain,
    Base,            /* a base class subobject */
    Hidden,          /* padding, a virtual base's bytes */
    Reference,       /* a pointer that is a T & */
    RvalueReference, /* ... T && */
};

/* -Wpsabi: what a noted site (PsabiSite) is */
enum class PsabiSiteKind : uint8_t { Result, Parameter, Call, DirectCall };

struct Field {
    uint32_t
        name; /* identifier id, 0 for anonymous members and unnamed bit-fields */
    AstQualifiedType ty;
    uint64_t off; /* bits */
    uint32_t
        align; /* effective field alignment, including packed/aligned/pragma pack */
    uint16_t width; /* bit-field width */
    uint8_t bitfield;
    uint8_t invalid; /* its type was an error: uses say nothing more (clang) */
    AstDebugKind debug_kind;     /* -g, C++: what the field is to it */
    AstQualifiedType debug_base; /* AstDebugKind::Base: the base class's struct
                                      (ty is bytes where its tail is reused) */
    AstQualifiedType debug_type; /* the type -g says in place of ty (0) */
    uint32_t loc;
    uint32_t counted_by; /* counted_by(member): its identifier id */
    uint32_t
        tdef; /* declared with exactly this typedef name's type (sym), 0: none */
    uint32_t depr; /* deprecated/unavailable: attrs record index, 0: none */
};

inline constexpr int AstRecordFlagComplete = 1;
inline constexpr int AstRecordFlagUnion = 2;
inline constexpr int AstRecordFlagPacked = 4;
inline constexpr int AstRecordFlagFlexible = 8;
inline constexpr int AstRecordFlagEnum = 16;
inline constexpr int AstRecordFlagBeingDefined = 32;
inline constexpr int AstRecordFlagEnumFixed = 256;
inline constexpr int AstRecordFlagEnumDefined = 512;
inline constexpr int AstRecordFlagEnumDeclared = 1024;
/* Microsoft allocation units for bit-fields */
inline constexpr int AstRecordFlagMsStruct = 128;
/* _Complex T: struct { T re, im; } (AAPCS64 passes it like that) */
inline constexpr int AstRecordFlagComplex = 64;
/* gcc_struct: not the Microsoft layout, whatever -mms-bitfields and #pragma ms_struct say */
inline constexpr int AstRecordFlagGccStruct = 2048;
/* C++'s T C::*: a struct of one or two longs (for C++) */
inline constexpr int AstRecordFlagMemberPointer = 4096;
/* C++'s enum class: no implicit conversion to an integer */
inline constexpr int AstRecordFlagEnumScoped = 8192;
/* C++'s class non-trivial for the purposes of calls: passed
   and returned by address ([abi:calls]), whatever its size */
inline constexpr int AstRecordFlagCallsInMemory = 16384;
/* C++'s empty class: its one byte holds no value, which
   x86-64's classification passes in no register */
inline constexpr int AstRecordFlagNoData = 32768;
/* -g, C++: no enumeration but a character type of its own
   (char32_t), of the underlying type's representation */
inline constexpr int AstRecordFlagCharacter = 65536;

/* -g, C++: what a class's entry has besides its members */
enum class AstDebugChildKind : uint32_t {
    TypeParameter,
    ValueParameter,    /* its value a constant */
    ReferentParameter, /* ... an address, which is not told */
    TemplateParameter, /* its name's template after it */
    PackBegin,         /* the next ones are the pack's elements */
    PackEnd,
    Typedef,
    StaticMember,   /* a declaration, its definition elsewhere */
    StaticConstant, /* ... of a constant value */
};
struct AstDebugChild {
    AstDebugChildKind kind;
    uint32_t name; /* string index, 0: none */
    uint32_t type;
    uint32_t template_name; /* string index */
    uint32_t low, high;     /* a value's halves */
};
/* ... as the words of lists */
using AstDebugChildWords =
    std::array<uint32_t, sizeof(AstDebugChild) / sizeof(uint32_t)>;

struct Tag {
    uint32_t name; /* identifier id, 0 if anonymous */
    uint32_t loc;
    uint32_t ty;    /* type index */
    uint32_t flags; /* RF_* */
    uint32_t nfield;
    Field *f;
    uint64_t size;     /* bytes */
    uint32_t align;    /* bytes */
    uint32_t maxalign; /* aligned() on the record, bytes */
    uint32_t
        ualign; /* bytes: the fields' alignment without the record's aligned()
				   (clang's unadjusted alignment: AAPCS64 argument passing) */
    uint32_t typedef_name; /* for anonymous records: first typedef naming it */
    uint32_t enums, nenum; /* enum: its enumerator syms (list) */
    uint32_t depr;         /* deprecated: attrs record index, 0: none */
    /* -g, C++: string indices of the name with its template arguments, and of
       the namespaces around it (ast_builder_symbol_debug_scope); 0: none */
    uint32_t debug_name, debug_scope;
    /* -g, C++: the direct virtual bases, debug_virtual_base_count pairs of
       lists (the base's struct, how far below the virtual table's address
       point its offset is) */
    uint32_t debug_virtual_bases, debug_virtual_base_count;
    /* ... its template arguments and member typedefs: AstDebugChild records
       of lists */
    uint32_t debug_children, debug_child_count;

    /* the nfield elements at f */
    auto fields_range() const
    {
        return common::vspan(f, nfield);
    }
};

/* ---------------- symbols ---------------- */

enum class AstSymbolKind : uint8_t {
    Variable,
    Function,
    Typedef,
    Enumerator,
    Builtin,
    BodyArgument, /* a builtin body's parameter: body is the node it stands for */
    NamespaceTag /* a struct, union or enum tag's name (val: the tag) */
};
enum class AstStorageClass : uint8_t {
    None,
    Extern,
    Static,
    Auto,
    Register,
    Typedef
};

/* function body / object definition (initialized) */
inline constexpr uint32_t AstSymbolFlagDefined = 1;
inline constexpr uint32_t AstSymbolFlagTentative = 2;
inline constexpr uint32_t AstSymbolFlagInline = 4;
inline constexpr uint32_t AstSymbolFlagUsed = 8; /* referenced */
inline constexpr uint32_t AstSymbolFlagParameter = 16;
inline constexpr uint32_t AstSymbolFlagGlobal = 32; /* file scope or extern */
inline constexpr uint32_t AstSymbolFlagGnuInline = 64;
inline constexpr uint32_t AstSymbolFlagNoreturn = 128;
inline constexpr uint32_t AstSymbolFlagWeak = 256;
inline constexpr uint32_t AstSymbolFlagAlwaysInline = 512;
inline constexpr uint32_t AstSymbolFlagNoinline = 1024;
inline constexpr uint32_t AstSymbolFlagThread = 2048;
inline constexpr uint32_t AstSymbolFlagAttributeUsed = 4096;
inline constexpr uint32_t AstSymbolFlagAddressTaken = 8192;
/* some declaration is 'inline' without 'extern' */
inline constexpr uint32_t AstSymbolFlagInlineWithoutExtern = 16384;
/* no_instrument_function */
inline constexpr uint32_t AstSymbolFlagNoInstrument = 65536;
/* __attribute__((overloadable)): mangled name, member of an overload set */
inline constexpr uint32_t AstSymbolFlagOverload = 32768;
/* a header function whose body is kept as tokens, parsed only if referenced */
inline constexpr uint32_t AstSymbolFlagLazy = 1u << 17;
/* named anywhere (also in sizeof/typeof): a lazy body must be parsed */
inline constexpr uint32_t AstSymbolFlagReferenced = 1u << 18;
/* deprecated: attrs record's depr/deprmsg */
inline constexpr uint32_t AstSymbolFlagDeprecated = 1u << 19;
/* warn_unused_result / nodiscard (attrs record's wur) */
inline constexpr uint32_t AstSymbolFlagWarnUnusedResult = 1u << 20;
/* a parameter declared nonnull */
inline constexpr uint32_t AstSymbolFlagNonnull = 1u << 21;
/* declared with an error (incomplete type): uses report nothing more (clang) */
inline constexpr uint32_t AstSymbolFlagInvalid = 1u << 23;
/* function contains an object-size query */
inline constexpr uint32_t AstSymbolFlagObjectSizeQuery = 1u << 24;
/* C23 constant object: initializer is a constant expression */
inline constexpr uint32_t AstSymbolFlagConstexpr = 1u << 26;
/* C++: an inline function's or a template instance's definition (weak): emitted only if this TU refers to it */
inline constexpr uint32_t AstSymbolFlagLinkonce = 1u << 28;
/* C++ vague linkage ([abi:vague-linkage]): on ELF a COMDAT group of its own, signature the symbol */
inline constexpr uint32_t AstSymbolFlagComdat = 1u << 29;
/* function: a file-scope declaration without inline, or extern (C99 6.7.4p7: an inline definition is external) */
inline constexpr uint32_t AstSymbolFlagExternalDeclaration = 1u << 27;
/* local pointer has a certified immutable initializer */
inline constexpr uint32_t AstSymbolFlagObjectSizeInitializer = 1u << 25;
/* -Wuninitialized: declared without an initializer, not yet assigned in the text */
inline constexpr uint32_t AstSymbolFlagUninitializedPending = 1u << 22;
/* function: no exception leaves a call to it (C++ noexcept, as clang's nounwind): a call to it needs no landing pad */
inline constexpr uint32_t AstSymbolFlagNothrow = 1u << 30;
/* clang's nodebug: no line rows of its own, so an inlined copy is at its caller's line (<immintrin.h>'s intrinsics) */
inline constexpr uint32_t AstSymbolFlagNodebug = 1u << 31;

/* an object's bytes and addresses given as they are, with no initializer
   tree (the C++ front end's data it makes itself) */
/* RawRelocation::reference of string literal i: the code generator's
   reference of kind CodegenReferenceString (checked in data-objects.cpp) */
constexpr uint32_t ast_reference_string(uint32_t i)
{
    return (1u << 28) | i;
}
struct RawRelocation {
    uint32_t offset;
    /* the code generator's reference (kind in the top 4 bits) */
    uint32_t reference;
    int64_t addend;
    /* 8 or 4 */
    uint8_t size;
    /* Windows x64: a 4-byte image-relative address (IMAGE_REL_AMD64_ADDR32NB, `.rva`) */
    bool image_relative;
};
struct RawData {
    const uint8_t *bytes;
    uint32_t size;
    const RawRelocation *relocations;
    uint32_t relocation_count;
    /* Windows: the reference (0: none) whose address is in the 8 bytes before
       the symbol, which are no part of the object: what a virtual function
       table of Microsoft's C++ ABI has there */
    uint32_t before;
};

/* A function a front end defines and builds apart from the AST (as VIR),
   which has no body node: its parameters (a list), the location of its
   definition.  `defined` is false for every other symbol. */
struct FunctionDefinition {
    uint32_t parameters, parameter_count, location;
    bool defined;
};

struct Sym {
    uint32_t name, loc;
    AstSymbolKind kind;
    AstStorageClass sc;
    uint16_t
        nref; /* local variable: references minus discarded assignments (clang's RefsMinusAssignments) */
    uint32_t flags;
    AstQualifiedType ty;
    uint32_t align; /* aligned() on the declaration, bytes (0: none) */
    int64_t val;    /* enumerator value */
    uint32_t body;  /* function body / initializer node */
    uint32_t
        asmname; /* string index: asm("name"), section, alias, cleanup... see attrs */
    uint32_t attrs;  /* index into attribute records (0: none) */
    uint32_t shadow; /* binding this one shadows in the scope table */
    uint32_t depth;  /* scope depth */
    uint32_t next;   /* previous declaration of the same entity (0: none) */
    uint32_t
        ovl; /* overloadable: the next function of the set (0: none); the set's
				   first function is the one bound in the scope table */
    uint32_t plb,
        ple; /* function: its parameter list's first token and ')'; variable: its declaration's first and last token */
    uint32_t
        psyms; /* function: its latest prototype's parameter syms (list index + 1, 0: none) */
    uint32_t
        tdef; /* object/typedef: declared with exactly this typedef name's type (sym), 0: none */
    uint32_t
        defloc; /* the definition's name (a redeclaration keeps the first loc), 0: loc */
    const RawData *raw; /* a variable's bytes instead of its body (0: none) */
    FunctionDefinition
        definition; /* a function a front end built apart from its AST */
};

/*
 * A symbol as the back end reads it, for a unit another front end built
 * (ast_builder_unit_symbols_build): the unit symbol table, one
 * entry per symbol of the unit, same numbering as c->syms.  The back end
 * reads a C++ unit's symbols here and never in c->syms, which stays the C
 * front end's.  The fields are what SymbolInfo (internal.cppm) reports.
 */
struct UnitSymbol {
    uint32_t name, loc, flags, body, tdef, attrs, align;
    FunctionDefinition definition;
    uint32_t
        canonical; /* the symbol's first declaration (a block-scope redeclaration names it), else itself */
    int64_t val;
    AstQualifiedType ty;
    const RawData *raw;
    AstSymbolKind kind;
    AstStorageClass sc;
    bool local; /* declared in a function's block scope */
};

/* ---------------- nodes ---------------- */

enum class AstNodeKind : uint8_t {
    None,
    /* expressions */
    Number, /* a: constant pool index (integer); aux: AST_NUMBER_RADIX (a literal not written in decimal), AST_NUMBER_ENUMERATOR */
    FloatNumber, /* a: constant pool index (double) */
    BitintNumber, /* a: immutable LE32 words in lists, b: full storage word count */
    String,       /* a: string index */
    Variable,     /* a: sym */
    Member,       /* a: base (lvalue struct), b: tag, c: field index */
    Index,        /* a[b] (pointer + integer, already in that order) */
    Call,         /* a: callee, b: list, c: count; aux: AST_CALL_MUSTTAIL */
    Builtin,      /* aux: builtin id, b: list, c: count */
    Cast, /* aux: cast kind, a: operand, b: an explicit cast's typedef (sym, in a body) or 0; c: folded FP emit value or 0 */
    Unary, /* aux: op (T_* kind), a: operand */
    Address,
    Dereference,
    PreIncrement,
    PreDecrement,
    PostIncrement,
    PostDecrement,
    Binary, /* aux: op (T_* kind), a, b */
    LogicalAnd,
    LogicalOr,
    Assign,      /* aux: 0 or the compound op (LEX_TOKEN_PLUS, ...), a, b */
    Conditional, /* a ? b : c (b == 0: GNU a ?: c) */
    Comma,
    SizeofVla, /* a: expression, b: VLA type; aux=1 captures a new type-name bound */
    StatementExpression, /* a: compound statement */
    CompoundLiteral,     /* a: init, b: sym of the object */
    Initializer, /* initializer list: b: struct/union (aux 0/2): c values; array (aux 1): c (lo, hi, value) */
    Designator,  /* aux: 0 field (b: tag, c: field) / 1 index range (a..b) */
    LabelAddress, /* &&label: a: label */
    VaArg,        /* a: va_list expr */
    Zero,         /* implicit zero initialization */
    Complex, /* a + b i: a _Complex value from its parts (a, b of the element type) */
    /* an in-memory result, which a language may require to be built where
       it ends up (C++'s classes that are not trivially copyable) */
    ResultObject, /* lvalue: the object the function's result is returned in; its function is not inlined */
    CallInto, /* a: lvalue, b: AST_NODE_CALL: the call's result written there, never copied there */
    /* statements */
    Block,      /* b: list, c: count */
    Expression, /* a */
    Declaration, /* a: sym, b: init or 0; aux=1: initializer supplies inferred-type bounds */
    If,
    While,
    Do,
    For,          /* a: init, b: cond, c: list of [step, body] */
    Switch,       /* a: cond, b: body */
    Case,         /* a: lo, b: hi (pool), c: stmt */
    Default,      /* c: stmt */
    Label,        /* a: label, c: stmt */
    Goto,         /* a: label */
    GotoIndirect, /* a: expr */
    Break,
    Continue,
    Return, /* a: expr or 0 */
    Asm,    /* a: asm record */
};
inline constexpr int AstNodeKindCount = static_cast<int>(AstNodeKind::Asm) + 1;

enum class AstCastKind : uint8_t {
    Nop, /* same representation (qualifiers, typedef variants, signedness) */
    Integer, /* integer -> integer */
    Bool,    /* scalar -> _Bool */
    IntegerToFloat,
    FloatToInteger,
    FloatToFloat,
    PointerToInteger,
    IntegerToPointer,
    PointerToPointer,
    ArrayDecay,    /* array -> pointer to first element */
    FunctionDecay, /* function -> pointer */
    Void,          /* -> void */
    Union,         /* -> transparent union / GNU cast to union */
    NullPointer,   /* null pointer constant -> pointer */
    Splat, /* scalar (already the element type) -> every lane of an ext_vector_type */
    BitCast, /* __builtin_bit_cast: a is the source object, without array decay */
    VectorBits, /* GNU vector -> scalar of the same size (the bits) */
    VectorAddress, /* GNU vector rvalue -> pointer to its first lane (v[i] on an rvalue) */
    None, /* no conversion from one type to the other */
};

inline constexpr int AstNumberRadix = 1;
inline constexpr int AstNumberEnumerator = 2;
inline constexpr int AstNumberNotIce = 4;
/* AST_NODE_NUMBER aux: spelled not in decimal; an enumerator's value */
inline constexpr int AstNumberNotConstexpr = 8;
inline constexpr int AstNodeFlagLvalue = 1;
inline constexpr int AstNodeFlagBitfield = 2;
inline constexpr int AstNodeFlagParenthesized = 4;
inline constexpr int AstNodeFlagNullPointerConstant = 8;
inline constexpr int AstNodeFlagError = 16;
inline constexpr int AstNodeFlagFromMacro = 32;
inline constexpr int AstNodeFlagBoundsChecked = 64;
inline constexpr int AstNodeFlagOverflowReported = 128;
/* AST_NODE_FLAG_OVERFLOW_REPORTED: a constant subexpression overflowed (-Winteger-overflow given once) */
/* AST_NODE_FLAG_BOUNDS_CHECKED: a[CONST] already checked (-Warray-bounds) */
/* AST_NODE_FLAG_FROM_MACRO: the operator came from a macro expansion (no style warnings) */ /* AST_NODE_FLAG_ERROR: stands in for an expression already diagnosed (no follow-on errors) */

/* AST_NODE_CALL aux: a return statement's musttail call, a tail call or an error */
inline constexpr int AstCallMusttail = 1;

/* AST_NODE_COMMA result facts, attached by semantic lowering. NaNs are permitted. */
inline constexpr int AstNodeCommaFpNonnegative = 1;

/* flags of a function's body block: what #pragma STDC said in it (C11 7.12.2, 7.6.1) */
/* FP_CONTRACT OFF, somewhere in the body */
inline constexpr uint8_t AstBodyFlagNoContraction = 1;
/* FP_CONTRACT ON at each statement of the body (over -ffp-contract=off) */
inline constexpr uint8_t AstBodyFlagContraction = 2;
/* FENV_ACCESS ON */
inline constexpr uint8_t AstBodyFlagFenvAccess = 4;

struct Node {
    AstNodeKind op;
    uint8_t flags;
    uint16_t aux;
    AstQualifiedType ty;
    uint32_t loc;
    uint32_t a, b, c;

    /* of an AstNodeKind::Cast */
    AstCastKind cast_kind() const
    {
        return static_cast<AstCastKind>(aux);
    }
    /* of an AstNodeKind::Builtin */
    BuiltinId builtin_id() const
    {
        return static_cast<BuiltinId>(aux);
    }
    /* of an AstNodeKind::Comma or StatementExpression: the operator that was
       lowered to it (no unused-value warning), or None */
    AstNodeKind lowered_from() const
    {
        return static_cast<AstNodeKind>(aux);
    }
    bool is_lowered_increment() const
    {
        return lowered_from() >= AstNodeKind::PreIncrement &&
               lowered_from() <= AstNodeKind::PostDecrement;
    }
};

/* ---------------- the TU ---------------- */

/* TLS models, in the order clang strengthens them (the larger wins) */
enum class TlsModel : uint8_t {
    None, /* not said: the default */
    GlobalDynamic,
    LocalDynamic,
    InitialExec,
    LocalExec
};
inline TlsModel tls_model_parse(const char *m)
{
    if (!strcmp(m, "global-dynamic")) {
        return TlsModel::GlobalDynamic;
    }
    if (!strcmp(m, "local-dynamic")) {
        return TlsModel::LocalDynamic;
    }
    if (!strcmp(m, "initial-exec")) {
        return TlsModel::InitialExec;
    }
    if (!strcmp(m, "local-exec")) {
        return TlsModel::LocalExec;
    }
    return TlsModel::None;
}

/* generated libbuiltins.h indices */
inline constexpr int CcDisabledBuiltinWords = 6;

/*
 * The optimizations an option turns on or off, one row each: X(field, "NAME", LEVEL) is
 * -fNAME and -fno-NAME, on by default at -O<LEVEL> and above.  The driver resolves the level
 * and the options into cc_options.optimize (driver/optimization.cpp); doc/OPTIMIZATION.md says
 * what each row does and what else a level contains.  Every function goes through VIR
 * (codegen/vir/) at every level.
 */
#define CC_OPTIMIZATIONS(X)                                                     \
    X(inlining, "inline",                                                       \
      1) /* calls of functions that are not always_inline are inlined */        \
    X(inline_functions, "inline-functions",                                     \
      1) /* the same, where -f[no-]inline says nothing */                       \
    X(rotate_loops, "rotate-loops",                                             \
      1) /* the lowering puts a loop's test at its end */                       \
    X(shrink_wrap, "shrink-wrap",                                               \
      1) /* the prologue moves to the paths that need a frame */                \
    X(vectorize, "vectorize",                                                   \
      2) /* the loop vectorizer (vir/pass/vectorize.cpp) */                     \
    X(slp_vectorize, "slp-vectorize",                                           \
      2) /* VIR: straight code in lanes (vir/pass/slp.cpp) */                   \
    X(unroll_loops, "unroll-loops",                                             \
      2) /* VIR: small counted loops run several rounds at a time */            \
    X(hoist_loop_constants, "hoist-loop-constants",                             \
      1) /* a loop's constants are made once in front of it */                  \
    X(address_clone, "address-clone",                                           \
      1) /* x86-64: a constant offset several accesses use is added at each */  \
    X(carry_flags, "carry-flags",                                               \
      1) /* an unsigned carry or borrow test reads the addition's flags */      \
    X(redundant_extensions, "redundant-extensions",                             \
      1) /* VIR: an extension or mask of a value that already fits goes */      \
    X(sink_increments, "sink-increments",                                       \
      1) /* VIR: an addition of a constant moves behind its base's last use */  \
    X(hoist_loop_loads, "hoist-loop-loads",                                     \
      1) /* VIR: a load nothing in the loop writes moves in front of it */      \
    X(hoist_loop_values, "hoist-loop-values",                                   \
      1) /* VIR: what a loop computes from values it keeps is made before it */ \
    X(hoist_loop_addresses, "hoist-loop-addresses",                             \
      1) /* VIR: an invariant address addition of a loop is made before it */   \
    X(delete_null_pointer_checks, "delete-null-pointer-checks",                 \
      1) /* VIR: a pointer that was accessed is not null */                     \
    X(sorted_tables, "sorted-tables",                                           \
      2) /* VIR: a loop over a sorted constant table is a binary search */      \
    X(strict_aliasing, "strict-aliasing",                                       \
      1) /* type-based aliasing: an access of one type does not write another \
            (codegen/walk alias classes, the tag of VIR's load and store) */

struct Optimizations {
#define X(field, name, level) bool field;
    CC_OPTIMIZATIONS(X)
#undef X
};

#define X(field, name, level) +1
inline constexpr int CcOptimizationCount = 0 CC_OPTIMIZATIONS(X);
#undef X

/* -fvir-ccmp=: which pairs of compares the condition merge joins (codegen/vir/condition-merge.cpp) */
enum class CompareMerge : uint8_t { Select, All, None };

/* The developer's aids for VIR (-fvir-*, doc/OPTIMIZATION.md): what the tests and the
 * measuring harnesses ask for.  All zero by default; none changes the code of a function
 * that goes through VIR, except passes, ccmp, probe and map. */
struct VirAids {
    bool
        verify; /* -fvir-verify: the verifier runs on every function built; a rejected one is an internal error */
    bool
        reread; /* -fvir-reread: C++ and Rust: the unit is written as an object for link-time optimization has it, and code generated from what is read back */
    bool dump;  /* -fvir-dump: each function's VIR on stderr */
    bool
        report; /* -fvir-report: a line per function on stderr: built, lowered, or why not */
    bool
        no_check; /* -fno-vir-check: without the allocation checker, which runs on every function; a failure is an internal error */
    bool
        stats; /* -fvir-stats: per TU on stderr, functions through VIR and the reasons the others were not */
    bool
        vectorize_report; /* -fvir-vectorize-report: a line per innermost loop the vectorizer looked at */
    CompareMerge ccmp; /* -fvir-ccmp=select|all|none */
    int probe; /* -fvir-probe=MASK: a nop after each allocator edit of the kinds in MASK */
    bool
        map; /* -fvir-map: x86-64, each allocator edit between # vl-site and # vl-end, its decisions on stderr */
    const char *
        map_function; /* -fvir-map-function=NAME: x86-64, the map and probes in NAME alone */
    const char *
        passes; /* -fvir-passes=ITEMS: time, leave out or check the builder's passes (codegen/vir/pass-table.cpp) */
    bool bisect; /* -fvir-bisect-limit=N given */
    uint32_t
        bisect_limit; /* -fvir-bisect-limit=N: a pass that offers items (slot-promotion: each slot) transforms the first N of a function, as clang's -opt-bisect-limit stops */
    bool
        bisect_print; /* -fvir-bisect-print: each item and whether it ran, on stderr */
    const char *
        bisect_function; /* -fvir-bisect-function=NAME: the limit applies to NAME alone */
    const char *
        dump_after; /* -fvir-dump-after=PASS[@FUNCTION]: each function (or FUNCTION) as a unit of its own after PASS (`all`: after each), on stderr */
    bool
        dump_only; /* -fvir-dump-only: with -fvir-dump-after, the compile stops after the dump (no later passes, no lowering) */
    int dump_fd; /* where the dump goes: the job's diagnostics descriptor + 1 (0: stderr) */
};

} // namespace cc
namespace obj
{
struct ElfObj;
} // namespace obj
namespace cc
{
} // namespace cc
namespace as
{
struct Context;
} // namespace as
namespace cc
{
} // namespace cc
namespace common
{
struct Buffer;
} // namespace common
namespace cc
{
/* What the parse depends on: the declaration cache's key, which is made of these
   bytes.  So no hole is between two fields (the ones named hole_ fill them):
   what a hole holds nobody says, and equal options would differ */
struct ParseOptions {
    int target; /* PP_LINUX_AARCH64 / PP_DARWIN / PP_LINUX_X86_64 / PP_WIN64 */
    int microsoft_abi; /* Microsoft x64 environment, distinct from MinGW */
    int unsigned_char;
    int emscripten; /* a wasm target whose OS is emscripten (long double is 8-byte aligned) */
    uint32_t wasm_features; /* wasm::Feature bits (arch/wasm/features.h) */
    int hole_before_object;
    /* a wasm target's -c: where the code generator leaves the object's bytes
       (malloc'ed; the driver writes and frees them) */
    uint8_t **wasm_object;
    size_t *wasm_object_size;
    int ms_anon; /* -fms-anonymous-structs / -fms-extensions: "struct S;" members */
    int ms_extensions; /* -fms-extensions (the MSVC target's default): _alloca */
    int strict_flex_arrays; /* -fstrict-flex-arrays=0..3 */
    int frame_size_limited; /* -Wframe-larger-than=N: a frame over frame_size_limit bytes is warned of */
    uint64_t frame_size_limit;
    int trap_array_bounds; /* -fsanitize=array-bounds -fsanitize-trap=array-bounds */
    frontend::VectorConversions
        vector_conversions; /* -flax-vector-conversions= */
    int short_enums; /* -fshort-enums: as if every enumeration were packed */
    int packing; /* -fpack-struct=N: #pragma pack's value where there is none */
    int short_wchar; /* -fshort-wchar (always on for Windows: wchar_t is unsigned short) */
    int ms_bitfields; /* -mms-bitfields (the default for Windows): records without gcc_struct get the MS layout */
    int std;          /* -std=: 89, 99, 11, 17, 23 (0: gnu17) */
    int implicit_int; /* implicit int allowed (-std=gnu89, -Wno-error=implicit-int) */
    int gnu89_inline; /* -std=gnu89 or -fgnu89-inline: plain inline is gnu_inline */
    int instrument; /* -finstrument-functions */
    int vcc_kernel; /* -fvcc-kernel (or -D__KERNEL__): error() calls left after folding are dropped */
    int lse;        /* target has LSE atomics (else ldaxr/stlxr loops) */
    X86Features x86_features, x86_disabled, x86_raw, x86_override_on,
        x86_override_off;
    x64::Tuning x86_tuning; /* -mtune=, else -march=: arch/x64/tuning.h */
    int x86_features_set; /* explicitly resolved by the driver; zero uses x86-64 */
    int strict_align; /* -mstrict-align: no unaligned access is made of aligned ones */
    int general_regs_only; /* -mgeneral-regs-only: no FP/SIMD registers (variadic: no v0-v7 save area) */
    int no_red_zone; /* -mno-red-zone: an x86-64 leaf's locals stay above the stack pointer */
    int fast_math; /* full fast-math permits finite, unsigned-zero root transforms */
    /* -frounding-math, -ftrapping-math: the rounding mode may be another one, or the
       exceptions raised are looked at */
    int fp_environment;
    int no_math_errno;  /* -fno-math-errno: sqrt of a negative sets no errno */
    int no_fp_contract; /* -ffp-contract=off: a * b + c is two operations (default on, as clang: fused within an expression) */
    int no_jump_tables; /* -fno-jump-tables: switches are compare trees */
    int no_builtin; /* -ffreestanding / -fno-builtin: abs() etc. are plain calls */
    int implicit_fn; /* implicit function declarations allowed (... implicit-function-declaration) */
    uint64_t disabled_builtins[CcDisabledBuiltinWords]; /* -fno-builtin-NAME */
    int c2y; /* C2y additions, with the C23 keyword set */
    int strict_std; /* -std=cNN (not gnuNN): clang's GNU-only library functions are not known */
    int conv_warn; /* -Wno-error= (or -Wno-) of: 1 int-conversion, 2 incompatible-pointer-types,
				   4 incompatible-function-pointer-types: a warning, not an error */
    int dump_layouts; /* append static_assert checks for clang to verify */
    int omit_frame_pointer; /* x86: permit frame-free leaf omission; explicit flags win */
    int sibling_calls; /* 0: optimization-level default, 1: explicit enable, -1: explicit disable */
};
static_assert(std::has_unique_object_representations_v<ParseOptions>);

struct Options : ParseOptions {
    int outfd;
    int lint; /* v++ --lint: the style checks (frontend/cplusplus/c/naming-lint.cpp); not in the decl cache key */
    int emit; /* generate code (codegen/): 1 = assembly text to outfd, 2 = object into obj */
    int opt; /* -O level for code generation: 0 (default, -O0), 1 (-O1, -Og, -O), 2 (-O2, -Os, -Oz),
				   3 (-O3 and above, -Ofast); doc/OPTIMIZATION.md */
    int minimum_size; /* -Oz: no instruction that only saves time */
    Optimizations
        optimize; /* what the level and the -f options turn on (CC_OPTIMIZATIONS) */
    VirAids vir_aid; /* -fvir-*: the developer's aids */
    int wrapv; /* -fwrapv, -fno-strict-overflow: signed overflow wraps (VIR sets no nsw) */
    int pointers_wrap; /* -fwrapv-pointer, -fwrapv: so does an address */
    /* a loop whose condition is not constant may be taken to end (C11, C++; -f[no-]finite-loops) */
    int finite_loops;
    uint32_t function_alignment; /* -falign-functions=N; 0: the target's */
    /* 1 -ffunction-sections, 2 -fdata-sections (ELF), 4 a `used` symbol's section is retained (-flto's units: the
       link drops the sections that nothing reaches) */
    int sections;
    int debug;       /* -g: DWARF line tables (ELF, COFF) */
    int dbg_version; /* -gdwarf-N: 2..5; 0 the target's default (Windows 4, else 5) */
    int cfi; /* -fasynchronous-unwind-tables: .cfi_* (ELF), .eh_frame from the assembler */
    int eh; /* exceptions (C++ unless -fno-exceptions, C with -fexceptions; x86-64 ELF, cfi): cleanup
				   variables run when an exception unwinds their scope (landing pads, .gcc_except_table);
				   ast_builder_exceptions_ready makes the run-time symbols they need */
    int ms_eh; /* x86_64-pc-windows-msvc, C++ exceptions on (doc/PLAN-msvc.md, "Exceptions on the MSVC ABI") */
    int rtti; /* C++: -frtti (clang's default): the type_info objects of [abi:rtti] and the virtual tables' pointers to them */
    int no_exceptions;     /* C++: -fno-exceptions */
    int ignore_exceptions; /* C++: -fignore-exceptions, and WebAssembly without -fwasm-exceptions: try and throw are accepted, nothing unwinds */
    int no_seh; /* Windows: -fno-asynchronous-unwind-tables without -funwind-tables: no .seh_* (no .pdata/.xdata) */
    const char *dbg_dir,
        *dbg_name; /* the compilation directory and the main file, as named */
    const char *fail_walk; /* -fvcc-fail-walk=NAME (tests), or null */
    TlsModel tlsmodel;     /* -ftls-model= */
    int pic; /* ELF: 0 none (-fno-pic), 1 PIE (-fpie, the hosted default), 2 PIC (-fpic) */
    /* ELF: -fvisibility=: the STV_* of a definition without a visibility attribute or #pragma GCC
       visibility (declarations keep STV_DEFAULT, as clang); C++: -fvisibility-inlines-hidden */
    int default_visibility, inlines_hidden;
    int merge_constants; /* C++: -fmerge-all-constants */
    /* x86-64 hardening, as clang (the kernel): xcf bits 1 -fcf-protection=branch (endbr64, IBT
	   note), 2 -mfunction-return=thunk-extern, 4 -mretpoline-external-thunk, 8
	   -mindirect-branch-cs-prefix; -fpatchable-function-entry=N,M; -fstack-protector (1),
	   -strong (2), -all (3) with its guard (sp_gs: %gs, sp_sym: the symbol, else %fs:40);
	   -ftrivial-auto-var-init=zero (every target) */
    int xcf, pfe_n, pfe_m, sprot, sp_gs, autozero;
    const char *sp_sym;
    /* arm64's guard: global __stack_chk_guard, or with sp_sysreg the word at sp_off from the
       system register sp_reg (-mstack-protector-guard=sysreg: the kernel's sp_el0) */
    int sp_sysreg, sp_off;
    const char *sp_reg;
    int nthreads; /* emitter threads (0: 1) */
    struct obj::ElfObj
        *obj; /* emit == 2: the object (reset first; the caller finishes it) */
    struct as::Context
        *as; /* emit == 2: the assembler bound to obj (one per thread) */
    /* -flto: the object holds the unit in place of its code, and this, for the link to compile it by
       (codegen/link-unit.h); null: code */
    const common::Buffer *link_job;
    /* ... and a hash of what in it says how to compile, not what */
    uint64_t link_options;
};

/* the model of a thread-local variable, as clang chooses it: asked (its
   tls_model), else -ftls-model=, where that is stronger than the default */
inline TlsModel tls_model_choose(const Options &options, TlsModel asked,
                                 bool is_defined_here)
{
    TlsModel model =
        is_defined_here ? TlsModel::LocalExec : TlsModel::InitialExec;
    if (options.pic == 2)
        model = TlsModel::GlobalDynamic;
    return std::max(model, asked != TlsModel::None ? asked : options.tlsmodel);
}
/* ... for FunctionBuilder::thread_address and the walk: 0 local-exec, 1
   initial-exec, 2 general dynamic */
inline int tls_address_way(TlsModel model)
{
    if (model == TlsModel::LocalExec)
        return 0;
    return model == TlsModel::InitialExec ? 1 : 2;
}

void builtin_disable(uint64_t *bits, const char *name);
/* whether a function `name` is the library's: no -fno-builtin and no
   -fno-builtin-NAME */
bool builtin_is_enabled(const Options *o, const char *name, size_t length);

struct Unit;

/* generates code for an analysed TU; returns the number of errors (codegen_unit_emit) */
using UnitEmit = int(Unit *c, const Options *o);

/* parse and analyse the whole TU and, when o->emit is set and it has no error, call emit;
   returns the number of errors */
int translation_unit_run(pp::Context *p, const Options *o, UnitEmit *emit);
/* the declaration cache's counters (all TUs of the process) */
void declaration_cache_statistics_format(char *buf, size_t n);
/* lazy bodies kept and parsed so far (all TUs of the process) */
void lazy_body_statistics(char *buf, size_t n);
/* VCC_DRCOV: header-cache hits that start and end at file-scope declaration boundaries */
void replay_coverage_statistics(char *buf, size_t n);
/* VCC_DR / VCC_DRREC: per-region declaration replay (frontend/cplusplus/c/replay.cpp) */
void replay_statistics(char *buf, size_t n);

/* the tables of names that every compile of a process has are made, once: a
   process that forks a child for each compile makes them before */
void tables_ready();

} // namespace cc
#endif
