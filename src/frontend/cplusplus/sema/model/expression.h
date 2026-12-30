/*
 * expression.h: [expr] the semantic model's expressions (doc/PLAN-sema.md).
 */
#pragma once

#include "constant-value.h"
#include "handle.h"
#include "location.h"
#include "type-trait.h"
#include "type.h"
#include "iterator.h"

namespace cplusplus::sema
{

class Class;

class Declaration;
class Function;
class DataMember;
class ExpressionNode;
class Label;
class Statement;
class Scope;
struct LookupPoint;
struct FunctionParameters;

/* [expr.prim.id.qual]/1: a nested-name-specifier as written: how many
   names it has, and whether it begins with the global :: (the mangling of
   an unresolved name keeps them, [impl.clang]) */
struct WrittenQualifier {
    uint8_t levels = 0;
    bool global = false;
    /* the template arguments written in the last name (the others are
       default arguments) */
    uint8_t arguments = 0xff;
    /* (one that names its type otherwise, by a typedef-name) */
    static constexpr uint8_t Unnamed = 0xff;
};

/* [temp.alias]/2, [impl.clang]: the alias that a nested-name-specifier names
   its innermost dependent type by, which the mangling of an unresolved name
   keeps: a typedef-name (Name(0): none), or the template-id of an alias
   template as written */
struct WrittenAlias {
    Name name{0};
    Optional<SpecializationIndex> template_id;
    /* how many names are written after it */
    uint8_t members = 0;
    explicit operator bool() const
    {
        return template_id || !(name == Name(0));
    }
};

/* [basic.lval]/1: "Every expression belongs to exactly one of the
   fundamental classifications in this taxonomy: lvalue, xvalue, or
   prvalue." */
enum class ValueCategory : uint8_t { Lvalue, Xvalue, Prvalue };

/* the expressions the model has, by their form */
enum class ExpressionKind : uint8_t {
    Literal,        /* [expr.prim.literal] */
    StringLiteral,  /* [lex.string]: an lvalue, "array of n const" of its
                       character type */
    Name,           /* [expr.prim.id.unqual]: an id-expression naming a
                       variable or a function, an lvalue */
    LvalueToRvalue, /* [conv.lval]: a glvalue's value, a prvalue */
    Call,           /* [expr.call]: a call of a named function */
    MemberCall,     /* [expr.call]/2: a call of a non-static member function
                       for an object, its address the first of the
                       arguments ([class.this]/1) */
    This,           /* [expr.prim.this]/2: the object a non-static member
                       function is called for, a prvalue pointer */
    IndirectCall,   /* [expr.call]/1: a call through a prvalue of function
                       pointer type */
    Conversion,     /* [conv]: a prvalue converted to another type, a
                       prvalue */
    AddressOf,      /* [expr.unary.op]/3: & of an lvalue, a prvalue */
    Indirection,    /* [expr.unary.op]/1: * of a pointer, an lvalue */
    Binary,         /* [expr.mul] to [expr.or]: a binary operator of
                       arithmetic operands, a prvalue */
    Unary,          /* [expr.unary.op]/7-/10: +, -, ! or ~ of an arithmetic
                       operand, a prvalue */
    Assignment,     /* [expr.ass]: the left operand's object given a value,
                       the left operand (an lvalue) */
    Assigned,       /* [expr.ass]/6: in E1 op= E2's value, E1's value (E1
                       evaluated once, by its Assignment), a prvalue;
                       a trait's declval operand, of any category */
    TypeTrait,      /* [ext:clang_type_traits]: a constant, a prvalue */
    ConstantProbe,  /* [impl.clang]: __builtin_constant_p, an int prvalue
                        that is no literal ([conv.ptr]/1), of an operand
                        probed again where it is constant-evaluated */
    BitCast,        /* [ext:clang_bit_cast]: a prvalue whose object
                        representation is the operand()'s, a prvalue or the
                        glvalue of a class or an array */
    OffsetOf,       /* [ext:gnu_offsetof]: a std::size_t constant, a prvalue,
                        of the unevaluated operand(), the subobject
                        designated in a DeclaredValue */
    Constant,       /* [expr.const]/13: what an immediate invocation came
                        to, in its place, of its type and category
                        (constant(): ConstantMemory's; the call is its
                        operand(), which nothing evaluates again) */
    Noexcept,       /* [expr.unary.noexcept]: a bool constant, a prvalue,
                       of an unevaluated operand */
    Enumerator,     /* [expr.prim.id.unqual]/2: an id-expression naming an
                       enumerator, a prvalue ([dcl.enum]/2: a constant) */
    Member,         /* [expr.ref]: a non-static data member of the object a
                       glvalue designates, an lvalue or an xvalue */
    MemberAddress,  /* [expr.unary.op]/3: &C::m, a non-static member's, a
                       prvalue of pointer-to-member type (declaration():
                       the member) */
    MemberPointerAccess, /* [expr.mptr.oper]/2: E1.*E2 (left() the object, a
                       glvalue of the pointer's class; right() the
                       pointer): a data member's lvalue or xvalue; of a
                       member function a prvalue of its function type,
                       which only an IndirectCall's callee is (/6) */
    SizeOf,              /* [expr.sizeof], [expr.alignof]: a std::size_t
                       constant, a prvalue, of a type-id or an unevaluated
                       operand */
    Construct,       /* [class.ctor]/2, [dcl.init]/17.6.2: a constructor's call
                       for the object the prvalue initializes, a prvalue
                       of class type (called(), arguments()) */
    Aggregate,       /* [dcl.init.aggr]: an aggregate's object
                       initialized from a braced-init-list, a prvalue of
                       its type: each element's initializer, in order
                       (arguments(); the omitted ones' default member
                       initializer or empty initializer list's): a
                       class's direct bases, then its non-static data
                       members; of an array, the last one initializes
                       every element from its place on */
    Materialize,     /* [conv.rval]: a prvalue made into a temporary
                       object, which it initializes, an xvalue (the
                       operand() is the prvalue) */
    ValueInitialize, /* [dcl.init]/8.2: an object of a class without a
                        user-provided default constructor zero-initialized
                        and then default-initialized, a prvalue of the
                        class; an array of scalars zero-initialized */
    BracedList,      /* [dcl.init]/1: a braced-init-list not yet given to
                        an object: its clauses, each an expression, a
                        BracedList or a Designated (arguments()); of type
                        void, or the dependent type when a clause is
                        type-dependent */
    Designated,      /* [dcl.init.aggr]/3.1: a BracedList's clause with a
                        designator (designator(), operand()) */
    Logical,         /* [expr.log.and], [expr.log.or]: && or || of two bool
                        prvalues, the right evaluated only when the left
                        does not decide, a bool prvalue */
    Comma,           /* [expr.comma]: the left a discarded-value
                        expression, then the right, whose type and category
                        it has */
    Await,           /* [expr.await]/3-/5: of arguments() o, await-ready (a
                        bool), await-suspend and await-resume, whose type
                        and category it has; what they and the coroutine's
                        promise and handle name are DeclaredValues */
    Conditional,     /* [expr.cond]: one of two operands of one type and
                        category, chosen by a bool prvalue */
    PostIncrement,   /* [expr.post.incr]: E++ or E--, the prvalue of E's
                        value before the Assignment (the operand()) that
                        adds or subtracts 1 */
    StatementExpression, /* [ext:gnu_statement_expressions]: body(), a block
                            whose last statement, an expression-statement
                            of a prvalue, is its value (of another last
                            statement: none, of type void) */
    VectorElement,       /* [ext:gnu_vector_size]: a lane of a vector:
                     left() the vector, a glvalue, right() the lane's
                     index, a prvalue of integral type; of the vector's
                     category */
    VectorOperation,     /* [ext:gnu_vector_size]: an operation on the
                     lanes of vectors that no operator writes
                     (vector_operator(), arguments()), a prvalue */
    LabelAddress,        /* [ext:gnu_labels_as_values]: && of the label(), a
                     prvalue of type void * */
    BlockLiteral,        /* [ext:clang_blocks]: ^{ ... }, of the closure
                     object operand(), a prvalue of block pointer type */
    /* [temp.dep.expr], [temp.dep.constexpr]: what a template's definition
       cannot decide, kept for its instantiation to make again
       ([temp.inst]) */
    TemplateParameterValue, /* [temp.param]/8: a non-type template
                               parameter's name, a prvalue of its type
                               (value-dependent) */
    /* [expr.prim.lambda]: a lambda-expression in a template, whose closure
       type each instantiation makes its own of */
    Lambda,
    Dependent,          /* an operation one of whose operands is
                               type-dependent: its form, operator and
                               operands (dependent_form(), operands()),
                               of the type the operation's result has when
                               that is known (a cast's), else of the
                               dependent type */
    UnresolvedName,     /* [temp.dep.candidate]: an unqualified name
                               called with dependent arguments, looked up
                               again (and by ADL) at instantiation from
                               the scope it was written in */
    DependentMember,    /* [temp.dep.expr]/5: E1.name or E1->name of a
                               type-dependent E1 */
    DependentScopeName, /* [temp.dep.expr]/3: Q::name, the
                               nested-name-specifier's type Q dependent
                               (unresolved_name(), scoped_qualifier()) */
    Property,           /* [ext:microsoft_declspec]: a property named
                               (declaration()) of the object operand(0), its
                               subscripts the operands after it: an lvalue a
                               use turns into its get= or put= call; kept
                               only in a template's Dependent operations */
    OverloadSet,        /* [over.over]: an id-expression naming several
                               functions or function templates (or a
                               template-id of these), & before it or not:
                               one is chosen by the target type; it is an
                               operand of a conversion alone (overloads(),
                               overload_arguments(), overload_address()) */
    VariableTemplateId, /* [temp.names]: a variable template's
                               template-id with a dependent argument
                               (written_variable(): the written
                               specialization), the specialization's
                               variable at instantiation */
    Requires,           /* [expr.prim.req]: a requires-expression
                               with a dependent requirement, a bool
                               prvalue at instantiation (operands(): its
                               Requirements; requirement_parameters()) */
    Requirement,        /* [expr.prim.req]/1: one requirement
                               of a Requires (requirement_kind()) */
    New,                /* [expr.new]: a pointer to the object made, or to the
                    first element of the array (new_form(), element_count(),
                    object_initializer(), operands()) */
    Delete,             /* [expr.delete]: a void prvalue (delete_form(),
                    operand(), deallocation_function()) */
    Destroy,            /* [expr.prim.id.dtor], [class.dtor]: a destructor, or a
                    pseudo-destructor, called by its name for the
                    operand(), a void prvalue (destroyed_type()) */
    Throw,              /* [expr.throw]: a void prvalue; its exception object's
                    initializer is thrown(), none rethrows */
    TypeId,             /* [expr.typeid]: an lvalue of const std::type_info
                    (identified_type(), or of a polymorphic object the
                    identified_object()) */
    DynamicCast,        /* [expr.dynamic.cast]/6: a cast the operand's dynamic
                    type decides, a pointer or a glvalue */
    Caught,             /* [except.throw]/3: in a handler, the exception object
                    (or the pointer itself, of a handler of pointer
                    type), an lvalue */
    ArrayElement,       /* [class.copy.ctor]/14.1: the element of operand(),
                    an array glvalue, at the index of an elementwise
                    initialization or assignment around it (element_loop():
                    how many of them are in between), of its category */
    Elementwise,        /* [class.copy.assign]/12: right() evaluated for each
                    element of left(), an array glvalue, a void prvalue */
    VariableBound,      /* [ext:clang_vla] operand() the bound of a variable
                       length array, evaluated and kept, a void prvalue */
    VariableSize,       /* [ext:clang_vla] sizeof of the variably sized
                       measured_type(), a std::size_t prvalue */
    Forwarded,          /* [class.inhctor.init], [expr.prim.lambda.closure]/7:
                    the parameter object operand() names, passed on as the
                    parameter it initializes, no copy: a prvalue */
};

/* [basic.stc.dynamic.deallocation]/3: the parameters after the first of a
   usual deallocation function, "a parameter of type
   std::destroying_delete_t", "std::size_t" and "std::align_val_t", each
   optional and in that order */
struct UsualParameters {
    bool destroying : 1 = false;
    bool sized : 1 = false;
    bool aligned : 1 = false;
};

/* [expr.new]: what a New is beyond its operands.  Its operands are the
   element count, the initializer of the object, and the new-placement's
   arguments, in that order; of a dependent one (made again at
   instantiation) the new-initializer's clauses come last, unconverted */
enum class NewInitializerForm : uint8_t { None, Parenthesized, Braced };
struct NewForm {
    /* the number of the new-placement's arguments */
    uint8_t placement = 0;
    NewInitializerForm written : 2 = NewInitializerForm::None;
    /* /28: the deallocation function is not a usual one: it takes the
       new-placement's arguments */
    bool placement_deallocation : 1 = false;
    /* ... it is one, with these parameters (never a destroying one's) */
    bool deallocation_sized : 1 = false;
    bool deallocation_aligned : 1 = false;
    bool counted : 1 = false;
    /* (in a template) T[] is allocated, the initializer has its elements */
    bool unbounded : 1 = false;
    bool initialized : 1 = false;
    bool dependent : 1 = false;
    /* /12: begun with the unary :: */
    bool global : 1 = false;
    /* [new.delete.placement]: the allocation function does nothing: the
       object is made where the argument points, never null */
    bool reserved : 1 = false;
    /* /23: the allocation function is non-throwing: a null result makes no
       object */
    bool may_be_null : 1 = false;
    /* /24: a deallocation function to call when the initialization
       throws */
    bool deallocated : 1 = false;
    /* /15, [abi:array-cookies]: the count is kept before the elements */
    bool cookie : 1 = false;
    /* the allocation function is a replaceable global one */
    bool replaceable : 1 = false;
};

/* [expr.delete]: what a Delete is beyond its operand */
struct DeleteForm {
    UsualParameters usual = {};
    bool array : 1 = false;
    bool global : 1 = false;
    bool dependent : 1 = false;
    bool cookie : 1 = false;
    /* /3: the object is destroyed by its dynamic type's destructor, which
       deallocates too */
    bool virtual_ : 1 = false;
    /* the deallocation function is a replaceable global one */
    bool replaceable : 1 = false;
};

/* [expr.prim.req]/1: "requirement: simple-requirement
   type-requirement compound-requirement nested-requirement" */
enum class RequirementKind : uint8_t {
    Simple,   /* its expression, valid */
    Type,     /* requirement_type(), valid */
    Compound, /* its expression valid, noexcept and its type constrained */
    Nested,   /* its constraint-expression, satisfied */
};

/* the operations a Dependent expression keeps, each made again at
   instantiation by the rule that makes it ([temp.inst]) */
enum class DependentForm : uint8_t {
    Binary,      /* operands[0] op operands[1], `op` a BinaryOperator */
    Unary,       /* op operands[0], `op` a UnaryOperator */
    AddressOf,   /* &operands[0] */
    Indirection, /* *operands[0]; `op` 1: what operands[0]-> names */
    Assignment,  /* operands[0] = operands[1]; `op` a BinaryOperator + 1 of
                    a compound assignment, 0 of = */
    Increment,   /* ++, --: `op` bit 0 decrement, bit 1 postfix */
    Logical,     /* && (op 1) or || (op 0) */
    Comma,
    Conditional,   /* operands[0] ? operands[1] : operands[2] */
    Call,          /* operands[0] the callee, then the arguments */
    Subscript,     /* operands[0][operands[1]] */
    MemberPointer, /* operands[0].*operands[1]; `op` 1 for ->* */
    Cast,          /* (T) operands[0] and the named casts: `op` the
                    WrittenCast, T the expression's type */
    Construct,     /* T(operands...) or T{operands...}: `op` a
                    DependentConstruct */
    Initialize,    /* (in a statement) operands[0] given to an object of the
                    expression's type ([dcl.init]) */
    Expansion,     /* [temp.variadic]/5: operands[0]..., in a list */
    Fold,          /* [expr.prim.fold]: operands[0] the pattern, operands[1] a
                    binary fold's other operand; `op` a FoldOperator */
    VaArg,         /* [ext:gnu_va_arg]: __builtin_va_arg(operands[0], T), T
                      the expression's type */
    PackIndex,     /* [ext:clang_pack_indexing]: operands[0]...[operands[1]],
                      operands[0] naming the pack */
    Suspend,       /* [expr.await], [expr.yield], [stmt.return.coroutine]:
                      the operand of the CoroutineKeyword `op`, none of a
                      co_return without one */
    GenericSelection,   /* [ext:clang_generic_selection]: operands the
                           GenericAssociations; the expression's type is the
                           controlling expression's, which with `op` 1 is
                           the last operand */
    GenericAssociation, /* operands[0] for the expression's type; `op` 1:
                           default's */
    DeducedNew, /* [dcl.type.auto.deduct]: operands[0] the New of a type whose
                   placeholder is deduced from a dependent initializer */
};

enum class CoroutineKeyword : uint8_t { Await, Yield, Return };

/* [dcl.fct.def.coroutine], [expr.await]/3: what a DeclaredValue stands for in
   the calls a coroutine makes: the promise p, the awaiter e, the address of
   the coroutine's frame (h's) and its size, *this and the parameter
   `number` or its copy, and the result of get_return_object() */
struct CoroutineValue {
    enum class Kind : uint8_t {
        None,
        Promise,
        Awaiter,
        Frame,
        Size,
        This,
        Parameter,
        ReturnObject
    };
    Kind kind = Kind::None;
    uint32_t number = 0;
};

/* [expr.prim.fold]/1: a fold-operator, the operation of `form` and `op`,
   and whether the fold is a left one ((... op pattern)) */
struct FoldOperator {
    DependentForm form{};
    uint8_t op = 0;
    bool left = false;
    constexpr uint8_t packed() const
    {
        uint8_t group = 0;
        if (form == DependentForm::Assignment)
            group = 1;
        else if (form == DependentForm::Logical)
            group = 2;
        else if (form == DependentForm::Comma)
            group = 3;
        /* (beside the two logical ones) */
        uint32_t which = op;
        if (form == DependentForm::MemberPointer) {
            group = 2;
            which += 2;
        }
        return static_cast<uint8_t>(uint32_t{left} << 7 | uint32_t{group} << 5 |
                                    which);
    }
    static constexpr FoldOperator unpacked(uint8_t packed)
    {
        FoldOperator made{.op = static_cast<uint8_t>(packed & 31),
                          .left = packed >> 7 != 0};
        switch (packed >> 5 & 3) {
        case 1:
            made.form = DependentForm::Assignment;
            break;
        case 2:
            made.form = DependentForm::Logical;
            if (made.op > 1) {
                made.form = DependentForm::MemberPointer;
                made.op = static_cast<uint8_t>(made.op - 2);
            }
            break;
        case 3:
            made.form = DependentForm::Comma;
            break;
        default:
            break;
        }
        return made;
    }
};

/* how the callee of a dependent call is written: [basic.lookup.argdep]/1
   looks nothing up by the arguments of (f)(a), nor does its instantiation */
enum class DependentCallee : uint8_t { Plain, ParenthesizedName };

/* how a dependent T(operands...) is written, or that it initializes a base
   class subobject ([class.base.init]) */
enum class DependentConstruct : uint8_t {
    Parenthesized,
    Braced,
    Subobject,
    BracedSubobject,
    DecayCopy, /* P0849R8 (C++23): auto(x), of a dependent type */
    BracedDecayCopy,
    Cast /* [expr.type.conv]: T(args), not the initializer of an entity */
};

/* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: what a
   VectorOperation makes of its operands: a lane of the result from the same
   lane of each, of vectors of one number of lanes or of scalars, but where
   it says otherwise */
enum class VectorOperator : uint8_t {
    Convert, /* the lane converted to the result's element type */
    Shuffle, /* the lanes of the first two operands that the literals after
                them number, -1 any one ([ext:clang_builtin_functions]) */
    Swizzle, /* the same, written as components: v.xy, no place to assign */
    Select,  /* the second operand's lane where the first's is not 0, else
                the third's */
    Logical, /* the operand, the lanes of && or || as a mask; a constant
                expression's are 1 or 0 instead ([impl.clang]) */
    Minimum,
    Maximum,
    Absolute,
    AddSaturated,
    SubtractSaturated,
    MultiplyAdd,
    SquareRoot,
    FunnelLeft,
    FunnelRight,
    PopulationCount,
    BitReverse,
    LeadingZeros, /* of 0 the second operand's lane, if there is one */
    TrailingZeros,
    /* one scalar from all the lanes of the operand */
    ReduceAdd,
    ReduceMultiply,
    ReduceAnd,
    ReduceOr,
    ReduceXor,
    ReduceMinimum,
    ReduceMaximum,
    /* the C math library's function of each floating-point lane (in this
       order, which the lowering's names follow) */
    Floor,
    Ceiling,
    Truncate,
    RoundToInteger,
    NearbyInteger,
    Round,
    RoundEven,
    Sine,
    Cosine,
    Tangent,
    ArcSine,
    ArcCosine,
    ArcTangent,
    HyperbolicSine,
    HyperbolicCosine,
    HyperbolicTangent,
    Exponential,
    ExponentialBase2,
    ExponentialBase10,
    Logarithm,
    LogarithmBase2,
    LogarithmBase10,
    Power,
    ArcTangentOfQuotient,
    Remainder,
    CopySign,
    MaximumNumber,
    MinimumNumber,
    /* (IEEE 754-2019's, a NaN operand making the result one) */
    IeeeMaximum,
    IeeeMinimum,
    Canonicalize,
};

/* [lex.literal]: which kind of literal a Literal was written as (an
   integer-literal alone may be a null pointer constant, [conv.ptr]/1) */
enum class LiteralCategory : uint8_t {
    Integer,
    Character,
    Boolean,
    Floating,
    Pointer,
    Initialized, /* [dcl.init]/8: no literal: T() of scalar type T */
};

/* [lex.string]/12: a string-literal's code units without the '\0'
   appended to them, a run of those the lexer keeps for the translation
   unit */
struct StringUnits {
    uint32_t first;
    uint32_t count;
};

/* [expr.unary.op]/7-/10: the arithmetic unary operators */
enum class UnaryOperator : uint8_t {
    Plus,
    Minus,
    Not,
    Complement, /* of a complex value, its conjugate ([ext:gnu_complex]) */
    /* [ext:gnu_complex] __real__ and __imag__: a part of a complex value,
       of the operand's category; of a real one, itself, or zero */
    Real,
    Imag,
};

/* [expr.mul], [expr.add], [expr.shift], [expr.rel], [expr.eq],
   [expr.bit.and], [expr.xor], [expr.or]: the binary operators the model
   has */
enum class BinaryOperator : uint8_t {
    Multiply,
    Divide,
    Remainder,
    Add,
    Subtract,
    ShiftLeft,
    ShiftRight,
    Less,
    Greater,
    LessEqual,
    GreaterEqual,
    Equal,
    NotEqual,
    BitAnd,
    BitXor,
    BitOr,
    ThreeWay, /* [expr.spaceship] */
};

/* how a conversion was written: none (implicit), or the cast that wrote
   it ([expr.cast], [expr.type.conv], [expr.static.cast],
   [expr.reinterpret.cast]) */
enum class WrittenCast : uint8_t {
    Implicit,
    Notation,   /* ( T ) e */
    Functional, /* T ( e ) */
    Braced,     /* T { e }, or T { }, of a scalar in a template: around what
                   initializes it, for the symbol it is part of */
    Static,
    Reinterpret,
    Dynamic, /* (of a dependent cast alone) */
    Const,
    ConvertVector, /* [ext:clang_convertvector], of a Dependent alone */
};

/* [conv]: the standard conversions the model has, besides [conv.lval] */
enum class ConversionKind : uint8_t {
    NullPointer,     /* [conv.ptr]/1: a null pointer constant to a pointer */
    PointerToVoid,   /* [conv.ptr]/2: "pointer to cv T" to "pointer to cv
                      void", with [conv.qual] after it */
    Qualification,   /* [conv.qual]: cv-qualifiers added below the top */
    Identity,        /* [expr.static.cast]/4, [expr.reinterpret.cast]/2:
                           a cast to the operand's own type, its value (an
                           expression of the cast, never a literal) */
    FunctionPointer, /* [conv.fctptr]: "pointer to noexcept function" to
                           "pointer to function" */
    ArrayToPointer,  /* [conv.array]: an array glvalue to a pointer to its
                       first element */
    /* [dcl.init.list]/6: a std::initializer_list's pointer to its array,
       which "has the same lifetime as any other temporary object, except
       that initializing an initializer_list object from the array extends
       the lifetime of the array exactly like binding a reference to a
       temporary" */
    BackingArray,
    FunctionToPointer,  /* [conv.func]: a function lvalue to a pointer to
                          it */
    IntegralPromotion,  /* [conv.prom]: an integer type of lower rank to the
                          type it promotes to */
    Integral,           /* [conv.integral]: an integer type to another */
    Boolean,            /* [conv.bool]: an arithmetic value or pointer to
                          bool, zero false */
    FloatingPromotion,  /* [conv.fpprom]: float to double */
    FloatingConversion, /* [conv.double]: a floating-point type to
                           another */
    FloatingIntegral,   /* [conv.fpint]: a floating-point type to an
                           integer type, or the reverse */
    ToVoid,             /* [expr.static.cast]/6: any expression to cv void,
                           a discarded-value expression */
    /* [class.mi]/7: the direct base of a class that has it as a virtual
       one too, which a DerivedToBase names */
    DerivedToDirectBase,
    DerivedToBase,     /* [conv.ptr]/3: a pointer to a derived class to a
                           pointer to its unambiguous base class (null to
                           null); [expr.ref]/6.2, [dcl.init.ref]/5: a
                           glvalue of a derived class as its base class
                           subobject, a glvalue of the same category */
    BaseToDerived,     /* [expr.static.cast]/2, /11: the reverse, the object
                           the base class subobject is of */
    Pointer,           /* [expr.reinterpret.cast]/6-/8, /11: a pointer to a
                           pointer of another type, or a glvalue as one of
                           another type: the same address */
    PointerFromVoid,   /* [expr.static.cast]/13: "pointer to cv void" to a
                           pointer to an object type, the same address */
    IntegralToPointer, /* [expr.reinterpret.cast]/5 */
    PointerToIntegral, /* [expr.reinterpret.cast]/4 */
    MemberOfBase,      /* [conv.mem]/2: a pointer to member of a base class
                           to one of a class derived from it */
    MemberOfDerived,   /* [expr.static.cast]/12: the reverse */
    VectorBits,        /* [ext:gnu_vector_size]: a vector as another vector
                           type or a scalar of its size, or such a scalar as
                           a vector: the same bytes */
    VectorSplat,       /* [ext:clang_ext_vector_type]: a prvalue of the
                           element type in every lane of a vector */
    ToAtomic,          /* [ext:clang_atomic]: a prvalue of T as one of
                           _Atomic(T), the same value */
    /* [ext:gnu_complex], [impl.clang]: a complex type to another whose
       element is a promotion of its element ([conv.fpprom], [conv.prom]) */
    ComplexPromotion,
    ComplexConversion, /* ... to another: each part converted */
    RealToComplex,     /* a real value as the real part, the imaginary zero */
    ComplexToReal,     /* the real part: only a cast writes it */
};

/* [dcl.init.aggr]/3.1: what a designator names: a member, or
   ([ext:gnu_designated_initializers]) an array's elements `first` to
   `last` */
struct DesignatedElement {
    Name member;
    uint32_t first = 0;
    uint32_t last = 0;
    bool array = false;
    /* its brace-or-equal-initializer is a braced-init-list without the =:
       [dcl.init]/16's direct-initialization */
    bool direct = false;
};

class Expression : public Handle<ExpressionIndex>
{
    SEMA_HANDLE_OPTIONAL(Expression)
    Expression(const Storage &storage, ExpressionIndex record)
        : Handle<ExpressionIndex>(storage, record)
    {
    }
    /* the declaration it names or calls, of the kinds that hold one
       (Name, Call, MemberCall, Construct, Aggregate, Member) */
    Optional<Declaration> declaration() const;
    /* its operands, in the one order of storage/expression-shape.h (none
       of a leaf): the fields, then a call's or dependent operation's
       list */
    /* a dependent auto(x) or auto{x}: of a type deduced at instantiation */
    bool is_decay_copy() const;
    uint32_t operand_count() const;
    Expression operand(uint32_t i) const;
    using Operands = Positions<Expression, Expression, &Expression::operand,
                               &Expression::operand_count>;
    Operands operands() const
    {
        return Operands(*this);
    }
    /* New: its parts (NewForm); an element count of type std::size_t, the
       initializer of the object, or of an array its elements' (none:
       nothing to do); [expr.new]/12: the allocation function, and with
       Delete the deallocation function, where the form has one */
    NewForm new_form() const;
    /* Assigned */
    CoroutineValue coroutine_value() const;
    Optional<Expression> element_count() const;
    Optional<Expression> object_initializer() const;
    /* the number of operands before the new-placement's */
    uint32_t placement_start() const;
    Function allocation_function() const;
    Function deallocation_function() const;
    DeleteForm delete_form() const;
    /* Delete: the type of the object, which the operand of a destroying
       operator delete is converted from */
    Type deleted_type() const;
    /* Destroy: the type its name names, and whether it is dependent */
    Type destroyed_type() const;
    bool destroys_dependent() const;
    /* ... virtually ([class.virtual]/16) */
    bool destroys_virtually() const;
    /* Throw: the exception object's initializer, whose type it has */
    Optional<Expression> thrown() const;
    /* TypeId: the type, or the object whose dynamic type it asks
       ([expr.typeid]/2), or in a template the dependent operand */
    Type identified_type() const;
    Optional<Expression> identified_object() const;
    bool identifies_dynamic_type() const;
    /* ... __uuidof of a dependent operand, not typeid */
    bool identifies_guid() const;
    /* a node `new (context)` just made (context/expression-nodes.h),
       appended to the table */
    Expression(const ExpressionNode *made);
    /* [expr.type]: the expression's type */
    inline Type type() const;
    /* [basic.lval]/1 */
    inline ValueCategory category() const;
    bool is_lvalue() const
    {
        return category() == ValueCategory::Lvalue;
    }
    bool is_prvalue() const
    {
        return category() == ValueCategory::Prvalue;
    }
    inline ExpressionKind kind() const;
    /* Has lowering already tried and failed to fold this expression? */
    bool lowering_nonconstant() const;
    /* [over.match.oper]/2, [expr.ass]/1: a call written as an assignment
       operator, and [expr.sub]/1: a pointer (the left operand) added to an
       integer written before it: its right operand is evaluated first */
    bool right_first() const;
    /* an Assignment written as a call of the assignment operator */
    bool is_assigning_call() const;
    /* where it was written */
    inline Location where() const;
    /* [expr.prim.literal]: an integer literal's value */
    ConstantValue value() const;
    /* a Constant's value: a scalar's, a ConstantAddress of a pointer or a
       glvalue, of a class the block that keeps its object */
    ConstantValue constant() const;
    /* [expr.prim.paren]: how many parentheses it is written in */
    uint32_t parentheses() const;
    /* [temp.deduct.type]/8: a non-type template parameter's name alone, `i`,
       which its value is deduced from ([impl.clang]: `(i)` is not) */
    bool is_parameter_alone() const
    {
        return kind() == ExpressionKind::TemplateParameterValue &&
               parentheses() == 0;
    }
    /* a TypeTrait's keyword (TypeTraitKeyword's spelling) and the types
       it asks about, one or two */
    TypeTraitKind trait() const;
    uint32_t trait_arity() const;
    Type trait_argument(uint32_t i) const;
    /* __array_extent's dimension, where it is value-dependent */
    Optional<Expression> trait_operand() const;
    /* [lex.literal]: a Literal's kind */
    LiteralCategory literal_category() const;
    /* [lex.string]: a StringLiteral's code units */
    StringUnits string_units() const;
    /* SizeOf: an alignof; the unevaluated operand of an expression's
       (none of a type-id's); the type measured */
    bool measures_alignment() const;
    /* [ext:gnu_alignof_expression] written __alignof__, which clang
       mangles as its own */
    bool spelled_vendor_alignof() const;
    /* [expr.sizeof]/5: sizeof..., of the pack `measured_type` or
       `measured_operand` names */
    bool counts_pack() const;
    /* ... of a pack an enclosing template's arguments made known, kept for
       the symbols that name it ([impl.clang]) */
    bool counted_pack() const;
    /* ... of a pack such arguments gave elements that are expansions still
       (an alias template's, named with the pack of another template): those
       elements, instead of what was measured */
    Optional<SpecializationIndex> captured_pack() const;
    Optional<Expression> measured_operand() const;
    /* a StatementExpression's block; a LabelAddress's label */
    Statement body() const;
    Label label() const;
    Type measured_type() const;
    /* [conv.ptr]/1: "A null pointer constant is an integer literal with
       value zero or a prvalue of type std::nullptr_t" */
    bool is_null_pointer_constant() const;
    /* [expr.prim.id.unqual]/2: the variable a Name designates */
    Declaration named() const;
    /* [conv.lval]: the glvalue an LvalueToRvalue converts; [conv]: the
       operand a Conversion converts; [expr.unary.op]: the operand of &, *
       or a Unary; [expr.unary.noexcept]: noexcept's; [conv.rval]: the
       prvalue a Materialize makes an object of */
    Expression operand() const;
    /* what is written in the Conversions around it */
    Expression without_conversions() const;
    /* [ext:clang_musttail]: a returned expression without what converts
       its value: the tail call */
    Expression returned_call() const;
    /* [expr.call]: a call, of whatever callee (a function named, a member
       function for an object, a pointer's): the view of consumers that
       need no more than the call (arguments(), its result) */
    bool is_call() const
    {
        return kind() == ExpressionKind::Call ||
               kind() == ExpressionKind::MemberCall ||
               kind() == ExpressionKind::IndirectCall;
    }
    /* Member: the object expression (of E1->E2, *E1), the member, and
       whether it was written with -> */
    Expression object() const;
    DataMember accessed_member() const;
    /* [ext:gnu_offsetof]: the DeclaredValue an offsetof's designator
       starts from */
    Expression designated_object() const;
    /* ... a MemberPointerAccess with ->* */
    bool through_arrow() const;
    /* [conv]: a Conversion's conversion */
    ConversionKind conversion() const;
    /* a Conversion a cast wrote, and which ([expr.cast],
       [expr.static.cast]) */
    bool is_explicit() const
    {
        return written_cast() != WrittenCast::Implicit;
    }
    /* a glvalue Conversion no cast wrote: an entity moved from, or the
       result of std::move and its like, a function's */
    bool is_moved() const
    {
        return conversion() == ConversionKind::Identity && !is_explicit();
    }
    WrittenCast written_cast() const;
    /* a Unary's operator (its operand is operand()) */
    UnaryOperator unary_operator() const;
    /* a Binary's operator and its operands (after the usual arithmetic
       conversions, or for a shift the integral promotions) */
    BinaryOperator binary_operator() const;
    /* [temp.dep.expr]: a type-dependent expression (of a dependent
       type) */
    /* a Lambda's closure type */
    Class lambda_type() const;
    bool is_type_dependent() const
    {
        /* (a cast to a reference whose operand's type decides what it is:
           no other expression has a reference type, [expr.type]/1) */
        return type().is_dependent() || type().as_reference();
    }
    /* a <=>'s value of operands that are not ordered */
    int8_t unordered_value() const;
    /* [temp.dep.constexpr]: a value-dependent expression: a template
       parameter's value, or an expression made of one or of a
       type-dependent expression (a walk of its operands) */
    bool is_value_dependent() const;
    /* [temp.over.link]/5: an expression "involving a template parameter",
       whether its type or value depends on it or not (a walk of its
       operands, unevaluated ones too) */
    bool involves_template_parameter() const;
    /* a function it calls has a value-dependent exception specification */
    bool has_dependent_exception() const;
    /* a TemplateParameterValue's parameter */
    TemplateParameterPosition template_parameter() const;
    /* ... and whether the parameter is of reference type (type() is then
       the type referred to, [expr.type]/1) */
    bool names_reference_parameter() const;
    /* a Dependent's form, its operator (as DependentForm says), its
       operands */
    inline DependentForm dependent_form() const;
    uint8_t dependent_operator() const;
    /* [temp.dep.candidate]/1: where a Dependent was written: "For the part of
       the lookup using unqualified name lookup, only function declarations
       from the template definition context are found." */
    LookupPoint operator_lookup_point() const;
    /* a DependentMember's or DependentScopeName's name as written, a
       DependentName type */
    Type dependent_named() const;
    /* an UnresolvedName's, DependentMember's or DependentScopeName's name,
       an UnresolvedName's scope it was written in, a DependentMember's
       object and -> */
    Name unresolved_name() const;
    /* [impl.clang]: of an UnresolvedName, no declaration of it is found and
       it names a builtin */
    bool names_builtin() const;
    Scope unresolved_scope() const;
    /* [temp.dep.candidate]: the first declaration made after its
       template's definition */
    DeclarationIndex unresolved_before() const;
    /* [basic.lookup.qual]: the one function that qualified lookup of an
       UnresolvedName or a DependentScopeName found
       (LookupResult::only_function), its call dependent on the arguments
       alone */
    Optional<Function> only_function() const;
    Expression dependent_object() const;
    /* an OverloadSet's functions and function templates, the explicit
       template arguments (the first template's written specialization),
       and whether & was written */
    uint32_t overload_count() const;
    Declaration overload(uint32_t i) const;
    Optional<SpecializationIndex> overload_arguments() const;
    bool overload_address() const;
    /* ... named as a member of an object, no pointer to one is made */
    bool overloads_of_object() const;
    /* a DependentScopeName's nested-name-specifier's type, and the alias
       it is written by */
    Type scoped_qualifier() const;
    WrittenAlias scoped_alias() const;
    /* a VariableTemplateId's template and arguments, as written */
    SpecializationIndex written_variable() const;
    Type written_variable_type() const;
    /* a VariableTemplateId's, an UnresolvedName's, an OverloadSet's or a
       DependentScopeName's nested-name-specifier */
    WrittenQualifier written_qualifier() const;
    /* Requires: its local parameters in order, and the scope that
       declares the named ones as variables */
    FunctionParameters requirement_parameters() const;
    Scope requirement_scope() const;
    /* ... it is written in a parameter-declaration-clause or after it, in
       the declarator's scope */
    bool requirement_in_signature() const;
    /* Requirement: its kind; a type requirement's type; a simple,
       compound or nested one's expression; a compound one's noexcept and
       return-type-requirement (a concept-id whose first argument stands
       for decltype((E)), [expr.prim.req.compound]/1.3) */
    RequirementKind requirement_kind() const;
    /* no one wrote it: what a constrained alias template's use requires */
    bool requirement_implied() const;
    Type requirement_type() const;
    /* a requires-expression of implied requirements alone */
    bool is_implied_requirement() const;
    Expression requirement_expression() const;
    bool requirement_noexcept() const;
    Optional<Expression> requirement_constraint() const;
    bool is_dependent_arrow() const;
    /* a Designated's designator */
    DesignatedElement designator() const;
    /* [ext:clang_vla] of a Comma: the bounds a variably sized type's size
       is measured after, not a comma that was written */
    bool measures_after_bounds() const;
    /* a VectorOperation's operator */
    VectorOperator vector_operator() const;
    /* (a Binary's, a Logical's, a Comma's, a VectorElement's or a
       MemberPointerAccess's operands) */
    /* (an ArrayElement's: the elementwise loops between it and the one it
       is indexed by) */
    uint32_t element_loop() const;
    Expression left() const;
    Expression right() const;
    /* a Logical's operator: && (else ||) */
    bool is_logical_and() const;
    /* a Conditional's condition and its two operands */
    Expression condition() const;
    /* [ext:gnu_conditional_omitted] the operand of a ?: b, evaluated once */
    Optional<Expression> common_operand() const;
    Expression if_true() const;
    Expression if_false() const;
    /* an Assignment's object (an lvalue), the value it is given (of a
       compound assignment, computed from Assigned), and of E1 op= E2 its
       op */
    Expression assigned_object() const;
    Expression assigned_value() const;
    /* the right operand's prvalue, which assigned_value() is computed
       from: [expr.ass]/1, "The right operand is sequenced before the left
       operand" */
    Expression assigned_operand() const;
    Optional<BinaryOperator> compound_operator() const;
    /* the clauses of the braced-init-list a Construct or an Aggregate was
       written with, T{...} */
    Optional<uint32_t> written_clauses() const;
    /* how a Construct was written, T{...}, T(...), (T)e or static_cast<T>(e);
       Implicit when that is not known */
    WrittenCast written_construction() const;
    /* ... and whether of one clause or argument (its others are default
       arguments) */
    bool written_of_one() const;
    /* [expr.call]/1: the function a Call or a MemberCall calls */
    Function called() const;
    /* [expr.call]/2: a MemberCall's object, as a pointer to it (the value
       of `this` in the call, [class.this]/1) */
    Expression object_pointer() const;
    /* [class.virtual]/15: a MemberCall of a qualified-id, not virtual */
    bool is_qualified_call() const;
    /* a Call written __builtin_operator_new or __builtin_operator_delete, which like a
       new-expression's ([expr.new]/13) may be left out */
    bool is_omissible_allocation() const;
    /* [expr.sub]/1: an Indirection that is a subscript of an array */
    bool is_array_element() const;
    /* ... of an array or a pointer */
    bool is_subscript() const;
    /* [expr.sub]/1: ... the array one of its operands is, a glvalue */
    Optional<Expression> subscripted_array() const;
    /* Call, MemberCall: an operator function's, written with the operator;
       of a rewritten or reversed candidate */
    bool written_as_operator() const;
    bool from_rewritten_operator() const;
    /* a Construct's: an implicit conversion, not written */
    bool is_implicit_construction() const;
    /* an Aggregate's: initialized from parentheses */
    bool from_parentheses() const;
    /* ... or a dependent expression's: written T{...} */
    bool is_written_object() const;
    /* [dcl.init.list]/5: an AggregateInitialization of a std::initializer_list
       of two pointers (Microsoft's): its array and the number of elements,
       after which the second one points */
    bool lists_two_pointers() const;
    /* [expr.call]/1: the prvalue of function pointer type an IndirectCall
       calls through, and the function type it points to */
    Expression callee() const;
    FunctionType callee_type() const;
    /* [expr.call]/7: a call's arguments (of a MemberCall, after its
       object), each converted to its parameter's
       type (or passed through the ellipsis, /12), in order */
    uint32_t argument_count() const;
    Expression argument(uint32_t i) const;
    using Arguments = Positions<Expression, Expression, &Expression::argument,
                                &Expression::argument_count>;
    Arguments arguments() const
    {
        return Arguments(*this);
    }
    /* a TypeTrait's types, in order */
    using TraitArguments =
        Positions<Expression, Type, &Expression::trait_argument,
                  &Expression::trait_arity>;
    TraitArguments trait_arguments() const
    {
        return TraitArguments(*this);
    }
};

} // namespace cplusplus::sema
