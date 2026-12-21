/*
 * initialization.h: the rules of [dcl.init] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

struct ConversionSequence;

/* [dcl.init]/15: what copy-initialization initializes: a variable, a
   function's return object or a parameter from a call's argument, which
   names it in the diagnostic when no conversion exists: the
   declarator-id or the callee's identifier as written (its location and
   name are found only for a diagnostic: nothing is looked up on the way
   to success) */
struct InitializedEntity {
    enum class Kind : uint8_t {
        Variable,
        Return,
        Argument,
        Assignment,
        /* a constructor's parameter, of the object `constructed` */
        ConstructorArgument,
        /* [expr.type.conv]/2: the result object of T(expression-list) */
        Temporary
    };
    Kind kind;
    SyntaxElement written;
    /* [temp.inst]: an instantiation's, which has no syntax: where it is
       (when `written` is empty) */
    Optional<Location> place;
    Optional<Class> constructed;
    /* [dcl.init.list]/3.7: a constructor's argument from a list's
       element, whose narrowing is the list's error */
    bool from_list = false;
};

class InitializationRules
{
  public:
    explicit InitializationRules(Context &context) : context(context)
    {
    }
    /* where a diagnostic of the entity is */
    Location entity_place() const
    {
        if (entity.written)
            return context.location(entity.written);
        return *entity.place;
    }
    /* initializing `entity`: what a diagnostic of no conversion names */
    InitializationRules(Context &context, InitializedEntity entity)
        : context(context), entity(entity)
    {
    }
    /* [dcl.init]/15: "The initialization that occurs in the = form of a
       brace-or-equal-initializer or condition, as well as in argument
       passing, function return, ... is called copy-initialization":
       an object of type `destination` from the expression `initializer`;
       the value it is initialized with */
    /* [expr.const]/11: a prvalue that is a constant expression */
    /* (none: a call, whose constant evaluation is not analysed yet) */
    Analysed<bool> is_constant(Expression prvalue);
    /* [expr.const]/11: its value, when it is a constant expression */
    Analysed<Optional<uint64_t>> constant_value(Expression prvalue);
    /* [expr.const]/10: `value` as a converted constant expression of type
       `destination` (none: not a constant expression, the caller says
       so); a narrowing integral conversion or a floating-integral one is
       ill-formed, `what` names the value in the message ("non-type
       template argument") */
    Analysed<Optional<uint64_t>>
    converted_constant(Type destination, Expression value, const char *what);
    Analysed<Expression> copy_initialize(Type destination,
                                         Expression initializer);
    /* [dcl.init.ref]/5: a reference of type `reference` bound to
       `initializer`: the glvalue it refers to */
    Analysed<Expression> bind_to_base(ReferenceType reference,
                                      Expression initializer);
    Analysed<Expression> bind_reference(ReferenceType reference,
                                        Expression initializer);
    /* [expr.call]/7: the parameter of type `parameter` initialized from
       `argument` by the implicit conversion sequence overload resolution
       chose ([over.best.ics]), applied as it was classified */
    Analysed<Expression> convert_argument(Type parameter, Expression argument,
                                          const ConversionSequence &sequence);

    /* [dcl.init]/16: an object of type `destination` from the initializer
       as written (a brace-or-equal-initializer or ( expression-list )).
       (`written` by reference: cl 19.52 /O2 miscompiles the view of a
       by-value SyntaxElement here, doc/UPSTREAM-BUGS.md M1) */
    Analysed<Expression> initialize(Type destination,
                                    const SyntaxElement &written);
    /* [dcl.init]/8: value-initialization, of the model's scalar types
       zero-initialization ([dcl.init]/6.1) */
    Analysed<Expression> value_initialize(Type destination, Location at);
    /* [dcl.init]/17.6.2: an object of class `c` initialized by its
       constructor chosen for these arguments ([over.match.ctor]), or a
       copy of an argument of the class */
    /* (`written` empty and `at` its place: an instantiation's) */
    Analysed<Expression> construct(SyntaxElement written, Location at, Class c,
                                   const ScratchFrame<Expression> &arguments,
                                   bool list_arguments = false);
    Analysed<Expression> construct(SyntaxElement at, Class c,
                                   const ScratchFrame<Expression> &arguments,
                                   bool list_arguments = false)
    {
        return construct(at, context.location(at), c, arguments,
                         list_arguments);
    }
    /* [dcl.init]/7: an object of class `c` default-initialized: the
       default constructor's call, or none when the implicit one runs (or
       nothing does) */
    Analysed<Optional<Expression>> default_initialize(SyntaxElement written,
                                                      Location at, Class c);
    Analysed<Optional<Expression>> default_initialize(SyntaxElement at, Class c)
    {
        return default_initialize(at, context.location(at), c);
    }
    /* [conv.array], [conv.func], [conv.lval]: `e` as a prvalue, an array
       or a function as a pointer */
    Analysed<Expression> pointer_value(Expression e);
    /* [expr.const]: the notes that say why `prvalue`, the initializer of
       a variable of type `declared`, found not to be a constant
       expression, is not one */
    void explain_not_constant(Expression prvalue, Type declared);
    /* [intro.execution]/5: the warnings of clang's on the operations of a
       full-expression whose operands are known: a division by zero, a
       shift count out of range, an overflow ([expr.pre]/4) */
    void check_full_expression(Expression full);

    /* [dcl.init]/16.1: an object initialized from a braced-init-list,
       [dcl.init.list] */
    Analysed<Expression> list_initialize(Type destination, BracedInitList list,
                                         bool copy = false);

  private:
    /* [dcl.init.list]/3: a class's object from the braced-init-list's
       `items` (written at `at`) */
    Analysed<Expression>
    class_list_initialize(Type destination, Class c,
                          const ScratchFrame<SyntaxElement> &items,
                          SyntaxElement at, bool copy);
    /* [dcl.init.aggr]: an aggregate's, the first element already
       analysed when `first` is given */
    Analysed<Expression>
    aggregate_initialize(Class c, const ScratchFrame<SyntaxElement> &items,
                         SyntaxElement at, Optional<Expression> first);
    /* [dcl.init.aggr]/5, /19: a union's: its one element */
    Analysed<Expression>
    union_initialize(Class c, const ScratchFrame<SyntaxElement> &items,
                     SyntaxElement at, Optional<Expression> first);
    /* [dcl.init.aggr]/4.2, /5: the member initialized by the i-th element
       (`analysed` if it is), or, past them, by its default member
       initializer or an empty initializer list */
    Analysed<Expression> aggregate_element(DataMember member,
                                           SyntaxElement item,
                                           Optional<Expression> analysed);
    Analysed<Expression>
    aggregate_member(DataMember member, SyntaxElement at, uint32_t i,
                     const ScratchFrame<SyntaxElement> &items,
                     Optional<Expression> analysed);
    /* [dcl.init.list]/3.9: an object from a list's single element,
       narrowing checked */
    Analysed<Expression> list_element(Type destination, Expression value);
    /* [dcl.init]/16.3, /17.6.3: a parenthesized expression-list */
    Analysed<Expression> direct_initialize(Type destination,
                                           ParenthesizedInitializer list);
    /* [dcl.init.list]/7: a narrowing conversion of `source`, a prvalue,
       to `destination` is an error (clang's, which analysis goes on
       after); refused only where whether `source` is a constant
       expression decides and is not known */
    Checked check_narrowing(Type destination, Expression source);
    /* [dcl.init]/16, clang: "excess elements in scalar initializer", at
       what is initialized */
    [[gnu::cold, gnu::noinline]] Failed excess_elements();
    Analysed<Expression> prvalue(Expression e);
    /* [class.copy.ctor]/14: a prvalue of class type copied from `glvalue` */
    Analysed<Expression> class_copy(Expression glvalue);
    Analysed<Expression> converted_value(Type destination,
                                         Expression initializer);
    /* [conv.ptr]/3, [dcl.init.ref]/4: a conversion from `derived` to its
       base class `base` a program necessitates, at `at` */
    Checked base_conversion(Location at, Class derived, Class base);
    Checked pointer_base_conversion(Expression value, Type destination);
    Analysed<Expression> pointer_conversion(Type declared, PointerType pointer,
                                            Expression initializer);
    /* [dcl.init]/17.9: no standard conversion sequence converts the
       initializer to the destination type, diagnosed as clang does */
    [[gnu::cold, gnu::noinline]] Failed
    incompatible_assignment(Type destination, Expression initializer);
    [[gnu::cold, gnu::noinline]] Failed no_conversion(Type destination,
                                                      Expression initializer);
    [[gnu::cold, gnu::noinline]] void
    function_mismatch(DiagnosticText &message, Type destination, Type source);
    /* [impl.clang] -Wconstant-conversion: a constant initializer whose
       value the integral conversion `converted` changes */
    [[gnu::cold, gnu::noinline]] void warn_changed_value(Type destination,
                                                         Expression initializer,
                                                         Expression converted);
    /* [impl.clang] -Wliteral-conversion: a floating-point literal whose
       value the conversion `converted` changes */
    [[gnu::cold, gnu::noinline]] void
    warn_literal_conversion(Type destination, Expression converted);
    /* [expr.const]: the value of a constant expression, reporting what
       is not analysed yet (or, silent, giving no value for it; or with a
       note at the first operation that has no value, as clang's) */
    enum class Report : uint8_t { Refusals, Nothing, Notes };
    Analysed<Optional<uint64_t>> evaluate(Expression prvalue, Report report);
    bool within_enumeration(Expression conversion, uint64_t operand,
                            Report report);
    Analysed<Optional<uint64_t>>
    refuse(Report report, Location at, const char *subclause, const char *what);
    [[gnu::cold, gnu::noinline]] void note_not_constant(Expression name,
                                                        Variable variable);
    /* a note at the read, `pattern`'s {} the variable's name, then "declared
       here" at the variable */
    [[gnu::cold, gnu::noinline]] void
    note_read(Expression name, Variable variable, const char *pattern);
    [[gnu::cold, gnu::noinline]] void
    note_fault(Expression binary, const OperationValue &value, uint64_t right);
    /* the walk of check_full_expression: the value of `e` when it is
       known */
    Optional<uint64_t> warn_operations(Expression e);
    [[gnu::cold, gnu::noinline]] void
    warn_fault(Expression binary, const OperationValue &value, bool known_left);
    Context &context;
    /* a refusal left unreported (Report::Nothing or Notes) since it was
       last cleared: "not constant" was then not the whole answer */
    bool refused_quietly = false;
    /* a constant's narrowing was diagnosed ([dcl.init.list]/7) */
    bool narrowed = false;
    InitializedEntity entity{.kind = InitializedEntity::Kind::Variable,
                             .written = {}};
    /* the variable's type, in explain_not_constant's notes (of an implicit
       conversion; a cast's shows its own type, as clang) */
    Optional<Type> variable_type;
};

} // namespace cplusplus::sema2
