/*
 * function.h: [dcl.fct] the semantic model's functions (doc/PLAN-sema2.md).
 * A member function ([class.mfct]) will be a Method, derived from this.
 */
#pragma once

#include "declaration.h"
#include "expression.h"
#include "scope.h"
#include "statement.h"
#include "iterator.h"
#include "instantiation.h"

namespace cplusplus::sema2
{

enum class Satisfaction : uint8_t;

class Context;

/* [replacement.functions]/2: which replaceable allocation or deallocation
   function a function is (AllocationRules::recognize) */
enum class ReplaceableAllocation : uint8_t {
    None,
    /* [basic.stc.dynamic]/2: implicitly declared in every translation unit */
    Implicit,
    /* <new> alone declares it: the last parameter is const std::nothrow_t& */
    Nothrow,
};

/* [dcl.constexpr]/2: a function declared constexpr or consteval (an
   immediate function) */
enum class ConstexprKind : uint8_t {
    None,
    Constexpr,
    Consteval,
};

/* [dcl.fct]/3: a parameter of the parameter-type-list: its type, after
   /5's adjustments, and where it is declared */
/* [dcl.fct]/5: what a parameter was declared as, "adjusted to be" a
   pointer */
enum class ParameterAdjustment : uint8_t { None, Array, Function };

/* [ext:gnu_attributes], [ext:clang_nullability]: whether a null argument is
   warned of: _Nonnull qualifies its type, or the nonnull attribute names it
   or every pointer, which makes the call no constant expression too */
enum class NullArgument : uint8_t { Unsaid, Qualified, Named, Every };

struct Parameter {
    Type type;
    Location where;
    Optional<Name> name;
    /* [dcl.fct.default]/1: it has a default argument, and the expression
       once analysed (a member's: when its class is complete), converted
       where a call uses it (/5) */
    bool has_default = false;
    /* (a syntax error, reported, is all there is after its =) */
    bool default_refused = false;
    Optional<Expression> default_argument;
    /* [ext:gnu_attributes]: the object size of its argument is
       passed after it (0: none) */
    uint8_t object_size = 0;
    /* [ext:gnu_attributes] aligned of a typedef-name: the alignment of the
       object the body declares, or of a pointer's pointee (0: the type's;
       the function type's parameter has that) */
    uint32_t alias_alignment = 0;
    /* [impl.clang]: a function template's, a type that does not depend
       named through an alias template with arguments that do
       (Context::written_parameter) */
    bool written_by_alias = false;
    ParameterAdjustment adjustment = ParameterAdjustment::None;
    /* P0847R7 (C++23's [dcl.fct]/6): `this T self`, the first of a member
       function's */
    bool explicit_object = false;
    /* [impl.clang] lifetimebound: what the call returns refers to its
       argument */
    bool lifetimebound = false;
    /* [ext:gnu_attributes] alloc_align: the argument is an alignment */
    bool alignment = false;
    NullArgument null_argument = NullArgument::Unsaid;

    static uint8_t object_size_code(uint32_t type, bool dynamic)
    {
        return static_cast<uint8_t>(1 + type +
                                    4 * static_cast<uint32_t>(dynamic));
    }
    /* __builtin_object_size's second argument, of a code */
    static uint32_t object_size_type(uint8_t code)
    {
        return (code - 1u) % 4;
    }
    static bool object_size_is_dynamic(uint8_t code)
    {
        return code > 4;
    }
};

/* what is known of a noexcept-specifier whose constant-expression was not
   evaluated where it was written */
enum class ExceptionState : uint8_t {
    /* [class.mem]/6: a complete-class context, the class not complete */
    Unparsed,
    /* [temp.dep.constexpr]: value-dependent, a template's */
    Dependent,
    /* [temp.inst]/15: a specialization's, not needed yet */
    Uninstantiated,
    /* it is being found: a need of it now is a cycle */
    Finding,
    Known,
    /* reported, or refused */
    Diagnosed,
    Unsupported,
};

/* [impl.clang]: a function whose noexcept-specifier waits for the end of its
   class is named with the type it has without one; what calls it needs it */
constexpr bool exception_state_usable(ExceptionState state)
{
    return state == ExceptionState::Known || state == ExceptionState::Unparsed;
}

struct ExceptionSpecification {
    ExceptionState state = ExceptionState::Unparsed;
    /* (Known) */
    bool non_throwing = false;
    /* (Dependent) */
    Optional<ExpressionIndex> expression;
};

/* [ext:gnu_attributes] enable_if(condition, "message"): what a call's
   arguments shall satisfy for the function to be viable */
struct EnableIf {
    ExpressionIndex condition;
    Optional<Name> message;
    /* diagnose_if's fourth argument: the warning's group ("nonnull") */
    Optional<Name> group;
    /* the first one written with an equivalent condition: two functions that
       differ in theirs are overloads */
    EnableIfIndex same;
    /* the name of the function it is of, functions of another one's being
       no overloads of it (none: other than an identifier) */
    Optional<Name> function;
    /* diagnose_if's: a call whose condition holds is an error, or a
       warning (0: an enable_if) */
    uint8_t severity = 0;
    static constexpr uint8_t error = 1, warning = 2;
    /* (of a first one: the first one before it of another condition) */
    Optional<EnableIfIndex> other;
    /* the scope of the parameters it names (none: written before them) */
    Optional<ScopeIndex> parameters;
    /* a template's, substituted when a call needs it */
    bool dependent = false;
    /* a diagnose_if's that names a parameter or `this`: judged at a call
       alone, not wherever the function is named */
    bool of_call = false;
    /* ... one in a class that is not complete yet */
    bool unparsed = false;
    Optional<EnableIfIndex> next;
};

/* [dcl.fct]/3: where a function's parameters are, in the storage's list of
   parameters, and whether the parameter-declaration-clause ends in an
   ellipsis */
struct FunctionParameters {
    ParameterIndex first;
    uint32_t count = 0;
    bool variadic = false;
    /* [except.spec]/1: a non-throwing exception specification (the
       declarator's noexcept-specifier, [dcl.fct]/8: part of the type) */
    bool non_throwing = false;
    /* a noexcept-specifier was written ([except.spec]/8: a destructor
       without one has its subobjects') */
    bool noexcept_written = false;
    /* a dynamic-exception-specification, before C++17: the function allows
       the exceptions of these types alone (none: throw ( )) */
    bool dynamic_exceptions = false;
    Run<StoredType> allowed_exceptions;
    /* [dcl.fct]/2: declared with a trailing-return-type, which follows the
       parameters in lexical order ([temp.deduct]/7) */
    bool trailing_return = false;
    /* one of them has a Parameter::null_argument or is an alignment */
    bool null_arguments = false;
    /* ... is lifetimebound, and so is the implicit object parameter */
    bool lifetimebound = false;
    bool object_lifetimebound = false;
    /* its constant-expression, when it could not be evaluated there */
    Optional<ExceptionSpecificationIndex> exception;
    /* the first of its enable_if attributes */
    Optional<EnableIfIndex> conditions;
    /* ... and of its diagnose_if attributes */
    Optional<EnableIfIndex> diagnoses;
    /* [basic.scope.param]/1: the declarator's function parameter scope */
    Optional<ScopeIndex> scope;
    /* [dcl.fct]/1: the cv-qualifier-seq of a non-static member function,
       its implicit object parameter's ([over.match.funcs]/4) and `this`'s
       pointee's cv ([class.this]/1) */
    CvQualifiers object_cv;
    /* [dcl.fct]/1: its ref-qualifier, the kind of reference its implicit
       object parameter is ([over.match.funcs]/4) */
    RefQualifier object_ref = RefQualifier::None;
    /* [ext:gnu_attributes]: preserve_most, preserve_all */
    CallingConvention convention = CallingConvention::Standard;

    /* [dcl.fct]/1: everything beside the parameters of `other`'s, for the
       list of its parameters substituted or renamed */
    void qualify_as(const FunctionParameters &other)
    {
        variadic = other.variadic;
        non_throwing = other.non_throwing;
        noexcept_written = other.noexcept_written;
        dynamic_exceptions = other.dynamic_exceptions;
        allowed_exceptions = other.allowed_exceptions;
        trailing_return = other.trailing_return;
        exception = other.exception;
        conditions = other.conditions;
        diagnoses = other.diagnoses;
        object_cv = other.object_cv;
        object_ref = other.object_ref;
        object_lifetimebound = other.object_lifetimebound;
        convention = other.convention;
        scope = other.scope;
    }
    void set_qualifiers(FunctionQualifiers given)
    {
        object_cv = given.cv;
        object_ref = given.ref;
        variadic = given.variadic;
        non_throwing = given.non_throwing;
        convention = given.convention;
    }
    /* [dcl.fct]/6: a cv-qualifier-seq or a ref-qualifier */
    bool of_object() const
    {
        return object_cv.any() || object_ref != RefQualifier::None;
    }
    /* (these two alone, for a message) */
    FunctionQualifiers object_qualifiers() const
    {
        return FunctionQualifiers{.cv = object_cv, .ref = object_ref};
    }
};

/* [dcl.fct]/3: a function's parameters, in order.  Like every range of
   the model it reads storage by index as it goes, so it stays valid while
   tables grow (a pointer into a table would not) */
class ParameterList
{
  public:
    class Iterator : public BidirectionalIterator<Iterator, Parameter>
    {
      public:
        Iterator() = default;
        Iterator(const Storage *home, ParameterIndex at) : home(home), at(at)
        {
        }
        Parameter operator*() const;
        Iterator &operator++()
        {
            at = at.after(1);
            return *this;
        }
        Iterator &operator--()
        {
            at = at.before(1);
            return *this;
        }
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.home == b.home && a.at == b.at;
        }

      private:
        const Storage *home{};
        ParameterIndex at;
    };
    ParameterList(const Storage &home, FunctionParameters list)
        : home(&home), list(list)
    {
    }
    Iterator begin() const
    {
        return {home, list.first};
    }
    Iterator end() const
    {
        return {home, list.first.after(list.count)};
    }
    [[nodiscard]] bool empty() const
    {
        return list.count == 0;
    }
    /* how many (the ellipsis is not one) */
    [[nodiscard]] uint32_t size() const
    {
        return list.count;
    }
    /* [except.spec]/1: a non-throwing exception specification */
    [[nodiscard]] bool non_throwing() const;
    /* what is known of it (Known: non_throwing() answers) */
    [[nodiscard]] ExceptionState exception_state() const;
    /* (to make the list again) */
    [[nodiscard]] const FunctionParameters &declared() const
    {
        return list;
    }
    /* (Dependent) its constant-expression */
    [[nodiscard]] Expression dependent_exception() const;
    [[nodiscard]] bool trailing_return() const
    {
        return list.trailing_return;
    }
    [[nodiscard]] bool dynamic_exceptions() const
    {
        return list.dynamic_exceptions;
    }
    [[nodiscard]] uint32_t allowed_exception_count() const
    {
        return list.allowed_exceptions.count;
    }
    [[nodiscard]] Type allowed_exception(uint32_t i) const;
    [[nodiscard]] bool noexcept_written() const
    {
        return list.noexcept_written;
    }
    /* [over.match.viable]/2.3: the arguments a call must give: those
       before the trailing default arguments */
    [[nodiscard]] uint32_t required() const;
    /* [class.default.ctor]/1: "each parameter that is not a function
       parameter pack has a default argument (including the case of a
       constructor with no parameters)" */
    [[nodiscard]] bool needs_no_argument() const;
    /* "... with the ellipsis" */
    [[nodiscard]] bool variadic() const
    {
        return list.variadic;
    }
    /* [dcl.fct]/5: "The resulting list of transformed parameter types and
       the presence or absence of the ellipsis ... is the function's
       parameter-type-list": the two lists are the same, and the implicit
       object parameters of the same cv-qualifiers and ref-qualifier */
    [[nodiscard]] bool same_as(ParameterList b) const;
    friend bool operator==(ParameterList a, ParameterList b)
    {
        return a.same_as(b);
    }
    /* the parameter-type-lists alone are ([over.load]/2.2, /2.3; with
       clang's enable_if conditions, which make overloads too) */
    [[nodiscard]] bool same_types(ParameterList b) const;
    /* [dcl.fct]/1: the cv-qualifier-seq, ref-qualifier, ellipsis and
       exception specification beside them */
    [[nodiscard]] FunctionQualifiers qualifiers() const
    {
        return FunctionQualifiers{
            .cv = list.object_cv,
            .ref = list.object_ref,
            .variadic = list.variadic,
            .non_throwing = exception_state() != ExceptionState::Dependent &&
                            non_throwing(),
            .convention = list.convention};
    }
    [[nodiscard]] FunctionQualifiers object_qualifiers() const
    {
        return list.object_qualifiers();
    }
    /* [ext:gnu_attributes]: the enable_if conditions are equivalent */
    [[nodiscard]] bool same_conditions(ParameterList b) const;
    /* [basic.scope.param]/1: the function parameter scope of the
       declarator (none of a type's parameters, or a builtin's) */
    [[nodiscard]] Optional<Scope> declarator_scope() const;

  private:
    const Storage *home;
    FunctionParameters list;
};

/* [temp.expl.spec]/14: what an explicit specialization's own declaration
   says of the specialization it declares, in place of its template's
   (none: an implicit instantiation's or explicit instantiation's, as the
   template) */
struct SpecializationDeclared {
    ConstexprKind constexpr_kind = ConstexprKind::None;
    bool inline_ = false;
    /* the types it declares: a template whose specialization has others is
       not the one it specializes */
    Optional<Type> returns;
    Optional<FunctionParameters> parameters;
};

class Specialization;

/* [class.base.init]: one mem-initializer, the base class or data member
   it initializes and its initializer */
struct MemberInitializer {
    Declaration target;
    Expression initializer;
};

class Function : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(Function)
    Function(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* [dcl.fct]/1: "function of (parameter-type-list) ... returning T":
       its return type T (no parameters yet) */
    Type return_type() const;
    /* [dcl.spec.auto]/3, /13: the declared return type, with the
       placeholder return_type() was deduced for; and whether it still is
       to be deduced */
    Type declared_return_type() const;
    bool has_undeduced_return() const;
    /* its return statements say what it returns ([dcl.spec.auto]/3) */
    bool deduces_return() const;
    /* [temp.res]/8: a template's pattern, or a member of one's: made again
       by each instantiation */
    bool is_templated() const;
    /* [temp.spec]/4: the specialization it is, if one */
    inline Optional<Specialization> specialization() const;
    /* [temp.inst]/4: its instantiated definition's state (of a
       specialization or a class template specialization's member) */
    Instantiation instantiation() const;
    /* [temp.expl.spec], [temp.explicit]: what an explicit declaration
       made of it */
    Explicitly explicitly() const;
    /* [dcl.fct]/3: its parameters as its declaration lists them */
    FunctionParameters declared_parameters() const;
    /* [class.base.init]: a constructor's mem-initializers, in order: the
       base class or data member each initializes, and its initializer */
    uint32_t initializer_count() const;
    MemberInitializer initializer(uint32_t i) const;
    using Initializers =
        Positions<Function, MemberInitializer, &Function::initializer,
                  &Function::initializer_count>;
    Initializers initializers() const
    {
        return Initializers(*this);
    }
    /* [dcl.fct]/3: its parameter-type-list */
    inline ParameterList parameters() const;
    /* [dcl.fct.def.general]: its definition's parameters (their names are
       the definition's) and their variables, the function parameter scope
       ([basic.scope.param]/1), once it is defined */
    ParameterList definition_parameters() const;
    Optional<Scope> parameter_scope() const;
    /* ... and the definition's declarator's */
    Optional<Scope> declarator_scope() const;
    /* [dcl.fct.def.general]/1: the function-body's compound-statement,
       once a definition gives it one */
    Optional<Statement> body() const;
    /* [dcl.constexpr]/1: the specifier all its declarations carry */
    ConstexprKind constexpr_kind() const;
    /* [dcl.fct.def.delete]/1: "A function definition whose function-body
       is of the form = delete ; is called a deleted definition" */
    bool is_deleted() const;
    /* [dcl.fct.def.default]/5: "A function is user-provided if it is
       user-declared and not explicitly defaulted or deleted on its first
       declaration": a special member function defaulted there, defined
       as the implicit one would be */
    bool is_defaulted() const;
    /* a class template's copy or move member defaulted after its first
       declaration ([dcl.fct.def.default]/5) */
    bool is_defaulted_later() const;
    /* whether it was defined, by a body that failed */
    bool has_failed_body() const;
    /* [impl.clang]: a coroutine whose promise lacks something is no function
       a later declaration conflicts with */
    bool is_failed_coroutine() const;
    /* [dcl.constexpr]/3, [impl.clang]: ... since it defines a variable of
       non-literal type, or has no return statement that returns a value: the
       function is not constexpr after all, and what needs it to be is not
       diagnosed again */
    bool has_diagnosed_body() const;
    /* its declaration says virtual, or override */
    bool is_virtual_written() const;
    bool is_override_written() const;
    /* a defaulted comparison whose definition is ill-formed, an error once
       it is used */
    bool is_ill_formed_comparison() const;
    /* ... whose errors are reported: it stays undefined */
    bool is_comparison_reported() const;
    Optional<Name> deleted_message() const;
    /* [special]/1: implicitly declared, as defaulted */
    bool is_implicit() const;
    /* [class.inhctor.init]: the base class's constructor it is, inherited */
    Optional<Function> inherited_from() const;
    /* [namespace.udecl]/16: the constructor itself: the one at the end of
       the chain of classes that inherit it */
    Function original_constructor() const;
    /* of a defaulted copy or move member whose class's are declared
       (SpecialMemberRules::declare_copies): [class.copy.ctor]/11,
       [class.copy.assign]/9: trivial; [over.match.funcs]/8: a defaulted
       move member "defined as deleted", ignored; its analysis refused */
    bool is_trivial() const;
    bool is_ignored() const;
    /* (... or an operator function reported ill-formed: a use of it is no
       error of its own) */
    bool is_refused() const;
    void mark_refused(Context &context);
    bool copies_atomic_class() const;
    /* [basic.start.main]/1: the function is the program's main function */
    bool is_main() const;
    /* the compiler-declared builtin it is, or None */
    BuiltinId builtin() const;
    /* ... its row of builtin_table */
    Optional<const BuiltinDescriptor &> builtin_descriptor() const;
    /* [impl.clang]: the instruction a function of the x86 headers is, which
       they declare and nothing defines (None: another function) */
    X86Operation header_instruction() const;
    void mark_header_instruction(Context &context, X86Operation operation);
    /* [replacement.functions]/2: a global allocation or deallocation
       function that a program may replace; and, of those, one of the
       signatures [basic.stc.dynamic]/2 declares implicitly (none with
       std::nothrow_t) */
    bool is_replaceable_allocation() const;
    bool is_implicitly_declared_allocation() const;
    void mark_replaceable(Context &context, ReplaceableAllocation form);
    /* [ext:gnu_library_builtins]: the builtin of a C library function a
       call of this one is: a builtin spelling of it, or the program's
       declaration of it that it does not define (None: another function) */
    BuiltinId library_builtin() const;
    void mark_library_builtin(Context &context, BuiltinId id);
    /* [class.mfct]: the class it is a member of, for a member function */
    Optional<Class> member_of() const;
    /* [class.mfct.non-static]/4: the cv-qualifier-seq a non-static member
       function is declared with */
    CvQualifiers object_qualifiers() const;
    /* [dcl.fct]/1: its ref-qualifier */
    RefQualifier ref_qualifier() const;
    /* [dcl.inline]/2: an inline function (of sema2's: a member function
       defined in its class, [class.mfct]/1) */
    bool is_inline() const;
    /* a member function that is inline by a declaration after its class's
       definition alone ([dcl.inline]/5 allows it): not so at the class */
    bool is_inline_out_of_class() const;
    /* ... of one instantiated: its template's, the function itself being
       made in each unit that uses it */
    bool is_declared_inline() const;
    bool is_declared_outside() const;
    /* [class.static.mfct]: a static member function, of no object */
    bool is_static_member() const;
    /* P0847R7 (C++23): its first parameter is its explicit object
       parameter; it has no `this`, as a static one (object_class()) */
    bool has_explicit_object() const;
    /* a member function called on an object, implicit or explicit */
    bool is_called_on_object() const;
    /* [class.virtual]/1: a virtual function; its first slot among its
       class's virtual function pointers; /4: declared final */
    bool is_virtual() const;
    uint32_t vtable_slot() const;
    bool is_final() const;
    /* [class.abstract]/2: a pure virtual function */
    bool is_pure() const;
    /* [class.ctor]/1: a constructor */
    bool is_constructor() const;
    /* [class.base.init]/9: the initializer a constructor's
       mem-initializer gives the base class or data member `target`, if
       one does */
    Optional<Expression> member_initializer(Declaration target) const;
    /* [class.mi]/7: of the direct base that is a virtual base too: the
       virtual one's comes first */
    Optional<Expression> direct_base_initializer(Declaration target) const;
    /* a mem-initializer designates a member of `c`, or one of an anonymous
       union or struct in it */
    bool initializes_member_of(Class c) const;
    /* [class.mfct.non-static]: the class of a non-static member function,
       whose object it is called for; none of another function */
    Optional<Class> object_class() const;

    /* What the analysis establishes once the function is declared, written
       through `context` (context/function.cpp; whether it may be is the
       clause's rule to decide): */
    /* [dcl.inline]/2: inline */
    void mark_inline(Context &context);
    /* [class.mfct]/1, [class.friend]/7: ... defined in a class, inline if it
       is attached to the global module, or declared so (`written`) */
    void mark_defined_in_class(Context &context, bool written);
    /* ... a member's, declared so outside its class */
    void mark_inline_out_of_class(Context &context);
    void mark_declared_outside(Context &context);
    /* P2564R3: an immediate-escalating function found to be immediate */
    void mark_immediate(Context &context);
    /* [dcl.fct.spec]/3 */
    void mark_explicit(Context &context);
    bool is_explicit() const;
    /* [dcl.fct.spec]/4: the value-dependent condition it is explicit by,
       its specializations' to be known */
    void explicit_if(Context &context, Expression condition);
    Optional<Expression> explicit_condition() const;
    /* [dcl.decl]/4: the trailing requires-clause it was declared with, or
       the template's member it was instantiated from; and what is known of
       it with the instantiation's arguments */
    void constrain(Context &context, Expression trailing);
    Optional<Expression> trailing_requires_clause() const;
    void set_satisfied(Context &context, Satisfaction satisfied);
    inline Optional<Satisfaction> satisfied() const;
    /* [special]/6: a special member constraints leave out: overload
       resolution alone considers it */
    void mark_ineligible(Context &context);
    bool is_ineligible() const;
    /* [dcl.attr.noreturn]/1 */
    void mark_noreturn(Context &context);
    bool is_noreturn() const;
    /* [dcl.fct.def.coroutine]/1: "A function is a coroutine if its
       function-body encloses a coroutine-return-statement, an
       await-expression, or a yield-expression"; [dcl.constexpr]/3: then no
       constexpr function (a lambda's operator()) */
    void mark_coroutine(Context &context);
    /* [dcl.constexpr]/3: a lambda's operator() that defines a variable of
       static or thread storage duration is no constexpr function */
    void mark_not_constexpr(Context &context);
    bool is_coroutine() const;
    /* [ext:gnu_attributes]: the position, from 1, of its first
       parameter with that attribute (0: none) */
    uint32_t first_sized_parameter() const;
    /* [ext:gnu_attributes]: __attribute__((nonnull(I, ...))): bit I - 1 of
       `indices` is its I-th parameter, the implicit object the first */
    static constexpr uint64_t every_pointer = ~uint64_t{0};
    void mark_nonnull(Context &context, uint64_t indices);
    /* ... its parameter `i` alone (Parameter::null_argument) */
    void mark_null_argument(Context &context, uint32_t i, NullArgument how);
    /* ... alloc_align: those are alignments */
    void mark_alignment(Context &context, uint64_t indices);
    /* [class.static.mfct]: a static member */
    /* [temp.expl.spec]/14: an explicit specialization's own inline */
    void declare_inline(Context &context, bool inline_);
    void declare_constexpr(Context &context, ConstexprKind kind);
    void mark_static_member(Context &context);
    /* [class.virtual]/1: virtual, a member of `of` (its slot in the
       virtual table is given when the class is complete); /4: final;
       [class.abstract]/2: pure */
    void mark_virtual(Context &context, Class of, bool final_, bool pure);
    /* [abi:vtable-components]: its function slot in its class's virtual
       table */
    void assign_vtable_slot(Context &context, uint32_t given);
    /* defined, its body to be analysed later (Context::waiting_bodies):
       `placeholder` until then */
    void await_body(Context &context, Statement placeholder);
    /* ... and its analysis failed: it has none */
    void body_not_analysed(Context &context);
    /* [dcl.fct.def.general]: defined, with this body */
    void define(Context &context, Statement body, FunctionParameters parameters,
                Scope parameter_scope);
    /* [dcl.fct.def.delete]/1: a deleted definition, one with no body */
    /* `message`: [ext:clang_deleted_function_message] its text after ": " */
    void mark_deleted(Context &context, Optional<Name> message = none_value);
    void mark_defaulted_later(Context &context);
    void body_failed(Context &context);
    void mark_failed_coroutine(Context &context);
    void mark_diagnosed_body(Context &context);
    void mark_virtual_written(Context &context, bool virtual_, bool override_);
    void mark_comparison_reported(Context &context);
    void mark_ill_formed_comparison(Context &context, bool ill_formed);
    /* [class.ctor]: a constructor of `of` */
    void mark_constructor_of(Context &context, Class of, bool eligible = true);
    /* ... and one of `of`'s copy or move constructors (the rules classify
       it, copy_member) */
    void mark_copying_constructor(Context &context, Class of,
                                  bool eligible = true);
    /* [temp.mem]: the pattern of a constructor template of `of`, a
       user-declared constructor that is never a default, copy or move
       constructor of the model ([class.copy.ctor]/1) */
    void mark_constructor_template_of(Context &context, Class of);
    /* [temp.spec]: a specialization of a constructor template */
    void mark_constructor_specialization(Context &context);
    /* [temp.friend]/2: a friend function template definition's pattern */
    void mark_befriended_pattern(Context &context);
    bool is_befriended_pattern() const;
    /* [temp.inst]/1: a friend definition made with `made`'s arguments */
    void mark_friend_of_instance(Context &context, Class made);
    Optional<Class> friend_of_instance() const;
    /* ... or the class it is a member of */
    Optional<Class> class_of_instance() const;
    /* [temp.friend]/9: ... of a friend template with a constraint that names
       a parameter of a template around it, its class's alone */
    void mark_friend_constraint_enclosing(Context &context);
    bool friend_constraint_enclosing() const;
    /* [class.dtor]: the destructor of `of` */
    void mark_destructor_of(Context &context, Class of);
    /* [dcl.fct.def.default]/5: the default constructor or destructor of
       `of`, explicitly defaulted on its first declaration: trivial as the
       implicit one would be ([class.default.ctor]/3, [class.dtor]/8,
       decided with the class's subobjects) */
    void mark_defaulted_in(Context &context, Class of);
    /* [class.compare.default]/1: a comparison operator function defaulted
       (inline when on its `first` declaration); /4: once defined, implicitly constexpr or
       not; [except.spec]/7: implicitly non-throwing when no
       noexcept-specifier is written */
    void mark_defaulted_comparison(Context &context, bool first);
    void define_comparison(Context &context, bool constexpr_,
                           bool non_throwing);
    /* [dcl.spec.auto]/10: its return type deduced from its return
       statements */
    void deduce_return_type(Context &context, Type deduced);
    /* ... or the one its ill-formed trailing-return-type names */
    void know_return_type(Context &context, Type written);
    /* [class.base.init]: a constructor's mem-initializers: the base
       classes and data members initialized, and their initializers */
    void set_member_initializers(Context &context,
                                 CheckedSpan<const Declaration> initialized,
                                 CheckedSpan<const Expression> initializers);

    /* [special]/1: implicitly declared: defaulted, inline */
    void mark_implicit(Context &context, bool constructor);
    /* [class.inhctor.init]: a constructor of `of`: `constructor`, a base
       class's, inherited */
    void mark_inherited(Context &context, Class of, Function constructor);
    /* what a defaulted copy or move member was found to be */
    struct Defaulted {
        bool defined_deleted = false;
        bool trivial = true;
        bool throwing = false;
        bool constexpr_ = true;
        bool ignored = false;
        bool refused = false;
        /* a trivial copy or move constructor whose definition is
           ill-formed: a subobject is of an _Atomic class */
        bool atomic_copy = false;
    };
    /* the body its return type is deduced from was refused */
    void refuse_deduction(Context &context);
    void settle_defaulted(Context &context, const Defaulted &found);

  private:
    /* its record, to change in place (context/function.cpp: the context
       checks the owner); the model's queries read it through storage */
    auto &mutable_record(Context &context);
    /* its record, read (storage/model.cpp, where its queries are) */
    inline const auto &record() const;
    friend class Declaration;
    /* what few functions have: read, and to change in place (made when
       there is none) */
    inline const auto &rare() const;
    auto &mutable_rare(Context &context);
};

} // namespace cplusplus::sema2
