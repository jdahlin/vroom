/*
 * initialization.h: the rules of [dcl.init] (doc/PLAN-sema.md).
 */
#pragma once

namespace cplusplus::sema
{

/* the error of a reference to `referred` bound to a value of type `value`,
   which has a cv-qualifier that is not in it, in clang's words */
Failed drops_qualifiers(Context &context, Location at, const char *subclause,
                        Type referred, Type value);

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
        /* [dcl.fct.default]/5: a parameter, of its default argument */
        Parameter,
        /* [expr.type.conv]/2: the result object of T(expression-list) */
        Temporary,
        /* [expr.new]: the object of a new-expression */
        Allocated,
        /* [class.base.init]: a base class subobject, of a mem-initializer */
        Base
    };
    Kind kind;
    SyntaxElement written;
    /* [temp.inst]: an instantiation's, which has no syntax: where it is
       (when `written` is empty) */
    Optional<Location> place;
    /* ... that of a variable's declarator-id */
    bool declared = false;
    Optional<Class> constructed;
    /* [class.copy.ctor]: a subobject its class's copy or move constructor
       copies */
    bool copied_subobject = false;
    /* [dcl.init.list]/3.7: a constructor's argument from a list's
       element, whose narrowing is the list's error */
    bool from_list = false;
    /* [impl.clang]: a constexpr variable of namespace scope, whose
       initializer's changed value clang does not warn of */
    bool constant_context = false;
    /* [class.mem]: a non-static data member, of its default member
       initializer.  The member is made, and destroyed, by a constructor
       or destructor of its class ([class.base.init]/12,
       [class.dtor]/15), not where the initializer is written */
    bool default_member = false;
    /* [dcl.init.general]: of a Temporary that is the whole initializer of
       a default member initializer, the member's type: a T() of that class
       makes the member itself */
    Optional<Type> destination;
    /* [stmt.return]/2: of a Return, the class of the returned object */
    Optional<Class> returned;
    /* of a Temporary a cast makes: the cast, as clang's errors name it */
    const char *cast = "";
    /* an aggregate's element made from a parenthesized list's */
    bool subobject = false;
    /* of an Argument: the function called is a member */
    bool of_member = false;
};

/* [dcl.init.aggr]: the clauses of a BracedList given to an aggregate's
   elements in order, a subaggregate whose braces are elided (/16) taking
   its own from it */
struct ListCursor {
    Expression list;
    uint32_t next = 0;
    bool done() const
    {
        return next == list.argument_count();
    }
    Expression clause() const
    {
        return list.argument(next);
    }
};

/* [over.match.copy], [over.match.list]/1.1: the constructors of one argument
   that are candidates */
enum class OneArgument : uint8_t {
    Converting,     /* [class.conv.ctor]/1: declared without explicit */
    Direct,         /* [over.match.ctor]/1: any */
    InitializerList /* [dcl.init.list]/2: an initializer-list constructor */
};

class InitializationRules
{
  public:
    /* an object of class `c` is initialized at `at`: not of an abstract
       class, but as a base class subobject */
    /* (`elided`: a prvalue that another made is the object, [dcl.init]/17.6.1) */
    Checked object_made(Location at, Class c, bool elided = false);
    explicit InitializationRules(Context &context)
        : context(context), constants(context)
    {
    }
    /* where a diagnostic of the entity is: of one no declaration names (an
       operand, a parameter bound), the initializer */
    Failed unbound_reference(Type t1, Expression initializer, bool related);
    Location entity_place(Expression initializer) const
    {
        if (entity.written)
            return context.location(entity.written);
        return entity.place.value_or(initializer.where());
    }
    /* what Context::initialized is while the entity, of class `c`, is
       initialized at `at` */
    Optional<Context::Initialized> initialized_as(Class c, Location at) const
    {
        /* (a subobject's initialization is the whole object's: not the type
           that was written) */
        if (context.initialized && context.initialized->at == at)
            return context.initialized;
        if (entity.kind == InitializedEntity::Kind::Variable &&
            context.within.member_initialized)
            return Context::Initialized{.class_ = c,
                                        .at =
                                            *context.within.member_initialized,
                                        .declared = true};
        /* (without an identifier, no declaration has it) */
        if (entity.kind == InitializedEntity::Kind::Variable &&
            !entity.written && !entity.declared)
            return none_value;
        bool declared = entity.kind == InitializedEntity::Kind::Variable;
        if (!declared && entity.kind != InitializedEntity::Kind::Temporary &&
            entity.kind != InitializedEntity::Kind::Allocated)
            return none_value;
        return Context::Initialized{
            .class_ = c, .at = at, .declared = declared};
    }
    /* [stmt.return]/2: the result of type `returns`, initialized from a
       return statement's operand */
    Analysed<Expression> returned_value(Type returns, Expression operand);
    bool call_measured(Function trivial) const;
    /* [class.copy.elision]/3: the variable of automatic storage duration
       the operand of a return, co_return or throw names is moved from */
    static bool is_implicitly_movable(Expression operand);
    /* the xvalue such an operand is then */
    static Expression moved(Context &context, Expression operand);
    /* initializing `entity`: what a diagnostic of no conversion names */
    InitializationRules(Context &context, InitializedEntity entity)
        : context(context), constants(context), entity(entity)
    {
    }
    /* [ext:gnu_zero_length_array]: the initializer is the braced-init-list
       of a variable of static or thread storage duration, of a class: the
       one place a flexible array member is given elements */
    void fills_flexible_array()
    {
        may_fill_flexible = true;
    }
    /* [dcl.init]/15: "The initialization that occurs in the = form of a
       brace-or-equal-initializer or condition, as well as in argument
       passing, function return, ... is called copy-initialization":
       an object of type `destination` from the expression `initializer`;
       the value it is initialized with */
    /* [expr.const]/11: a prvalue that is a constant expression */
    /* (none: a call, whose constant evaluation is not analysed yet) */
    Analysed<bool> is_constant(Expression prvalue);
    /* [expr.const]/4: a static data member usable in constant expressions
       is no object to whoever reads its value, and [class.static.data]/4
       asks no definition of it: its value, if `value` is constant, so that
       the lowering folds the reads (asked after a declaration and after a
       substitution) */
    Checked fold_static_member(Variable member, Expression value);
    /* [dcl.constexpr]/10: the initialization of `variable`, when it is
       constexpr, with `initializer`, whose value it then has; an error at
       `at` when that is no constant expression.  A dependent one is
       checked in each instantiation ([temp.res]/8) */
    /* [dcl.constexpr]/10: the type a constexpr variable has, once known */
    Checked literal_type(Location at, Type type);
    Checked check_constexpr(Location at, Variable variable,
                            Expression initializer);
    /* [dcl.constinit]/2: the same of a constinit one, whose specifier (or
       which, instantiated) is at `at` */
    Checked check_constinit(Location at, Variable variable,
                            Expression initializer,
                            Optional<Location> reported = none_value);
    /* [expr.const]/11: its value, when it is a constant expression */
    Analysed<Optional<ConstantValue>> constant_value(Expression prvalue);
    /* ... of `value` made a prvalue, an enumeration promoted */
    Analysed<Optional<ConstantValue>> promoted_value(Expression &value);
    /* [expr.const]/10: `value` as a converted constant expression of type
       `destination` (none: not a constant expression, the caller says
       so); a narrowing integral conversion or a floating-integral one is
       ill-formed, `what` names the value in the message ("non-type
       template argument") */
    Analysed<Optional<ConstantValue>>
    converted_constant(Type destination, Expression value, const char *what);
    /* a T copy-initialized from { } */
    Analysed<Expression> empty_list_initialize(Type type, Location at);
    Analysed<Expression> copy_initialize(Type destination,
                                         Expression initializer);
    /* an object of the type deduced from `value`: [dcl.init]/16, whether the
       initializer is written x(value) or x{value} */
    Analysed<Expression> initialize_deduced(Type deduced, Expression value,
                                            bool directly);
    static bool is_direct(SyntaxElement initializer);
    /* [ext:clang_atomic] */
    Analysed<Expression> atomic_initialize(Type destination,
                                           Expression initializer);
    Analysed<Expression> made_atomic(Type atomic, Analysed<Expression> value);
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
    Checked initializers_known(Location at, Type type);
    static bool awaits_initializer(Class of);
    Analysed<Expression> value_initialize(Type destination, Location at);
    /* [dcl.init]/17.6.2: an object of class `c` initialized by its
       constructor chosen for these arguments ([over.match.ctor]), or a
       copy of an argument of the class */
    /* (`written` empty and `at` its place: an instantiation's) */
    /* [class.copy.ctor]/14.1, [expr.prim.lambda.capture]/15,
       [dcl.struct.bind]/1: the array of type `type` whose elements are each
       direct-initialized with those of the glvalue `source`, of a class
       with a constructor to call: one elementwise loop a dimension */
    /* (`converts`: copy-initialized, no explicit constructor chosen) */
    Analysed<Expression> array_copied(Location at, Type type, Expression source,
                                      bool converts = false);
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
    /* ... its steps */
    Optional<Expression> same_class_object(Class c, Expression argument,
                                           bool list_arguments);
    bool constructed_in_instances(Class c,
                                  const ScratchFrame<Expression> &arguments);
    Analysed<Optional<Expression>>
    construct_by_conversion(Type type,
                            const ScratchFrame<Expression> &arguments);
    Expression without_copy(Expression made, Class c) const;
    bool copies_directly(Function constructor, Class c,
                         const ScratchFrame<Expression> &arguments) const;
    Analysed<Expression>
    construct_implicitly(SyntaxElement written, Location at, Class c,
                         const ScratchFrame<Expression> &arguments,
                         bool list_arguments);
    Checked consider_constructors(OverloadResolution &resolution, Location at,
                                  Class c,
                                  const ScratchFrame<Expression> &arguments);
    /* [dcl.init]/7: an object of class `c` default-initialized: the
       default constructor's call, or none when the implicit one runs (or
       nothing does) */
    Analysed<Optional<Expression>> default_initialize(SyntaxElement written,
                                                      Location at, Class c);
    Analysed<Optional<Expression>> default_initialize(SyntaxElement at, Class c)
    {
        return default_initialize(at, context.location(at), c);
    }
    /* [class.base.init]/8: no reference member is bound to a temporary by its
       mem-initializer `value` */
    Checked no_temporary_bound(DataMember member, Expression value);
    /* ... /11: nor by its default member initializer in the constructor at
       `at` */
    Checked no_temporary_bound_by_default(DataMember member, Location at);
    void defaults_outlive(Class of, Location at, Location use);
    /* ... of every member of `of`, in a constructor's definition at `at` */
    Checked subobjects_outlive(Class of,
                               CheckedSpan<const Declaration> initialized,
                               CheckedSpan<const Expression> values,
                               Location at);
    /* whose subobjects are default-initialized: an implicit constructor's
       immediate invocations are its own caller's to answer for */
    enum class SubobjectsOf : uint8_t { Written, Implicit };
    /* the default constructors a constructor of `of` calls for its
       subobjects, but those `initialized` names, used at `at` */
    Checked default_initialize_subobjects(
        Class of, CheckedSpan<const Declaration> initialized, Location at,
        SubobjectsOf subobjects, Optional<Function> constructor);
    /* [conv.array], [conv.func], [conv.lval]: `e` as a prvalue, an array
       or a function as a pointer */
    Analysed<Expression> pointer_value(Expression e);
    /* [conv.ptr]/3: `base` an unambiguous and accessible base class of
       `derived`, for the conversion at `at` ([expr.cast]/4: a cast in the
       cast notation asks for no access) */
    Checked base_conversion(Location at, Class derived, Class base,
                            bool accessible = true);
    /* ... of a pointer to member of `from` to one of `to`, either the
       base */
    Checked member_base_conversion(Location at, Class from, Class to,
                                   bool accessible = true);
    /* [expr.const]: the notes that say why `prvalue`, the initializer of
       a variable of type `declared`, found not to be a constant
       expression, is not one */
    void explain_not_constant(Expression prvalue, Type declared);
    /* the error of a constexpr variable without a constant initializer */
    Failed not_constant(Location at, Variable variable);
    /* whether the initializer `initialize` was given is well-formed, and its
       conversion is not */
    bool refused_conversion() const
    {
        return conversion_refused;
    }
    /* [impl.clang]: `variable` has no constant initializer when that of an
       array's omitted elements is ill-formed and was reported where it is
       written (a default argument, a default member initializer); of the
       clauses there are, their own error is the only one */
    void check_omitted_elements(Variable variable, Location constinit_at);
    /* [intro.execution]/5: the warnings of clang's on the operations of a
       full-expression whose operands are known: a division by zero, a
       shift count out of range, an overflow ([expr.pre]/4) */
    void check_full_expression(Expression full);

    /* [expr.new]/22: the initializer of a new array of `element`, of `bound`
       elements when that is constant, from the clauses given: the elements
       they initialize, then the one after them */
    Analysed<Expression> new_array_list(Type element, Optional<uint64_t> bound,
                                        const ScratchFrame<Expression> &clauses,
                                        bool braced, Location at);
    /* [dcl.init]/16.1: an object initialized from a braced-init-list,
       [dcl.init.list] */
    Analysed<Expression> list_initialize(Type destination, BracedInitList list,
                                         bool copy = false);
    /* ... from `list`, a BracedList: by copy-list-initialization when
       `copy` */
    Analysed<Expression> list_initialize(Type destination, Expression list,
                                         bool copy);
    /* [dcl.init]/1: a braced-init-list's clauses analysed, a BracedList;
       an initializer-clause, that or an expression */
    Analysed<Expression> braced_list(BracedInitList list);
    void embedded_clauses(SyntaxElement embedded,
                          ScratchFrame<Expression> *out);
    Optional<Expression> embedded_array(Type destination, BracedInitList list);
    Analysed<Expression> clause(SyntaxElement written);
    /* [support.initlist]: E of std::initializer_list<E> */
    Optional<Type> initializer_list_element(Type type) const;
    bool is_initializer_list(Template of) const;
    /* Expression::is_written_object: `made` is of an expression T{...}.
       Not a std::initializer_list's, whose array is not a temporary that a
       member written there is bound to ([dcl.init.list]/6) */
    void written_object(Expression made);
    /* [dcl.init]/7: an object of type `type`, a class's or an array's */
    Analysed<Optional<Expression>> default_initialize(SyntaxElement written,
                                                      Location at, Type type);
    /* the constructors of `c` viable for `argument` alone, appended to
       `viable` */
    Checked one_argument_constructors(Class c, Expression argument,
                                      OneArgument which,
                                      OwnedArray<ViableConversion> &viable);
    /* [over.best.ics]: the initialization is only tried, to know whether
       there is a conversion: a narrowing one is one
       ([over.ics.list]) */
    bool tried = false;
    /* a constructor's access was checked where it was chosen (a default one's
       with the subobject it is for) */
    bool access_checked = false;
    /* [dcl.init]/16: direct-initialization, which an explicit conversion
       function converts for too ([class.conv.fct]/2) */
    bool direct = false;
    /* [dcl.init.ref]/5.4: what is initialized is the temporary a reference
       binds, which a conversion makes */
    bool of_reference = false;
    /* [dcl.init.ref]/5.4: what is initialized is a reference's temporary */
    bool reference_temporary = false;
    /* [over.match.ctor]/1: copy-initialization, for which "the candidate
       functions are all of the converting constructors" */
    bool converting = false;
    /* [dcl.init.list]/7: the standard conversion after a conversion function
       may not narrow */
    bool narrowing_checked = false;
    /* [expr.const]/10: `from`, an object of a class, by the conversion
       function chosen for a converted constant expression of type
       `destination`: what it yields */
    Analysed<Expression> conversion_result(Type destination, Expression from);
    /* [dcl.init]/17.7: `from`, an object of a class, converted to
       `destination`, no class, by a conversion function; none when none is
       viable */
    Analysed<Optional<Expression>> converted_if_viable(Type destination,
                                                       Expression from);

    /* [dcl.init]/16.2, /17: an object of type `destination` from the
       parenthesized expression-list `values` at `at` */
    Analysed<Expression>
    direct_initialize(Type destination, Location at,
                      const ScratchFrame<Expression> &values);

    /* [dcl.init.string]/1: a string literal initializes an array of its
       character type */
    static bool initializes_from_string(Type destination,
                                        Expression initializer);
    /* [expr.type.conv]/2: "the expression is a prvalue of the specified
       type": the prvalue `made` of a class, with `type`'s cv-qualifiers */
    Analysed<Expression> of_type(Analysed<Expression> made, Type type);

    /* [basic.def.odr]/7: `constructor` is called: its definition */
    Checked use_constructor(Function constructor, Location at);
    void initialize_defaults(Location at, Class c, Function constructor,
                             uint32_t given);
    /* `constructor` called for `arguments`, converted by `sequences` when
       there are some */
    Analysed<Expression> constructor_call(
        SyntaxElement written, Location at, Class c, Function constructor,
        const ScratchFrame<Expression> &arguments,
        const ScratchFrame<ConversionSequence> &sequences, bool list_arguments);

    Checked use_default_constructor(Class c, Location at);
    Checked define_default_constructor(Class c, Location at);
    Checked implicit_exception_known(Class c, Location at);

  private:
    /* [temp.inst]/2: the class `type` is (of) needs to be complete */
    Checked complete(Type type);
    Analysed<Expression> designated_clause(syntax::ListClause written,
                                           Expression clause);
    Analysed<Expression> designated_part(SyntaxElement designation,
                                         const syntax::DesignatorParts &one,
                                         Expression clause, bool braces);
    Analysed<uint32_t> designator_index(SyntaxElement written);
    /* the element of type `type` the designated clause at `cursor`
       designates, from it and the clauses it takes */
    Analysed<Expression> designated_element(Type type, ListCursor &cursor);
    static bool designates(DataMember member, Name name);
    Analysed<uint32_t>
    designated_member(Class c, const ScratchFrame<Declaration> &elements,
                      Expression clause);
    Analysed<Expression> string_initialize(Type destination,
                                           Expression literal);
    /* `named`: what designates the element itself, not a part of it */
    Analysed<Expression>
    aggregate_element(Type type, ListCursor &cursor,
                      Optional<DesignatedElement> named = none_value);
    /* recovery (doc/PLAN-sema-recovery.md, SR5): the other elements are
       initialized after one that failed so.  Not under a Trap, and not
       after a diagnosed one of a call's argument, whose function is then
       not viable, reported once ([over.match.viable]/4) */
    bool goes_on(Failed failed) const
    {
        return !context.is_trapping() &&
               !(failed.why == Failure::Diagnosed &&
                 (entity.kind == InitializedEntity::Kind::Argument ||
                  entity.kind == InitializedEntity::Kind::ConstructorArgument));
    }
    void braced_scalar(Type type, Expression list);
    Checked overridden(Expression earlier, Expression clause);
    Checked partially_overridden(Expression earlier, Expression clause);
    void c99_designators(const ScratchFrame<syntax::ListClause> &written);
    Checked reordered(Declaration before, Declaration member,
                      Expression earlier, Expression clause);
    Analysed<Expression> omitted_element(Declaration element, Location at);
    Analysed<Expression> omitted_value(Type type, Location at);
    Analysed<Expression> aggregate_class(Class c, ListCursor &cursor,
                                         bool elided);
    Analysed<Expression> aggregate_union(Class c, ListCursor &cursor,
                                         bool elided);
    Analysed<Expression> vector_lanes(Type type, ListCursor &cursor,
                                      bool elided);
    Failed excess_lanes(Location at);
    Analysed<Expression> aggregate_array(Type type, ListCursor &cursor,
                                         bool elided);
    Analysed<Expression> reference_list_initialize(Type destination,
                                                   Expression list,
                                                   Optional<Expression> single,
                                                   bool copy);
    Analysed<Expression> initializer_list_object(Class c, Type element,
                                                 Expression list);
    /* [dcl.init]/17.6.3: an object of class `c` from an expression of
       another type, by a converting constructor */
    Analysed<Expression> user_converted(Class c, Type destination,
                                        Expression initializer);
    Analysed<Expression> temporary_bound(Type referred, Expression initializer,
                                         bool rvalue_reference);
    /* /17.7: an object of type `destination`, no class, from one of a
       class, by its conversion functions */
    Analysed<Expression> converted_by_function(Type destination,
                                               Expression initializer);
    /* the function `chosen` for that called, its result converted to
       `destination` */
    Analysed<Expression> conversion_called(Type destination,
                                           Expression initializer,
                                           const UserConversion &chosen);
    bool list_awaits_instantiation(Type destination, Expression list);
    Expression dependent_list(Type destination, Expression list, bool copy);
    Analysed<Expression> aggregate_list_initialize(Type destination, Class c,
                                                   Expression list,
                                                   Optional<Expression> single,
                                                   bool designated, bool copy);
    Analysed<Expression> scalar_list_initialize(Type destination,
                                                Expression list,
                                                Optional<Expression> single,
                                                bool copy);
    /* [dcl.init.list]/3.5, /3.7: a class's object by a constructor */
    Analysed<Expression> class_list_initialize(Class c, Expression list,
                                               bool copy);
    /* [dcl.init.list]/3.9: an object from a list's single element,
       narrowing checked */
    Analysed<Expression> list_element(Type destination, Expression value);
    Analysed<Expression> complex_parts(Type destination, Expression list);
    /* ... an element from its initializer-clause, a braced-init-list too */
    Analysed<Expression> element_from(Type element, Expression clause);
    /* [dcl.init]/16.3, /17.6.3: a parenthesized expression-list */
    Analysed<Expression> direct_initialize(Type destination,
                                           ParenthesizedInitializer list);
    Analysed<Expression>
    parenthesized_array(Type type, Location at,
                        const ScratchFrame<Expression> &values);
    Analysed<Expression> copy_of_listed(Type type, Expression list);
    Analysed<Expression>
    parenthesized_aggregate(Class c, Location at,
                            const ScratchFrame<Expression> &values);
    Analysed<Expression>
    parenthesized_union(Class c, Location at,
                        const ScratchFrame<Declaration> &elements,
                        const ScratchFrame<Expression> &values);
    /* [dcl.init.aggr]/2: the elements of an aggregate class, and the type
       of one */
    static void class_elements(Class c, ScratchFrame<Declaration> *out);
    static Type element_type(Declaration element);
    /* [ext:gnu_zero_length_array]: a flexible array member's value of no
       elements */
    Expression empty_array(Type element, Location at);
    Checked elements_destructible(const ScratchFrame<Declaration> &elements,
                                  Location at);
    /* [dcl.init.list]/7: a narrowing conversion of `source`, a prvalue,
       to `destination` is an error (clang's, which analysis goes on
       after); refused only where whether `source` is a constant
       expression decides and is not known */
    Checked check_narrowing(Type destination, Expression source);
    static bool narrowing_waits(Type destination, Expression source);
    Analysed<Expression> initialize_later(Type destination, Expression value);
    /* [dcl.init]/16, clang: "excess elements in scalar initializer", at
       what is initialized */
    [[gnu::cold, gnu::noinline]] Failed excess_elements(Location at);
    Analysed<Expression> prvalue(Expression e);
    /* [class.copy.ctor]/14: a prvalue of class type copied from `glvalue` */
    Analysed<Expression> class_copy(Class c, Expression from);
    Analysed<Expression> from_prvalue(Class c, Expression made);
    Analysed<Expression> elements_copied(Location at, Type type,
                                         Expression source, uint32_t level,
                                         uint32_t loops);
    Analysed<Expression> value_read(Expression glvalue);
    /* the initializer of an arithmetic type from another's value */
    Analysed<Expression> scalar_value(Type destination, Expression initializer);
    Analysed<Expression> converted_value(Type destination,
                                         Expression initializer);
    Checked pointer_base_conversion(Expression value, Type destination);
    void string_made_writable(Location at, Type to);
    /* [dcl.init]/17.9 of a pointer to member ([conv.mem]) */
    Analysed<Expression> member_pointer_conversion(Type declared,
                                                   Expression initializer);
    Analysed<Expression> pointer_conversion(Type declared, PointerType pointer,
                                            Expression initializer);
    /* [dcl.init]/17.9: no standard conversion sequence converts the
       initializer to the destination type, diagnosed as clang does */
    [[gnu::cold, gnu::noinline]] Failed
    incompatible_assignment(Type destination, Expression initializer);
    [[gnu::cold, gnu::noinline]] Failed explicit_chosen(Location at);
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
    /* the walk of check_full_expression: the value of `e` when it is
       known */
    /* ... (`wanted`: its value, if it is known, is asked for) */
    Optional<ConstantValue> warn_operations(Expression e, bool wanted = true);
    [[gnu::cold, gnu::noinline]] void
    warn_fault(Expression binary, const OperationValue &value, bool known_left);
    Context &context;
    ConstantExpressionRules constants;
    bool conversion_refused = false;
    /* check_omitted_elements: those refused before */
    uint32_t refused_omissions = context.refused_omissions();
    Failed not_constinit(Location at, Location specifier);
    /* `value` gives the flexible array member of type `member` elements */
    static bool fills_flexible(Type member, Expression value);
    /* a constant's narrowing was diagnosed ([dcl.init.list]/7) */
    bool narrowed = false;
    bool may_fill_flexible = false;
    InitializedEntity entity{.kind = InitializedEntity::Kind::Variable,
                             .written = {}};
};

} // namespace cplusplus::sema
