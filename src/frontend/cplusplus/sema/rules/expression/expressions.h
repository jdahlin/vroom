/*
 * expressions.h: the rules of [expr] (doc/PLAN-sema.md).
 */
#pragma once

namespace cplusplus::sema
{

/* [ext:clang_type_traits] the keyword of a TypeTrait's trait */

class OverloadResolution;
struct Candidate;
class CandidateFunctions;
struct ConversionSequence;
class TemplateRules;
struct ConversionSequence;

/* [expr.ref]: E1.E2 or E1->E2 looked up: the object glvalue (of E1->E2,
   *E1), the member as written, and what its name finds in the class */
struct MemberLookup {
    Expression object;
    /* the member's name as written (empty in an instantiation) and its
       place */
    SyntaxElement member;
    Location place;
    /* [temp.arg.explicit]: a member named by a simple-template-id, its
       template's explicit arguments */
    Optional<SyntaxElement> specified;
    Name name;
    LookupResult found;
    bool arrow = false;
    /* E1 of E1->E2 as written, a pointer or an object of a class with an
       operator-> (`object`: what it points to) */
    Optional<Expression> arrow_object;
    /* [temp.dep.expr]/5: E1 is type-dependent: nothing is looked up
       until instantiation */
    bool dependent = false;
    /* [class.virtual]/15: named by a qualified-id, whose virtual function
       is called directly */
    bool qualified = false;
    /* ... and the class that qualified-id names */
    Optional<Class> naming;
    /* [class.protected]/1: the class of the object expression, where
       `object` is its subobject of class `naming` */
    Optional<Class> through;
    /* a dependent one's name as written, a DependentName type, and the
       names of its nested-name-specifier */
    Optional<Type> written;
    WrittenQualifier written_qualifier;
    /* [temp.arg.explicit]: an instantiation's explicit arguments, a list
       of no template */
    Optional<SpecializationIndex> substituted;
    /* the whole access, made without the rest of this (plain_member) */
    Optional<Expression> made;
};

/* [expr.new]: a new-expression's analysed parts, as written or as an
   instantiation substituted them */
struct NewParts {
    /* the new-expression as written (empty in an instantiation) and its
       place */
    SyntaxElement written;
    Location at;
    /* ... where its type-id begins, which an instantiation's is not */
    Optional<Location> type_at;
    bool global = false;
    /* the type of the object, or of the array's elements when `count` is
       given (/5: "the array's first dimension") */
    Type allocated;
    Optional<Expression> count;
    NewInitializerForm form = NewInitializerForm::None;
    /* a braced-init-list as written, which its rule reads */
    SyntaxElement braced;
};

/* a non-static member function, or a template of one, among `found` */
bool names_non_static_member(LookupResult found);

/* [temp.names]/2.3: of what unqualified lookup `found` for the name of a
   template-id that is called, what is called.  Functions, none of them a
   template, make the name that of a template argument-dependent lookup finds:
   that lookup's alone ([impl.clang]: a class member or a block's declaration
   too, for all of [basic.lookup.argdep]/3) */
LookupResult template_candidates(LookupResult found);
/* ... a static one (or a non-member) */
bool names_static_member(LookupResult found);
/* the state of an exception specification whose analysis failed */
ExceptionState failed_exception(Failed failed);

/* [class.dtor]: what destroying an object of class `c` is, seen from a
   context that is no friend of the trait's asker */
struct Destruction {
    /* defined as deleted by a subobject's, whatever its own access */
    bool subobject_deleted = false;
    /* declared, or implicitly, public */
    bool public_ = true;
    bool accessible() const
    {
        return !subobject_deleted && public_;
    }
};
Destruction destruction(Class c);

/* [expr.cast]/4: the casts a written one may perform the conversions of */
bool cast_by_static(WrittenCast kinds);
bool cast_by_const(WrittenCast kinds);
bool cast_by_reinterpret(WrittenCast kinds);
const char *cast_spelling(WrittenCast kinds);
/* [expr.const.cast]/7, of pointer or pointer-to-member types */
bool casts_away_constness(Type from, Type to);

/* [impl.clang]: whether `name` is one of the builtin functions' */
bool is_builtin_function(const Context &context, Name name);
/* [impl.clang]: the builtin `name` spells, if any, of one signature, becomes a
   function of the global namespace, which a function template declared there
   overloads */
void declare_builtin(Context &context, Name name, Location at);
/* whether `object` is a reference's name, which is evaluated and which only a
   later edition's constant expression may have ([expr.const]/5.12) */
bool names_reference(const Context &context, Expression object);
/* [ext:gnu_library_builtins]: whether a function of C of this name is one of
   the library's the compiler knows (sin: there is a __builtin_sin) */
bool is_library_function(const Context &context, Name name);

/* [ext:gnu_complex]: whether `e` is __imag__ of a real glvalue.  clang
   treats it as an lvalue of no object, so a use that needs one is refused */
bool scalar_imaginary_part(Expression e);

/* (type-relations.cpp) what [class.mem]/22 compares of a member */
struct LayoutField;

/* [impl.clang]: the `keyword` (try or throw) at `at` under
   -fno-exceptions, an error that fails no deduction, but in a system header;
   a template's is asked of each specialization */
Checked exceptions_available(Context &context, Location at,
                             const char *keyword);

class ExpressionRules
{
  public:
    /* what a builtin asks of the arguments that shall be constants, of a call
       that instantiation made */
    Checked constant_operands(Location place, Expression call);
    /* a call of `f` is its argument (library-identity.cpp) */
    static bool is_library_identity(Context &context, Function f);
    static Failed library_identity_addressed(Context &context, Location at);
    /* &C::m, a pointer to the member */
    Expression pointer_to(Location at, Declaration member);
    /* [expr.prim.id]/4 */
    Failed unsatisfied(Location at, Function f);
    explicit ExpressionRules(Context &context) : context(context)
    {
    }
    /* [over.best.ics]: false when there is no implicit conversion sequence
       from declval<from>() to a parameter of type `to` */
    bool may_convert(Location at, Type from, Type to);
    /* the error of an assignment is_assignable is false for */
    void explain_assignment(Location at, Type to, Type from);
    /* [temp.constr.normal]/1: of a constraint-expression: a concept-id
       stays one, whether its arguments depend on a parameter or not */
    ExpressionRules(Context &context, bool of_constraint)
        : context(context), in_constraint(of_constraint)
    {
    }
    /* [dcl.init.general]: of a default member initializer: its
       initializer without parentheses, and the member's type, which a T()
       there is told (InitializedEntity::destination) */
    struct Initializes {
        NodeIndex node = 0;
        Optional<Type> destination;
    };
    Initializes initializes;
    Optional<Type> destination_of(SyntaxElement at) const;
    /* [expr.pre]: an expression as written (a node, or a token that stands
       for a primary-expression) */
    Analysed<Expression> expression(SyntaxElement written);
    /* [over.over]/1: the same where a target type may choose of an
       overload set: an operand of an initialization, an assignment, a
       call, a return, an explicit conversion or a template argument */
    Analysed<Expression> operand_of_target(SyntaxElement written);
    Analysed<Expression> known_operand(SyntaxElement written,
                                       Analysed<Expression> analysed);
    /* the operand of a cast to `to` */
    Analysed<Expression> operand_of_cast(SyntaxElement written, Type to);
    /* [ext:microsoft_declspec]: the same, but that a property named is left
       unread: an operand of an assignment, an increment or a subscript */
    Analysed<Expression> unconverted_operand(SyntaxElement written);
    Analysed<Expression> place_operand(SyntaxElement written);
    /* [ext:microsoft_calling_convention]: an expression of a type with a
       __ptr32 pointer in it, whatever is done with it, is not done yet */
    static Failed narrow_pointer(Context &context, Location at);
    static Checked no_narrow_pointer(Context &context, Location at,
                                     Expression e);
    /* (property.cpp) */
    Expression property_node(Location at, Property property, Expression object);
    Expression property_subscripted(Expression property, Expression index);
    Analysed<Expression> property_read(Expression property);
    Analysed<Expression> property_call(Expression property,
                                       Optional<Expression> value);
    Checked property_reused(Expression property, Optional<Expression> &shared);
    Analysed<Expression> property_assignment(Location at,
                                             Optional<BinaryOperator> compound,
                                             Expression property,
                                             Expression right);
    Analysed<Expression> property_increment(Location at, uint8_t how,
                                            Expression property);
    /* [temp.dep.expr]/3.1: whether ranking the functions of a name, given
       so many arguments, is the instantiation's: one of several takes that
       many, with a dependent parameter (function-call.cpp) */
    struct DependentRanking {
        uint32_t candidates = 0;
        bool dependent = false;
        void add(Function f, uint32_t given);
        bool waits() const
        {
            return dependent && candidates > 1;
        }
    };
    /* [temp.dep]/1: overload resolution of a call of `found` is the
       instantiation's (function-call.cpp) */
    bool waits_for_instantiation(const LookupResult &found,
                                 const ScratchFrame<Expression> &arguments);
    /* whether two function templates `found`, of the current instantiation,
       have one parameter list */
    bool told_apart_by_heads(const LookupResult &found);

    /* [expr.mptr.oper]/6: `e` is no function that .* or ->* results in,
       whose one use is a call */
    Checked not_member_function(Expression e);
    /* [conv]/5: `e` contextually converted to bool; none when it is not */
    Analysed<Optional<Expression>> contextually_converted(Location at,
                                                          Expression e);
    Analysed<Optional<Expression>> contextually_converted(SyntaxElement at,
                                                          Expression e)
    {
        return contextually_converted(context.location(at), e);
    }
    Failed not_contextually_bool(Location at, Expression e);

    /* [except.spec]/6 */
    Analysed<bool> potentially_throwing(Expression e);
    /* [except.spec]/2: what a noexcept-specifier's constant-expression
       specifies */
    Analysed<ExceptionSpecification>
    exception_specification(Location at, Expression argument,
                            const char *what = "noexcept specifier argument");
    /* the error of `needed`'s not known yet */
    Failed exception_unknown(Location at, Function needed);
    /* the type of `named`, its exception specification found first */
    Analysed<Type> needed_type(Location at, Function named);
    /* [except.spec]/8: the destructor of `c` does not throw, trivial or not */
    Analysed<bool> nothrow_destructible(Location at, Class c);
    /* [expr.call]/1: a call of `target`, no function's name, at `place`
       (`callee` when it is written); the parentheses at `parenthesis` and
       `end` */
    /* [lex.ext] (literal.cpp) */
    Analysed<Expression> user_defined_literal(SyntaxElement token);
    Analysed<Type> literal_type(SyntaxElement token, std::string_view before,
                                bool of_character);
    Analysed<Optional<TemplateArgument>>
    string_argument(SyntaxElement token, const LookupResult &found,
                    Expression literal);
    Analysed<Expression> call_of(SyntaxElement callee, Location place,
                                 Location parenthesis, Location end,
                                 Expression target,
                                 const ScratchFrame<Expression> &arguments,
                                 const ScratchFrame<SyntaxElement> &written);
    /* noexcept(operand), its operand analysed */
    Analysed<Expression> noexcept_of(Location at, Expression operand);
    /* [impl.clang]: `e` has a side effect or calls a function, which may */
    static bool may_have_side_effects(Context &context, Expression e);

    /* whether a non-member function may be the operator, of a class (none
       of the members' own: [over.ass], [over.sub]; simple assignment has a
       built-in meaning of any class) */
    static bool overloads_by_argument(DependentForm form, uint8_t op)
    {
        return form == DependentForm::Binary || form == DependentForm::Unary ||
               form == DependentForm::Indirection ||
               form == DependentForm::AddressOf ||
               form == DependentForm::Increment ||
               form == DependentForm::Logical || form == DependentForm::Comma ||
               form == DependentForm::MemberPointer ||
               (form == DependentForm::Assignment && op != 0);
    }
    /* [temp.dep.type]/1: the class of the current instantiation, which is
       dependent, by its place in its template's parameters */
    static bool of_template_block(Type type);
    static bool of_current_instantiation(Type type);
    static bool associates_current_instantiation(Type type);
    bool inside_dependent_bases();
    bool in_class_of_function() const;
    /* `*this` is of a class derived from `base` */
    bool derives_from_this_class(Class base);
    /* [class.access]: the access to the name `found` in class `of` (a
       qualified name's; none otherwise), where it names a non-static data
       member of `*this` through it too (member-access.cpp) */
    Checked qualified_member_access(Location at, const LookupResult &found,
                                    Optional<Class> of);
    static bool related_at_instantiation(Expression operand, Type to);
    /* the same of the two operands of == or ?:, both pointers */
    static bool pointers_related_at_instantiation(Expression left,
                                                  Expression right)
    {
        return right.type().as_pointer() &&
               related_at_instantiation(left, right.type());
    }
    /* [temp.dep.expr]/3: `object` is of a class of the current instantiation
       with an operator[] "declared with a return type that contains a
       placeholder type" (of the other operators an operand of the current
       instantiation waits anyway, [temp.dep]/2) */
    bool has_deduced_subscript(Expression object);
    Analysed<Expression> implicit_conversion_call(
        PostfixOperationCall written, ConversionFunctionId conversion,
        Optional<NestedNameSpecifier> qualifier,
        const ScratchFrame<Expression> &arguments,
        const ScratchFrame<SyntaxElement> &written_arguments);
    /* [temp.dep.expr]/2, /3: whether converting a value of the current
       instantiation to another class or type waits: `*this` is
       type-dependent */
    bool converts_at_instantiation(Type source, Type destination);
    /* [temp.dep.expr]: the operation `form` (`op`) of `operands`, kept
       for instantiation when one of them is type-dependent; none when
       none is, for the rule to decide now */
    template <class At, class... Operands>
    Optional<Expression> dependent_operation(At at, DependentForm form,
                                             uint8_t op, Operands... operands)
    {
        bool dependent = (operands.is_type_dependent() || ...);
        /* [temp.dep]/2: "the operator name is dependent if any of its
           operands is a type-dependent expression": argument-dependent
           lookup finds the specialization's friends; `this` is one too, an
           operand where another is of a class ([over.match.oper]/2) */
        if (!dependent && overloads_by_argument(form, op))
            dependent = (of_current_instantiation(operands.type()) || ...) ||
                        ((overloadable(operands) || ...) &&
                         (operands.type().is_instantiation_dependent() || ...));
        const std::array<Expression, sizeof...(Operands)> all{operands...};
        /* [temp.dep.expr]/2: `this` is type-dependent, and a pointer to its
           class may be one to a base only the specialization knows */
        if (form == DependentForm::Binary)
            dependent =
                dependent || pointers_related_at_instantiation(all[0], all[1]);
        else if (form == DependentForm::Conditional)
            dependent = dependent ||
                        pointers_related_at_instantiation(all[all.size() - 2],
                                                          all[all.size() - 1]);
        if (form == DependentForm::Subscript)
            dependent = dependent || has_deduced_subscript(all[0]);
        /* (a member template of another class may be the assignment) */
        if (form == DependentForm::Assignment && all[0].type().as_class() &&
            !of_current_instantiation(all[0].type()))
            dependent = dependent ||
                        (operands.type().is_instantiation_dependent() || ...);
        /* [temp.dep.type]/9.4: "a nested class or enumeration that is a
           dependent member of the current instantiation" is a dependent
           type: an assignment to an object of one is the specialization's */
        if (form == DependentForm::Assignment)
            if (auto enumeration = all[0].type().as_enumeration())
                dependent = dependent || Declaration(*enumeration).is_pattern();
        if (!dependent)
            return none_value;
        return made_dependent(
            context.location(at), form, op,
            CheckedSpan<const Expression>(all.data(), all.size()), none_value);
    }
    /* the operators of a fold-expression ([expr.prim.fold]/1) */
    static Optional<BinaryOperator> binary_operator(SyntaxElement op);
    static Optional<FoldOperator> assignment_fold(SyntaxElement op);
    static PreprocessingOpOrPunc binary_token(BinaryOperator op);
    /* (one made of a dependent operation, of `type` when it is known) */
    Expression made_dependent(Location at, DependentForm form, uint8_t op,
                              CheckedSpan<const Expression> operands,
                              Optional<Type> type);

    /* the size or alignment of `operand` (of the expression `measured`) */
    Analysed<Expression> measure(Location at, Location written, bool alignof_,
                                 Type operand, Optional<Expression> measured,
                                 bool data_size = false, bool vendor = false,
                                 uint32_t alias = 0);

    /* there is such an object: `this`, of the class of `member` or one
       derived from it */
    bool implies_object(Declaration member);

    /* [over.match.best]/3: the call of the function `resolution` chooses */
    Analysed<Expression>
    resolved_call(OverloadResolution &resolution, SyntaxElement callee,
                  Location place, const ScratchFrame<Expression> &arguments,
                  const ScratchFrame<SyntaxElement> &written,
                  Optional<Class> naming = none_value);

  private:
    Analysed<Expression>
    chosen_call(SyntaxElement callee, Location place, Function f,
                const ScratchFrame<Expression> &arguments,
                const ScratchFrame<SyntaxElement> &written,
                const ScratchFrame<ConversionSequence> &sequences);
    Checked builtin_name(BuiltinId id, Location at, Expression text);
    /* [temp.inst]: substitution rebuilds a dependent node by its rule */
    friend class ClassDeduction;
    friend class SpecialMemberRules;
    friend class Substitution;
    friend class LambdaRules;
    /* [stmt.ranged]: the operators and calls it is written with */
    friend class RangeForRules;
    /* [expr.await]/3, [dcl.fct.def.coroutine]/5: the calls they imply */
    friend class CoroutineRules;
    /* (a constructor's call passes its arguments as a call does) */
    friend class InitializationRules;
    friend class ConstraintRules;
    friend class ConstructorInitializerRules;
    friend class DeclarationRules;
    friend class StructuredBindingRules;
    friend class TemplateArgumentRules;
    friend class UsingRules;
    friend class StatementRules;
    friend class StructDump;
    friend class ComparisonRules;
    /* [expr.prim]: a primary-expression that is one token */
    Analysed<Expression> primary_token(SyntaxElement token);
    /* [expr.prim.id.unqual] */
    Analysed<Expression> qualified_id(QualifiedId written);
    Optional<Expression> unknown_base_member(SyntaxElement id, Name name);
    Expression dependent_base_member(SyntaxElement id,
                                     const LookupResult &found);
    /* (`before`: the nested-name-specifier it is written with; the access of
       an unqualified name is checked here, a qualified-id's by
       qualified_id) */
    Analysed<Expression> named_entity(SyntaxElement identifier,
                                      LookupResult found,
                                      WrittenQualifier before = {
                                          .levels = WrittenQualifier::Unnamed});
    bool names_function(SyntaxElement id);
    Analysed<Expression> id_expression(SyntaxElement identifier);
    /* [over.over]: the function templates and functions `found` as a
       template-id `written` names them, or a name with no arguments */
    /* ... (`address_of_member`: where &C::f is, which may name non-static
       members) */
    Analysed<Expression> overload_set(SyntaxElement at, LookupResult found,
                                      Optional<SyntaxElement> written,
                                      Optional<Location> address_of_member,
                                      WrittenQualifier before);
    Failed names_no_value(SyntaxElement at, Declaration named);
    Failed non_static_named(SyntaxElement at);
    Analysed<Expression> function_value(Location at, Function function);
    Checked specialization_not_being_deduced(
        SimpleTemplateId written, Template of,
        CheckedSpan<const TemplateArgument> arguments);
    bool is_named_plainly(Variable variable) const;
    Checked not_being_deduced(SyntaxElement identifier, Name name,
                              Optional<Declaration> found);
    Analysed<Expression> unary_operation(UnaryOperation written);
    /* [expr.unary.op]/3, /4: &C::m (pointer-to-member.cpp) */
    Analysed<Optional<Expression>> address_of_member(UnaryOperation written);
    /* (`at` the &, `name` the member's name, `naming` the class the
       qualifier names) */
    Analysed<Optional<Expression>> member_address(Location at, Location name,
                                                  const LookupResult &found,
                                                  Class naming);
    /* [expr.mptr.oper] */
    Analysed<Expression>
    pointer_to_member_operation(PointerToMemberOperation written);
    Analysed<Expression> member_pointer_values(Location at, bool arrow,
                                               Expression left,
                                               Expression right);
    Failed incompatible_object(Location at, const char *spelling, bool arrow,
                               Type pointer, Type object);
    Failed uncompared(Location at, Expression left, Expression right);
    Analysed<Optional<Type>> composite_converted(Location at, Expression &left,
                                                 Expression &right);
    /* == != < > <= >= of pointers, pointers to members and
       std::nullptr_t */
    Analysed<Expression> pointer_comparison(Location at, BinaryOperator op,
                                            Expression left, Expression right);
    Analysed<Expression> member_pointer_cast(Location at, Type result,
                                             Expression value,
                                             WrittenCast kinds);
    /* [expr.sizeof], [expr.alignof] */
    Analysed<Expression> size_or_alignment(UnaryOperation written);
    static const char *spelled_operator(bool alignof_);
    Analysed<Expression> with_bounds(Optional<Expression> bounds,
                                     Analysed<Expression> made);
    uint32_t declared_alignment(Expression e, uint32_t natural);
    [[gnu::cold, gnu::noinline]] Failed incomplete_operand(Location at,
                                                           const char *label,
                                                           const char *spelled,
                                                           Type type);
    Analysed<Expression> arithmetic_unary(UnaryOperation written,
                                          UnaryOperator op);
    Analysed<Expression> address_or_indirection(Location at, bool star,
                                                Expression operand);
    Analysed<Expression> built_in_address_or_indirection(Location at, bool star,
                                                         Expression operand);
    /* [expr.sub]/1: E1[E2], the built-in operator */
    Analysed<Expression> subscript_values(Location at, Expression left,
                                          Expression right);
    /* [expr.add]/4, /5, [expr.rel]/4, [expr.eq]/3: + and - of a pointer
       and an integer, - of two pointers, comparisons of pointers */
    Analysed<Expression> pointer_operation(Location at, BinaryOperator op,
                                           Expression left, Expression right);
    Analysed<Expression> complex_cast(Location at, Type to, Expression value,
                                      WrittenCast kinds);
    Analysed<Expression>
    os_log_builtin(const BuiltinDescriptor &builtin, Location place, Name name,
                   const ScratchFrame<Expression> &arguments);
    /* [impl.clang] -Wformat of a call's arguments, as they were written */
    frontend::FormatPlace format_place(Function f) const;
    void check_format(Function f, CheckedSpan<const Expression> arguments);
    Analysed<Expression>
    complex_builtin(const BuiltinDescriptor &builtin, Location place,
                    const ScratchFrame<Expression> &arguments);
    /* `value`, of the type computed for `target`, as it is stored */
    Expression stored_value(Type target, Expression value);
    Analysed<Expression> complex_part(Location at, UnaryOperator op,
                                      Expression operand);
    Analysed<Expression> unary_values(Location at, UnaryOperator op,
                                      Expression operand);
    Failed invalid_argument(Location at, Expression operand);
    Failed lost_candidate(SyntaxElement id,
                          const ScratchFrame<Expression> &arguments,
                          Failed failed);
    [[gnu::cold, gnu::noinline]] Failed undeclared(SyntaxElement identifier,
                                                   Name name);
    /* [expr.mul] to [expr.or]: an operation of the form
       left-operand op right-operand */
    struct BinaryOperands {
        SyntaxElement left, op, right;
        SyntaxKind kind{};
    };
    template <class Operation>
    static BinaryOperands operands_of(Operation written)
    {
        auto parts = written.binary();
        return {.left = parts.left(),
                .op = parts.op(),
                .right = parts.right(),
                .kind = written.kind()};
    }
    static Optional<BinaryOperands> binary_operands(SyntaxElement written);
    Analysed<Expression> binary_operation(BinaryOperands parts);
    /* ... whose left operand is analysed already */
    Analysed<Expression> binary_operation(Analysed<Expression> left,
                                          BinaryOperands parts);
    /* the operator `op`, written at `at`, of two analysed operands */
    Analysed<Expression> binary_values(Location at, BinaryOperator op,
                                       Expression left, Expression right);
    /* the built-in operator */
    /* [expr.spaceship]: the built-in <=> (three-way-comparison.cpp) */
    Analysed<Expression> three_way(Location at, Expression left,
                                   Expression right);
    Analysed<Expression> built_in_binary(Location at, BinaryOperator op,
                                         Expression left, Expression right);
    Failed invalid_operands(Location op, Expression left, Expression right);
    Failed invalid_operands(SyntaxElement op, Expression left, Expression right)
    {
        return invalid_operands(context.location(op), left, right);
    }
    /* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: the operators on
       vectors (vector-operators.cpp), of prvalues one of which is a
       vector */
    Analysed<Expression> vector_binary(Location at, BinaryOperator op,
                                       Expression left, Expression right);
    Analysed<Expression> vector_shift(Location at, BinaryOperator op,
                                      Expression left, Expression right);
    Analysed<Expression> vector_unary(Location at, UnaryOperator op,
                                      Expression operand);
    Analysed<Expression> vector_logical(Location at, bool and_, Expression left,
                                        Expression right);
    Analysed<Expression> vector_conditional(Location at, Expression condition,
                                            Expression if_true,
                                            Expression if_false);
    /* v[index], and v.xyzw of an extended vector */
    Analysed<Expression> vector_element(Location at, Expression vector,
                                        Expression index);
    Analysed<Expression> vector_component(Location at, Expression object,
                                          Name name);
    Failed illegal_component(Location at, Name name);
    /* the operands of an operator brought to one vector type, a scalar in
       every lane */
    Analysed<Optional<VectorType>>
    vector_operands(Location at, Expression &left, Expression &right);
    Analysed<Expression> vector_operand(Location at, Expression scalar,
                                        VectorType vector, bool may_lose);
    /* "a vector of the same width and number of elements as the comparison
       operands with a signed integral element type" */
    Type vector_mask(VectorType vector);
    Expression vector_zero(Location at, VectorType vector);
    /* the lanes' type is one whose operations the model has */
    Checked vector_lanes_known(Location at, VectorType vector);
    /* the casts to and from vectors, __builtin_convertvector
       (vector-conversions.cpp) */
    Analysed<Expression> vector_cast(Location at, Type to, Expression value,
                                     WrittenCast kinds);
    /* [ext:gnu_compound_literals] */
    Analysed<Expression> compound_literal(GnuCompoundLiteral written);
    Analysed<Expression> static_literal(Expression made);
    bool of_namespace_scope() const;
    Analysed<Expression> convert_vector(ClangConvertvectorExpression written);
    Analysed<Type> controlling_type(Expression control);
    Analysed<Expression> generic_selection(ClangGenericSelection written);
    Analysed<Expression>
    generic_selection(Location at, Type control,
                      Optional<Expression> controlling,
                      ScratchFrame<Expression> &associations);
    Analysed<Expression> convert_vector(Location at, Type to,
                                        Expression operand);
    /* [expr.log.and], [expr.log.or] */
    template <class Operation>
    Analysed<Expression> logical_operation(Operation written, bool and_);
    Analysed<Expression> logical_operation(Analysed<Expression> left,
                                           SyntaxElement written,
                                           BinaryOperands parts, bool and_);
    Analysed<Expression> logical_values(Location at, bool and_, Expression left,
                                        Expression right);
    /* (pack-expressions.cpp) */
  public:
    [[gnu::cold, gnu::noinline]] Failed
    no_unexpanded_pack(SyntaxElement ellipsis);
    Analysed<Expression> pack_expansion(SyntaxElement ellipsis,
                                        Expression pattern);

  private:
    /* [ext:clang_pack_indexing]: `name`...[`index`] as an expression */
    Analysed<Expression>
    pack_index_expression(ClangPackIndexExpression written);
    /* ... its index, a converted constant expression of std::size_t (left
       as written for the instantiation when value-dependent) */
    Analysed<Expression> pack_index(SyntaxElement written);
    Analysed<Expression> fold_expression(FoldExpression written);
    Analysed<Expression> sizeof_pack(SyntaxElement written,
                                     SyntaxElement identifier);
    /* [expr.comma] */
    Analysed<Expression> comma_values(Location at, Expression left,
                                      Expression right);
    Analysed<Expression> comma_operand(SyntaxElement operand);
    Analysed<Expression> comma_operation(SyntaxElement written,
                                         BinaryOperands parts);
    /* [expr.cond] (conditional-operator.cpp) */
    Analysed<Expression> conditional_operation(ConditionalOperation written);
    Analysed<Expression> omitted_conditional_values(Location at,
                                                    Location question,
                                                    Expression first,
                                                    Expression second);
    Checked match_class_operands(Location question, Expression &if_true,
                                 Expression &if_false);
    Checked conditional_candidates(Location question, Expression &if_true,
                                   Expression &if_false);
    Analysed<Type> vectors_chosen(Location question, Expression if_true,
                                  Expression &if_false);
    Analysed<Type> conditional_prvalues(Location at, Location question,
                                        Expression &if_true,
                                        Expression &if_false);
    Analysed<Expression> conditional_converted(Location at, Expression operand,
                                               Type parameter);
    Expression glvalue_of_type(Location at, Expression made, Type to);
    Failed incompatible_operands(Location question, Expression if_true,
                                 Expression if_false);
    /* [over.match.oper]/3: which functions are candidates, and how: named
       operator `name`, as rewritten candidates (/3.4), of the operands
       reversed; members of class `of` or none */
    struct OperatorForm {
        PreprocessingOpOrPunc name = PreprocessingOpOrPunc::Equal;
        bool rewritten = false;
        bool reversed = false;
        Optional<Class> of;
    };
    /* the operands in the order of a candidate's parameters, and those
       after the object of a member's */
    struct OperandOrder {
        const ScratchFrame<Expression> &all;
        const ScratchFrame<Expression> &after_object;
        const ScratchFrame<Expression> &arguments(bool member) const
        {
            if (member)
                return after_object;
            return all;
        }
    };
    Checked consider_operator(OverloadResolution &resolution,
                              TemplateRules &templates, Declaration d,
                              OperatorForm form, const OperandOrder &operands,
                              Optional<Declaration> introduction = none_value);
    Checked consider_member_operators(OverloadResolution &resolution,
                                      OperatorForm form,
                                      const OperandOrder &operands);
    Analysed<Expression> as_operator(Analysed<Expression> call);
    Analysed<Expression>
    operator_call(Location at, const Candidate &chosen,
                  const ScratchFrame<Expression> &operands,
                  const ScratchFrame<ConversionSequence> &sequences);
    Analysed<Expression> rewritten_comparison(Location at,
                                              PreprocessingOpOrPunc op,
                                              Candidate chosen,
                                              Expression called);
    /* the binary operator a punctuator spells */
    static Optional<BinaryOperator>
    binary_operator_of(PreprocessingOpOrPunc op);
    Analysed<Expression> conditional_values(Location at, Location question,
                                            Expression condition,
                                            Expression if_true,
                                            Expression if_false,
                                            Optional<Expression> common = {});
    /* [over.match.oper]: the operator `op` written at `at`, of an operand
       of class type, as the call of the operator function overload
       or enumeration type, as the call of the operator function overload
       resolution chooses; none when there is no candidate or a built-in
       one is chosen */
    Analysed<Optional<Expression>>
    overloaded_operator(Location at, PreprocessingOpOrPunc op, Expression left,
                        Optional<Expression> right);
    Analysed<Optional<Expression>>
    overloaded_operator(SyntaxElement at, PreprocessingOpOrPunc op,
                        Expression left, Optional<Expression> right)
    {
        return overloaded_operator(context.location(at), op, left, right);
    }
    /* [over.match.oper]/11: the operands of the built-in operator chosen,
       no operator function (overloaded_operator() gave none), those of class
       type converted by their conversion functions; left as they are when no
       built-in candidate is viable */
    bool has_conversions(Expression operand);
    Checked built_in_converted(Location at, PreprocessingOpOrPunc op,
                               Expression &left, Optional<Expression> &right);
    Checked built_in_converted(Location at, PreprocessingOpOrPunc op,
                               Expression &left, Expression &right);
    /* [over.match.oper]/1: "If no operand of an operator in an expression
       has a type that is a class or an enumeration, the operator is
       assumed to be a built-in operator" */
    static bool overloadable(Expression operand)
    {
        Type type = operand.type();
        return type.as_class() || type.is_enumeration();
    }
    Analysed<LookupResult>
    operator_lookup(Location at, Name name,
                    CheckedSpan<const Expression> operands);
    Analysed<LookupResult>
    operator_lookup(Location at, Name name,
                    CheckedSpan<const Expression> operands, Scope from,
                    Optional<DeclarationIndex> before);
    Checked consider_operators(OverloadResolution &resolution,
                               OperatorForm form, bool reversed,
                               const ScratchFrame<Declaration> &functions,
                               const OperandOrder &forwards,
                               const OperandOrder &backwards);
    std::array<Type, 2> built_in_operands(PreprocessingOpOrPunc op,
                                          Expression left,
                                          Optional<Expression> right);
    /* [expr.ass] */
    Analysed<Expression> assignment(Assignment written);
    /* [ext:clang_type_traits] */
    Analysed<Type> operand_type(SyntaxElement written);
    Analysed<Expression> type_trait(ClangTypeTraitExpression written);
    Analysed<Expression> value_category_trait(
        ClangTypeTraitExpression written, SyntaxElement keyword, bool lvalue,
        const ScratchFrame<SyntaxElement> &argument, uint32_t arguments);
    /* __array_extent(T, N), N a converted or value-dependent integer */
    Analysed<Expression> extent_value(Location at, Type type,
                                      Expression dimension);
    Analysed<Expression>
    array_extent(ClangTypeTraitExpression written, SyntaxElement keyword,
                 const ScratchFrame<SyntaxElement> &argument,
                 uint32_t arguments);
    /* [ext:clang_bit_cast], [ext:gnu_offsetof] (object-representation.cpp) */
    Analysed<Expression> bit_cast(ClangBitCastExpression written);
    Analysed<Expression> bit_cast(Location at, Type to, Expression operand);
    Analysed<Expression> offset_of(GnuOffsetofExpression written);
    Analysed<Expression> offset_of(Location at, Expression designated);
    Analysed<Type> offsetof_type(GnuOffsetofExpression written);
    Analysed<Expression> offsetof_step(Expression designated,
                                       syntax::OffsetofStep step);
    /* [temp.names]/1 */
    Analysed<Expression> template_id(SimpleTemplateId written);
    /* [except.spec]/6 of an initialization, whose object is not destroyed by
       it */
    Analysed<bool> initialization_throws(Expression e);
    /* [expr.prim.this]: the type of `*this`, where there is one */
    Optional<Type> this_object();
    /* [expr.new] (new-expression.cpp): `placement` the new-placement's
       arguments, `clauses` the new-initializer's */
    Analysed<Expression> new_expression(NewExpression written);
    Analysed<Expression> new_values(NewParts parts,
                                    const ScratchFrame<Expression> &placement,
                                    const ScratchFrame<Expression> &clauses);
    /* ... its steps */
    Checked deduce_allocated(NewParts &parts,
                             const ScratchFrame<Expression> &clauses);
    Checked deduce_placeholder(NewParts &parts,
                               const ScratchFrame<Expression> &clauses);
    Expression new_in_template(const NewParts &parts, NewForm form,
                               const ScratchFrame<Expression> &placement,
                               const ScratchFrame<Expression> &clauses);
    Checked may_be_allocated(Location at, Type allocated);
    Checked describe_allocation(Location at, Function function, NewForm &form);
    Analysed<Optional<Function>>
    new_deallocation(const NewParts &parts, Function allocation,
                     Optional<Expression> initializer, NewForm form);
    Analysed<Optional<uint64_t>> constant_count(Expression count);
    Checked enumeration_complete(Location at, Type type);
    Analysed<uint64_t> new_array_bound(const NewParts &parts, ArrayType array,
                                       const ScratchFrame<Expression> &clauses);
    Analysed<Expression> array_bound(Location at, Expression bound,
                                     Type element);
    Analysed<Optional<Expression>>
    new_initializer(const NewParts &parts,
                    const ScratchFrame<Expression> &clauses);
    Analysed<Optional<Function>>
    allocation_for(const NewParts &parts, bool aligned,
                   const ScratchFrame<Expression> &placement,
                   ScratchFrame<Expression> *converted);
    FunctionType deallocation_type(Function allocation);
    Analysed<Optional<Function>> placement_deallocation(const NewParts &parts,
                                                        Function allocation);
    /* [expr.delete] (delete-expression.cpp) */
    Analysed<Expression> delete_expression(DeleteExpression written);
    /* [expr.delete]/1: the operand of class type `c` converted to the
       pointer */
    Analysed<Expression> delete_operand_of_class(Location at,
                                                 Expression operand, Class c);
    Analysed<Expression> delete_value(Location at, bool global, bool array,
                                      Expression operand);
    /* [expr.typeid]; ... of a type, or of the analysed operand's */
    Analysed<Expression>
    type_identification(PostfixOperationTypeidOperation written);
    Analysed<Expression> typeid_value(Location at, Type type,
                                      Optional<Expression> operand);
    /* [ext:microsoft_uuidof] (uuidof.cpp); ... of a type, or of the
       analysed operand's */
    Analysed<Expression> uuidof(MicrosoftUuidofExpression written);
    Analysed<Expression> guid_of(Location at, Type type,
                                 Optional<Expression> operand);
    /* the object of the GUID `name` names, of type const `guid` */
    Analysed<Variable> guid_object(Location at, Class guid, Name name);
    /* [expr.dynamic.cast] */
    Analysed<Expression> dynamic_cast_value(Location at, Type to,
                                            Expression operand);
    /* [expr.throw]; ... of the analysed operand */
    Analysed<Expression> throw_expression(ThrowExpression written);
    Analysed<Expression> throw_value(Location at, Expression operand);
    void copied_by_library(Class c, Location at);
    Analysed<Type> scalar_qualified(Location at, syntax::DestructorName name,
                                    Type object);
    Analysed<Type> second_type_name(syntax::DestructorName name,
                                    const QualifyingScalar &first);
    /* [basic.lookup.qual]/6: the class of a qualified destructor's name */
    Checked destroyed_name_visible(SyntaxElement name, Class of);
    Analysed<Type> destroyed_qualified(const Qualifier &qualifier,
                                       SyntaxElement last,
                                       Optional<QualifiedRegion> searched,
                                       SyntaxElement name);
    /* (of `->`, the operand is the pointer) */
    struct DestroyedObject {
        Expression operand;
        Expression glvalue;
    };
    Analysed<DestroyedObject>
    destroyed_object(Location at, PostfixOperationMemberAccess access);
    Analysed<Optional<Type>> destroyed_by_class(Class c, SyntaxElement name);
    Analysed<Optional<Type>>
    destroyed_by_template(Type destroyed, SyntaxElement name, bool in_class);
    Analysed<Optional<Type>> destroyed_by_qualified(Location at,
                                                    syntax::DestructorName name,
                                                    Expression glvalue);
    /* [expr.prim.id.dtor] (destructor-call.cpp): none when `access` names
       no destructor */
    Analysed<Optional<Type>> destroyed_later(syntax::DestructorName name);
    Analysed<Optional<Expression>>
    destructor_call(PostfixOperationCall written,
                    PostfixOperationMemberAccess access);
    Analysed<Expression> own_destructor_call(PostfixOperationCall written,
                                             syntax::DestructorName name);
    Analysed<Expression> destructor_values(Location at, Expression object,
                                           Type named, bool qualified);
    /* [expr.prim.req] (requires-expression.cpp) */
    Analysed<Expression> requires_expression(RequiresExpression written);
    Analysed<Expression> requirement(cplusplus::Requirement written);
    Analysed<Expression> variable_template_id(SimpleTemplateId written,
                                              LookupResult found,
                                              WrittenQualifier qualifier);
    Analysed<Expression> trait_value(Location at, TypeTraitKind which,
                                     CheckedSpan<const Type> types);
    /* [expr.unary.noexcept] */
    Analysed<Expression> noexcept_expression(NoexceptExpression written);
    [[gnu::cold]] Failed wrong_arity(SyntaxElement keyword, uint32_t arity,
                                     uint32_t given);
    [[gnu::cold]] Failed not_modifiable(Location op, Expression left);
    [[gnu::cold]] Failed not_modifiable(SyntaxElement op, Expression left)
    {
        return not_modifiable(context.location(op), left);
    }
    Analysed<Expression> assignment_values(Location at,
                                           Optional<BinaryOperator> compound,
                                           Expression left, Expression right);
    Analysed<Expression> increment_values(Location at, uint8_t how,
                                          Expression operand);
    /* [expr.pre.incr], [expr.post.incr]: ++ or -- (op) of the operand */
    Analysed<Expression> increment(SyntaxElement op, SyntaxElement operand,
                                   bool postfix);
    /* [expr.post] */
    Analysed<Expression> postfix_operation(PostfixOperation written);
    Analysed<Expression> subscript_operation(PostfixOperation at,
                                             PostfixOperationSubscript written);
    /* [dcl.fct.def.delete]/2: no reference to a deleted function */
    Checked not_deleted(Location at, Function function);
    /* [expr.context]/2: `e` as a discarded-value expression: read if that
       says so, the functions it names used */
    Analysed<Expression> discarded(Expression e);
    /* [expr.cast], [expr.type.conv], [expr.static.cast],
       [expr.reinterpret.cast] (`kinds`: the cast written, which says
       which conversions it may perform) */
    Analysed<Expression> cast_notation(CastNotation written);
    Analysed<Expression> written_cast(SyntaxElement at, SyntaxElement type_id,
                                      SyntaxElement written, WrittenCast kinds);
    Analysed<Expression> named_cast(PostfixOperation at,
                                    PostfixOperationNamedCast written);
    Analysed<Expression> braced_type_conversion(SyntaxElement at,
                                                SyntaxElement type,
                                                SyntaxElement list);
    Analysed<Expression> type_conversion(SyntaxElement at, SyntaxElement type,
                                         SyntaxElement list);
    /* [expr.type.conv]/2: T{...} of the clauses, `made` its value: around it
       still where the expression is part of a symbol */
    Expression braced_as_written(Expression made, Type to, Expression clauses);
    /* P0849R8 (C++23): auto(x), or auto{x}; ... of `value`, analysed */
    Analysed<Expression> decay_copy(SyntaxElement at, SyntaxElement list,
                                    bool braced);
    Analysed<Expression> decay_copy(Location at, Expression value, bool braced);
    Analysed<Optional<ConversionKind>> enumeration_cast(Expression value,
                                                        Type result);
    /* [over.over]/1: an overload set `set` cast to `to` */
    Analysed<Expression> overloaded_operand(Location at, Type to,
                                            Expression set, WrittenCast kinds);
    Analysed<Expression> explicit_conversion(Location at, Type to,
                                             Expression operand,
                                             WrittenCast kinds);
    Analysed<Expression> explicit_conversion(SyntaxElement at, Type to,
                                             Expression operand,
                                             WrittenCast kinds)
    {
        return explicit_conversion(context.location(at), to, operand, kinds);
    }
    /* ... its cases, by the type cast to and the operand's */
    Analysed<Expression> array_cast(Location at, Type to, Expression operand,
                                    WrittenCast kinds);
    Analysed<Expression> cast_from_class(Location at, Type to,
                                         Expression operand, WrittenCast kinds);
    Analysed<Expression> null_pointer_cast(Location at, Type to,
                                           Expression value, WrittenCast kinds);
    Analysed<Expression> scalar_cast(Location at, Type to, Expression operand,
                                     WrittenCast kinds);
    [[gnu::cold, gnu::noinline]] Failed no_cast(Location at, WrittenCast kinds,
                                                Expression operand, Type to);
    /* the casts that convert a pointer or a glvalue (pointer-casts.cpp) */
    enum class ClassRelation : uint8_t { None, ToBase, ToDerived };
    Analysed<ClassRelation> class_relation(Location at, Type from, Type to);
    Checked upcast(Location at, WrittenCast kinds, Class derived, Class base);
    Checked downcast(Location at, WrittenCast kinds, Class base, Class derived);
    Analysed<Expression> pointer_cast(Location at, Type to, Expression value,
                                      WrittenCast kinds);
    /* a cast of a pointer to an integral type too small for it */
    Failed loses_information(Location at, Type to);
    Analysed<Expression> pointer_integer_cast(Location at, Type to,
                                              Expression value,
                                              WrittenCast kinds);
    Expression glvalue_cast(Location at, ReferenceType to, Expression operand,
                            ConversionKind conversion, WrittenCast kinds);
    Analysed<Expression> reference_cast(Location at, ReferenceType to,
                                        Expression operand, WrittenCast kinds);
    Analysed<Expression> converted_temporary(Location at, ReferenceType to,
                                             Expression operand,
                                             WrittenCast kinds);
    Analysed<Optional<Expression>> reference_conversion(Location at,
                                                        ReferenceType to,
                                                        Expression operand,
                                                        WrittenCast kinds);
    Analysed<Expression> class_cast(Location at, Type to, Class c,
                                    Expression operand, WrittenCast kinds);
    Analysed<Expression> direct_bound(Location at, ReferenceType to,
                                      Expression operand);
    bool direct_binds(Location at, ReferenceType to, Expression operand);
    Analysed<Expression> bound_temporary(Location at, ReferenceType to,
                                         Expression operand);
    Type pointer_type(Type pointee);
    [[gnu::cold, gnu::noinline]] Failed
    casts_away(Location at, WrittenCast kinds, Type from, Type to);
    [[gnu::cold, gnu::noinline]] Failed no_reference_cast(Location at,
                                                          WrittenCast kinds,
                                                          Expression operand,
                                                          ReferenceType to);
    Analysed<Class> enumerator_class(Enumeration e, QualifiedRegion region,
                                     Expression object, SyntaxElement id);
    /* [expr.call] */
    Analysed<Expression> function_call(PostfixOperationCall written);
    /* a call as written: its callee without its parentheses, the arguments
       analysed and as written */
    struct WrittenCall {
        PostfixOperationCall written;
        SyntaxElement name;
        bool parenthesized = false;
        const ScratchFrame<Expression> &arguments;
        const ScratchFrame<SyntaxElement> &items;
    };
    /* ... by the form of its callee: a member of an object, a template-id, an
       unqualified name, a qualified-id */
    Analysed<Expression> member_call(const WrittenCall &call,
                                     const MemberLookup &member);
    Analysed<Expression> template_name_call(const WrittenCall &call);
    Context::SearchedWith
    searched_by_template_id(const WrittenCall &call,
                            SyntaxElement template_id) const;
    Analysed<Expression> unqualified_call(const WrittenCall &call);
    /* the function a call of `found` calls, when it is known without overload
       resolution, and that call */
    Optional<Function> alone_called(const LookupResult &found,
                                    const ScratchFrame<Expression> &arguments);
    Analysed<Expression> plain_call(const WrittenCall &call, Function f);
    Analysed<Expression> waiting_call(const WrittenCall &call, Name name,
                                      const LookupResult &found);
    Analysed<Expression> undeclared_call(const WrittenCall &call, Name name,
                                         const LookupResult &found);
    Analysed<Expression> qualified_call(const WrittenCall &call);
    Analysed<Expression> qualified_name_call(const WrittenCall &call,
                                             SyntaxElement identifier,
                                             const QualifiedRegion &region,
                                             WrittenQualifier written_before);
    Analysed<Expression>
    waiting_qualified_call(const WrittenCall &call, SyntaxElement identifier,
                           const QualifiedRegion &region,
                           const LookupResult &found,
                           WrittenQualifier written_before);
    Analysed<Expression> implied_qualified_call(const WrittenCall &call,
                                                SyntaxElement identifier,
                                                const QualifiedRegion &region,
                                                const LookupResult &found);
    Expression
    dependent_qualified_call(SyntaxElement at, SyntaxElement identifier,
                             Name name, const QualifiedRegion &region,
                             const ScratchFrame<Expression> &arguments);
    Expression dependent_call(Location at, Expression callee,
                              const ScratchFrame<Expression> &arguments,
                              DependentCallee written = DependentCallee::Plain);
    Expression dependent_call(SyntaxElement at, Expression callee,
                              const ScratchFrame<Expression> &arguments)
    {
        return dependent_call(context.location(at), callee, arguments);
    }
    /* (`whole`: of an access that is no call's callee, which may be made at
       once, MemberLookup::made) */
    Analysed<MemberLookup> member_lookup(PostfixOperationMemberAccess written,
                                         bool whole = false);
    Analysed<Qualifier> object_qualifier(NestedNameSpecifier written,
                                         Expression object);
    Analysed<Expression> member_access(PostfixOperationMemberAccess written);
    /* `object`'s own non-static data member `name`, when nothing else is to be
       asked of the class */
    Analysed<Optional<Expression>>
    plain_member(Location member, Expression object, Name name, bool arrow);
    Expression variable_name(Expression name, Variable variable);
    Expression data_member_access(Location at, Expression object,
                                  DataMember member, bool arrow);
    /* [expr.prim.this] */
    Analysed<Expression> this_expression(Location at);
    bool names_class_template(SyntaxElement id);
    Checked names_member_template(SyntaxElement id, Class c);
    bool this_in_default_argument() const;
    /* [class.mfct.non-static]/3: the object *this a member's name in a
       member function implies */
    Analysed<Expression> implicit_object(Location at, Declaration member);
    /* [over.call.func]/3: `functions`, a class's, called by their name
       have an implied object (none: no non-static one among them, or no
       `this` of their class: a contrived object, that only a non-static
       one chosen reports) */
    Analysed<Optional<Expression>>
    implied_object(Location at, const LookupResult &functions);
    /* [over.call.func]/2: a call of the member functions `found` for
       `object` (a glvalue of class type) */
    /* (`callee` empty and `place` its place: an instantiation's call) */
    Analysed<Expression> member_function_call(
        SyntaxElement callee, Location place, Name name, Expression object,
        LookupResult found, const ScratchFrame<Expression> &arguments,
        const ScratchFrame<SyntaxElement> &written, Location closing,
        Optional<SyntaxElement> specified = none_value,
        Optional<CheckedSpan<const TemplateArgument>> substituted = none_value,
        bool qualified = false, Optional<Class> through = none_value);
    using ExplicitEnds = OwnedArray<uint32_t>;
    /* (in an end: the arguments are none of this template's,
       [temp.deduct]/2) */
    static constexpr uint32_t invalid_arguments = 1u << 31;
    /* a function template argument-dependent lookup finds, called by a
       template-id */
    Analysed<Optional<Function>>
    argument_dependent_template(Template t, CandidateFunctions &candidates,
                                SyntaxElement template_id);
    /* [temp.arg.explicit]: the template-id's arguments `list` as written,
       for what converts them per template: a dependent call, an overload
       set; each read as the kind of `takes`'s parameter, if one took
       them */
    Checked written_arguments_of(SyntaxElement list, Optional<Template> takes,
                                 OwnedArray<TemplateArgument> &kept);
    /* [ext:clang_type_traits]: the traits of two or more types
       (type-relations.cpp) */
    Analysed<bool> type_relation(Location at, TypeTraitKind trait,
                                 CheckedSpan<const Type> types);
    Analysed<Optional<Expression>>
    direct_initialization(Location at, CheckedSpan<const Type> types);
    /* [ext:clang_type_traits] the traits of a class's declarations
       (class-traits.cpp) */
    Analysed<bool> class_query(Location at, TypeTraitKind trait, Type type);
    Analysed<bool> gnu_member_trait(Location at, TypeTraitKind trait, Class c);
    /* (the walks of these traits ask each class once, however many
       subobjects are of it: one that fails ends the walk, and those that
       passed are kept) */
    using PassedClasses = IndexSet<DeclarationIndex>;
    Analysed<bool> relocatable(Location at, Type type, bool cpp26);
    Analysed<bool> relocatable(Location at, Type type, bool cpp26,
                               PassedClasses &passed);
    /* the bits of the classes with unique representations */
    using UniqueBits = unordered_map<DeclarationIndex, uint64_t>;
    Analysed<bool> unique_representation(Location at, Type type,
                                         bool check_copyable);
    Analysed<bool> unique_representation(Location at, Type type,
                                         bool check_copyable,
                                         UniqueBits &known);
    struct UniqueExtent {
        bool unique = false;
        uint64_t bits = 0;
    };
    Analysed<UniqueExtent>
    unique_extent(Location at, Class c, bool check_copyable, UniqueBits &known);
    Analysed<UniqueExtent>
    unique_pieces(Location at, Class c, bool check_copyable, UniqueBits &known);
    /* (type-relations.cpp: by overload resolution) */
    Analysed<bool> equality_comparable(Location at, Type type);
    Analysed<bool> equality_of_subobjects(Location at, Class c,
                                          PassedClasses &passed);
    Analysed<Optional<Expression>> unrelated_operator(Location at,
                                                      PreprocessingOpOrPunc op,
                                                      Expression first,
                                                      Expression second);
    Analysed<bool> synthesizes_from_spaceship(Location at, TypeTraitKind trait,
                                              Type left, Type right);
    Analysed<bool> binds_temporary(Location at, Type to, Type from,
                                   bool direct);
    Analysed<Optional<Expression>> assignment_of(Location at, Type to,
                                                 Type from);
    Analysed<Optional<Expression>> conversion_of(Location at, Type from,
                                                 Type to);
    /* of two classes compared: whether they are layout-compatible */
    using ComparedClasses =
        unordered_map<IndexPair<DeclarationIndex, DeclarationIndex>, bool>;
    Analysed<bool> layout_compatible(Location at, Type a, Type b);
    Analysed<bool> layout_compatible(Location at, Type a, Type b,
                                     ComparedClasses &compared);
    Analysed<bool> classes_compatible(Location at, Class x, Class y,
                                      ComparedClasses &compared);
    Analysed<bool> members_compatible(Location at, const LayoutField &a,
                                      const LayoutField &b, bool unions,
                                      ComparedClasses &compared);
    /* [impl.clang]: __builtin_constant_p(operand) */
    Analysed<Expression> constant_probe(Location place, Expression operand);
    /* __builtin_operator_new and __builtin_operator_delete */
    Analysed<Expression>
    replaceable_allocation(const BuiltinDescriptor &builtin,
                           SyntaxElement callee, Location place, Name name,
                           const ScratchFrame<Expression> &arguments,
                           const ScratchFrame<SyntaxElement> &written);
    Checked trap_string(Location place, Expression string);
    [[gnu::cold]] Failed
    wrong_argument_count(const BuiltinDescriptor &builtin, uint32_t given,
                         const ScratchFrame<SyntaxElement> &written,
                         Location closing);
    /* [impl.clang]: a call of the builtin `name` names, none when it names
       none; `callee` and `written` empty in an instantiation */
    Analysed<Optional<Expression>>
    float16_call(SyntaxElement callee, Location place, Name wider,
                 const ScratchFrame<Expression> &arguments,
                 const ScratchFrame<SyntaxElement> &written, Location closing);
    Analysed<Optional<Expression>>
    builtin_call(SyntaxElement callee, Location place, Name name,
                 const ScratchFrame<Expression> &arguments,
                 const ScratchFrame<SyntaxElement> &written, Location closing);
    /* the builtins of vectors and of x86-64 (vector-builtins.cpp) */
    static Optional<VectorOperator> builtin_vector_operator(BuiltinId id);
    Checked vector_builtin_operands(Location place,
                                    const ScratchFrame<Expression> &arguments,
                                    ScratchFrame<Expression> &values);
    Analysed<Expression>
    lane_builtin(Location place, VectorOperator op,
                 const ScratchFrame<Expression> &arguments);
    /* [impl.clang]: the arguments of a call of the functions `found`, when
       they are a builtin's made of its text (parser/builtin-definitions.cpp)
       and its declaration does not say what they shall be */
    Analysed<Expression> function_start(Location place, Expression named);
    Checked defined_builtin_call(Location place, Name name,
                                 const LookupResult &found,
                                 const ScratchFrame<Expression> &arguments,
                                 const ScratchFrame<SyntaxElement> &written,
                                 Location closing);
    Analysed<Expression>
    shuffle_builtin(Location place, const ScratchFrame<Expression> &arguments);
    Analysed<Expression>
    nontemporal_builtin(Location place, bool store,
                        const ScratchFrame<Expression> &arguments);
    Type x86_builtin_signature(const BuiltinDescriptor &builtin,
                               ScratchFrame<Type> &parameters);
    /* a call of the builtin `name` names whose value-dependent argument
       says its type: made by the instantiation */
    bool builtin_waits(Name name, const ScratchFrame<Expression> &arguments);
    /* [ext:gnu_va_arg] */
    Analysed<Expression> va_arg_value(Location place,
                                      SyntaxElement list_written,
                                      Expression list, Type named);
    Analysed<Expression> va_arg_expression(GnuVaArgExpression written);
    ConstantValue wide_special(FundamentalType type, Optional<uint64_t> payload,
                               bool signaling) const;
    /* ... of a builtin that is a constant, whatever its arguments are;
       none: this call is not */
    Analysed<Optional<Expression>>
    constant_builtin(const BuiltinDescriptor &builtin, Location place,
                     const ScratchFrame<Expression> &arguments);
    /* `argument` shall be a constant expression: its value */
    Analysed<ConstantValue> constant_integer(const BuiltinDescriptor &builtin,
                                             Location place,
                                             Expression &argument);
    /* ... unless value-dependent, at most `most` */
    Checked constant_argument(const BuiltinDescriptor &builtin, Location place,
                              Expression argument, uint64_t most);
    /* (`written`: not converted yet, as an alignment is looked at) */
    Checked constant_operand(const BuiltinDescriptor &builtin, Location place,
                             uint32_t at, Expression argument, bool written);
    /* (`others`: argument-dependent lookup finds templates beside `found`) */
    bool misfits_at_instantiation(Template t,
                                  const ScratchFrame<SyntaxElement> &items,
                                  SyntaxElement written,
                                  OwnedArray<TemplateArgument> &kept);
    Checked explicit_arguments(Location place,
                               Optional<SyntaxElement> specified,
                               const LookupResult &found,
                               const ScratchFrame<SyntaxElement> &items,
                               ScratchFrame<TemplateArgument> &given,
                               ExplicitEnds &ends, bool others = false);
    static CheckedSpan<const TemplateArgument>
    explicit_of(CheckedSpan<const TemplateArgument> given,
                const ExplicitEnds &ends, uint32_t i);
    /* [temp.arg.explicit]/3: a template-id's explicit arguments, analysed
       once for each template of its lookup (explicit_arguments) */
    struct ExplicitArguments {
        /* (the frame, not its span: the scratch may move) */
        Optional<const ScratchFrame<TemplateArgument> &> given;
        Optional<const ExplicitEnds &> ends;
        /* the template-id, read again for a template of
           argument-dependent lookup */
        SyntaxElement written;
    };
    Checked
    consider_found(OverloadResolution &resolution, const LookupResult &found,
                   const ScratchFrame<Expression> &arguments,
                   Optional<ExplicitArguments> specified,
                   Optional<CheckedSpan<const TemplateArgument>> substituted);
    Analysed<Expression> member_function_call(
        SyntaxElement callee, Name name, Expression object, LookupResult found,
        const ScratchFrame<Expression> &arguments,
        const ScratchFrame<SyntaxElement> &written, Location closing)
    {
        return member_function_call(callee, context.location(callee), name,
                                    object, found, arguments, written, closing);
    }
    /* [expr.ref]: E1.name or E1->name of an analysed object, looked up in
       its class (an instantiation's, [temp.dep.expr]/5) or in `naming`,
       the class a qualified-id names */
    Analysed<MemberLookup>
    member_lookup(Location op, SyntaxElement written, Location member,
                  Expression object, Name name, bool arrow,
                  Optional<Class> naming = none_value,
                  Optional<Type> conversion = none_value);
    /* the conversion function to `type` of the class of the object looked up
       in (E1.operator T) */
    Analysed<Optional<Expression>>
    conversion_address(Location at, Location name, Class c, Type type);
    Analysed<LookupResult>
    conversion_lookup(Location at, Class c, Type type,
                      Optional<CvQualifiers> object = none_value);
    /* [expr.call]/7: the arguments as written, analysed into `out` */
    Checked call_arguments(const ScratchFrame<SyntaxElement> &written,
                           ScratchFrame<Expression> *out);
    /* recovery (doc/PLAN-sema-recovery.md, SR5): `failed`, after the
       errors of what was written that does not depend on it, a clause, an
       expression-list's items or items read already (none under a Trap) */
    [[gnu::cold]] Failed also(Failed failed, SyntaxElement clause);
    [[gnu::cold]] Failed also_items(Failed failed, SyntaxElement list);
    [[gnu::cold]] Failed also_each(Failed failed,
                                   const ScratchFrame<SyntaxElement> &items);
    [[gnu::cold, gnu::noinline]] Failed not_a_class(Location op, Type type);
    Analysed<Expression> trivial_assignment(Location at, Expression left,
                                            Expression right, Type parameter);
    /* (`qualified`: "as if by explicit qualification", a subobject's of a
       defaulted operator, [class.copy.assign]/12) */
    Analysed<Expression> class_assignment(Location at, Expression left,
                                          Expression right,
                                          bool qualified = false,
                                          Optional<Class> base_of = none_value);
    /* (`none_viable`: set, and no error reported, when no function takes the
       arguments) */
    /* (`callee` empty and `place` its place: an instantiation's call,
       [temp.dep.candidate]) */
    /* (`specified`: a template-id's templates' explicit arguments,
       [temp.arg.explicit]) */
    Analysed<Expression>
    template_id_call(PostfixOperationCall written, SyntaxElement template_id,
                     LookupResult found, bool argument_dependent, Scope scope,
                     const ScratchFrame<Expression> &arguments,
                     const ScratchFrame<SyntaxElement> &written_arguments,
                     WrittenQualifier qualifier = {});
    Analysed<Expression> named_call(
        SyntaxElement callee, Location place, Name name, LookupResult found,
        bool argument_dependent, const ScratchFrame<Expression> &arguments,
        const ScratchFrame<SyntaxElement> &written,
        Optional<ExplicitArguments> specified = none_value,
        Optional<CheckedSpan<const TemplateArgument>> substituted = none_value,
        Optional<bool &> none_viable = none_value);
    Analysed<Expression> named_call(SyntaxElement callee, Name name,
                                    LookupResult found, bool argument_dependent,
                                    const ScratchFrame<Expression> &arguments,
                                    const ScratchFrame<SyntaxElement> &written)
    {
        return named_call(callee, context.location(callee), name, found,
                          argument_dependent, arguments, written);
    }
    Analysed<Expression>
    overload_set_call(SyntaxElement callee, Location place, Expression set,
                      const ScratchFrame<Expression> &arguments,
                      const ScratchFrame<SyntaxElement> &written);
    /* [expr.call]/1: a call of a function lvalue or through a prvalue of
       function pointer type */
    /* (`analysed`: the callee, when the call's rule analysed it already:
       each expression is analysed once) */
    /* where a call is written (no syntax of an instantiation's) */
    struct CallPlace {
        SyntaxElement callee;
        Location at;
        Location parenthesis;
        Location closing;
    };
    /* a callee no arguments could be passed to, of a call that waits for the
       instantiation */
    static bool never_called(Expression callee);
    /* clang's words of a callee of `type` */
    Failed not_a_function(Location at, Type type);
    /* a call through the value or object `target` */
    Analysed<Expression>
    called_value(const CallPlace &place, Expression target,
                 const ScratchFrame<Expression> &arguments,
                 const ScratchFrame<SyntaxElement> &written);
    /* [func.require]: __builtin_invoke (builtin-call.cpp) */
    Analysed<Expression> invoke(const CallPlace &place,
                                const ScratchFrame<Expression> &arguments,
                                const ScratchFrame<SyntaxElement> &written);
    bool is_reference_wrapper(Class c) const;
    /* [over.call], [over.sub], [over.ref]: object-operators.cpp */
    Analysed<LookupResult> member_operators(Location at, Name name,
                                            Expression object);
    Analysed<Optional<Function>>
    chosen_surrogate(Location at, Expression object, LookupResult operators,
                     const OwnedArray<Function> &surrogates,
                     const ScratchFrame<Expression> &arguments);
    Analysed<Expression>
    object_call(const CallPlace &place, Expression object,
                const ScratchFrame<Expression> &arguments,
                const ScratchFrame<SyntaxElement> &written);
    Analysed<Expression> object_subscript(Location at, Expression object,
                                          Expression index);
    Analysed<Expression>
    object_subscript(Location at, Expression object,
                     const ScratchFrame<Expression> &arguments);
    /* P2128R6 (C++23): object[a, b], object[] */
    Analysed<Expression> several_subscripts(PostfixOperation at,
                                            PostfixOperationSubscript written);
    Analysed<Expression>
    subscripts_values(Location at, const ScratchFrame<Expression> &operands);
    Analysed<Expression> arrow_operand(Location op, Expression object);
    Analysed<Expression>
    call_through(PostfixOperationCall call, Optional<Expression> analysed,
                 const ScratchFrame<Expression> &arguments,
                 const ScratchFrame<SyntaxElement> &written);
    Analysed<Expression> call_through(const WrittenCall &call)
    {
        return call_through(call.written, none_value, call.arguments,
                            call.items);
    }
    /* [expr.ref]/6: E1.E2 of a member found by member_lookup */
    Analysed<Expression> member_template_set(const MemberLookup &member);
    Analysed<Expression> member_expression(const MemberLookup &member);
    bool is_unknown_specialization(QualifiedRegion region) const;
    /* (library-identity.cpp) */
    bool library_identity_signature(Function f);
    Optional<Expression> library_identity(Location place, Function f,
                                          Expression argument);
    /* [expr.call]/7, /12: each argument passed to its parameter, of
       `parameters`, or through the ellipsis, appended to `converted` */
    Analysed<bool>
    pass_arguments(SyntaxElement callee, Location place,
                   const ScratchFrame<Type> &parameters,
                   const ScratchFrame<Expression> &arguments,
                   const ScratchFrame<SyntaxElement> &written,
                   const ScratchFrame<ConversionSequence> &chosen,
                   uint32_t first, ScratchFrame<Expression> *converted,
                   Optional<Function> called = none_value);

  public:
    /* [meta.trans.other]/3.3.3: the type of false ? declval<A>() :
       declval<B>() (none: no valid one) */
    Analysed<Optional<Type>> common_conditional(Location at, Type a, Type b);
    /* [expr.call]/12: an argument there is no parameter for */
    Analysed<Expression> ellipsis_argument(Location place, Expression argument);
    /* [expr.call]/7, [dcl.fct.default]/1: the argument of `called`'s
       parameter `i`, which the call does not give: its default, before
       the conversion to the parameter's type */
    Analysed<Expression> default_argument_of(Function called, uint32_t i,
                                             Location at);
    /* ... its instance, when `called` is one of a template */
    Analysed<Expression> instantiated_default_argument(Function called,
                                                       uint32_t i, Location at);
    /* [expr.ref]/4: `object` as one of the class `member` is of */
    Expression to_member_class(Expression object, Declaration member);

  private:
    /* [expr.prim.literal] */
    Analysed<Expression> literal(SyntaxElement token);
    /* [lex.icon], [lex.ccon], [lex.bool]: a literal of integral type */
    Analysed<Expression> integral_literal(SyntaxElement token,
                                          LiteralCategory category);
    Analysed<Expression> string_literal(SyntaxElement token);
    Analysed<Expression> floating_literal(SyntaxElement token);
    Analysed<Expression> imaginary_literal(SyntaxElement token, bool floating);
    Analysed<Expression> imaginary_of(SyntaxElement token,
                                      Analysed<Expression> value,
                                      bool floating);

    Context &context;
    bool in_constraint = false;
    /* [temp.dep.candidate]/1: in an instantiation, where the template wrote
       the operation: unqualified lookup finds the operator functions
       declared there */
    Optional<LookupPoint> template_wrote;
};

} // namespace cplusplus::sema
